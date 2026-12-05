---------------------------- MODULE RetireQueue ----------------------------
(* Protocol model of RetireQueue.{hpp,cpp} (timeline-tagged deferred destruction).
   Sequential consistency only; one label per lock-held RetireQueue operation.

   Modelled code paths:
   - Executor::execute: `value := timeline.signal()` (Executor.cpp:514), the
     reserved value; a frame failing before it ends without a value (FailEarly).
     The prologue submit2 (Executor.cpp:532) runs after the signal, so a throw there, like the submit2 at
     Executor.cpp:541, is FailReserved: it may throw after the signal, leaving the value reserved but
     never signalled (FailReserved), a later signal passes it.
   - RetireQueue::begin / end: frame ids, monotonic; a frame is open from Begin
     until it submitted or failed. end() is folded into the finishing step; ending
     later only delays Stamp, so no behaviour is lost.
   - defer: pending entry (version, newest = highest id begun so far). Two sources:
     Publish (tick thread, extract swaps a resource version, publishAll) and
     Persist (a persistent graph resource retires a version inside a frame that
     already did Begin).
   - extract: Stamp moves the maximal prefix of pending with newest < lowest open
     id (all frames with id <= newest ended) to the ripe queue with
     tag = reserved, read in the same lock hold after the guard. Retire pops
     only the head while tag <= completed. The tag read is folded into the guard
     step: reserved only grows, a later read is larger, so folding is the
     weaker adversary for the stamp and loses nothing.
   - Frames Begin in tick order (all frames of earlier ticks have begun), but
     Frames of tick t+1 are not gated on tick t (no PrevDone): they may Begin
     (and snapshot, R6) while a Stamp of tick t happens.
   - One graphics queue: values complete in submit order, skipped values passed.
   - Drain: device idle, runs ripe and pending without tag checks (shutdown).
     Take/run/settle, drain(owner)'s wait on an in-flight batch, the drain()
     fixed point and close() are modelled in RetireQueueDrain.tla.

   Mutation (CONSTANT): "none" = the code; "m1" Tag == completed; "m2" Stamp
   ignores earlier-begun frames.

   State-space reductions (the unreduced model passed 17.5M distinct states without
   finishing: up to six frames open at once, each Stamp/Retire free to lag any
   number of steps, and dead history kept in phase and signalled). Each keeps
   every Safe violation reachable:
   - R1 dead locals: id and snap of an ended frame, and val, snap and phase of a
     submitted frame once completed >= val, are reset ("ended"). Safe, MinOpen and
     Finished read them only while the frame is open or its value is pending.
   - R2 signalled keeps only values > completed: only Pending reads it, and a
     value <= completed never becomes pending again.
   - R3 targets of one tick Begin in target order. Frames of a tick are
     interchangeable (same actions, Safe/Sorted/NoLeak quantify over all), so any
     other order is a relabelling of a checked behaviour. Used instead of
     SYMMETRY, which TLC does not apply soundly to the liveness property NoLeak.
   - R4 Stamp and Retire run before any other step while enabled. Stamping
     earlier only lowers a tag (reserved and completed only grow), retiring
     earlier only shrinks alive, and no other action but the shutdown Drain (which
     takes everything) reads pend, queue or alive;
     so every state of a lagging run is dominated by one where Safe is at least
     as hard to keep. Sorted is checked on the state right after Stamp appends.
   - R5 a frame of tick t Begins only after every frame of tick t-2 or earlier
     ended. The code is stricter (tickTargets drives every target synchronously,
     RenderTickStage.cpp), so tick t+1 overlapping tick t, the case the plan
     requires, stays in.
   - R6 Begin reads the snapshot (snap = cur) in the same step. Versions are
     deferred, stamped and retired in version order (FIFO, head-only pop), and
     every version deferred after Begin(f) has newest >= id(f). A later read gets
     a version >= the one current at Begin, both are deferred after Begin and so
     wait for f to end, and the older one never retires later: reading at Begin
     is the stronger adversary. FailEarly covers a failure before the read.
   Runs (TLC, -workers 4, Ticks=3, Targets={1,2}, MaxSwaps=3; Ticks=4 not run:
   Ticks=2 -> 3 grew 83k -> 3.1M distinct, so Ticks=4 projects far past 15 min):
   Relacy (2b): not required (lock only), owner ruling Q-4
   base (RetireQueue.cfg): no error (Safe, Sorted, NoLeak, deadlock), 3,123,617 distinct states, 3 min 49 s
   m1 (RetireQueueM1.cfg): Invariant Safe is violated, 257 distinct states, 0 s
   m2 (RetireQueueM2.cfg): Invariant Safe is violated, 169 distinct states, 0 s *)
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS Ticks, Targets, MaxSwaps, Mutation

Frames == (1..Ticks) \X Targets

VARIABLES tick, phase, id, snap, val, cur, alive, pend, queue,
          reserved, signalled, completed, swaps, lastId

vars == << tick, phase, id, snap, val, cur, alive, pend, queue,
           reserved, signalled, completed, swaps, lastId >>

Finished(f) == phase[f] \in { "submitted", "ended" }

Init ==
    /\ tick = 0
    /\ phase = [ f \in Frames |-> "wait" ]
    /\ id = [ f \in Frames |-> 0 ]
    /\ snap = [ f \in Frames |-> 0 ]
    /\ val = [ f \in Frames |-> 0 ]
    /\ cur = 0
    /\ alive = { 0 }
    /\ pend = << >>
    /\ queue = << >>
    /\ reserved = 0
    /\ signalled = {}
    /\ completed = 0
    /\ swaps = 0
    /\ lastId = 0

Pending == { v \in signalled : v > completed }

\* the tag rule under test
Tag == IF Mutation = "m1" THEN completed ELSE reserved

OpenIds == { id[f] : f \in { g \in Frames : phase[g] = "snapped" } }
MinOpen == IF OpenIds = {} THEN lastId + 1 ELSE CHOOSE i \in OpenIds : \A j \in OpenIds : i <= j
Elig(e) == IF Mutation = "m2" THEN TRUE ELSE e[2] < MinOpen

\* length of the maximal stampable prefix of pend
StampN == CHOOSE n \in 0..Len(pend) :
    /\ \A i \in 1..n : Elig(pend[i])
    /\ (n = Len(pend) \/ ~Elig(pend[n + 1]))

ExtractKeep ==
    /\ tick < Ticks
    /\ tick' = tick + 1
    /\ UNCHANGED << phase, id, snap, val, cur, alive, pend, queue, reserved, signalled, completed, swaps, lastId >>

\* tick thread: swap a resource version, defer the old one
Publish ==
    /\ tick < Ticks
    /\ swaps < MaxSwaps
    /\ tick' = tick + 1
    /\ cur' = cur + 1
    /\ alive' = alive \cup { cur + 1 }
    /\ pend' = Append(pend, << cur, lastId >>)
    /\ swaps' = swaps + 1
    /\ UNCHANGED << phase, id, snap, val, queue, reserved, signalled, completed, lastId >>

\* a persistent graph resource retires its version inside a frame after Begin
Persist(f) ==
    /\ phase[f] = "snapped"
    /\ swaps < MaxSwaps
    /\ cur' = cur + 1
    /\ alive' = alive \cup { cur + 1 }
    /\ pend' = Append(pend, << cur, lastId >>)
    /\ swaps' = swaps + 1
    /\ UNCHANGED << tick, phase, id, snap, val, queue, reserved, signalled, completed, lastId >>

Begin(f) ==
    /\ f[1] <= tick
    \* tickTargets drives a tick's frames before the next tick's: ids follow tick order
    /\ \A g \in Frames : g[1] < f[1] => phase[g] # "wait"
    \* R3: targets of one tick begin in target order (symmetry break, see header)
    /\ \A g \in Frames : g[1] = f[1] /\ g[2] < f[2] => phase[g] # "wait"
    \* R5: frames of tick t-2 and earlier have ended (tickTargets drives targets synchronously; see header)
    /\ \A g \in Frames : g[1] < f[1] - 1 => Finished(g)
    /\ phase[f] = "wait"
    /\ lastId' = lastId + 1
    /\ id' = [ id EXCEPT ![f] = lastId + 1 ]
    \* R6: the snapshot is read in the Begin step (see header)
    /\ phase' = [ phase EXCEPT ![f] = "snapped" ]
    /\ snap' = [ snap EXCEPT ![f] = cur ]
    /\ UNCHANGED << tick, val, cur, alive, pend, queue, reserved, signalled, completed, swaps >>

Submit(f) ==
    /\ phase[f] = "snapped"
    /\ reserved' = reserved + 1
    /\ val' = [ val EXCEPT ![f] = reserved + 1 ]
    /\ signalled' = signalled \cup { reserved + 1 }
    /\ phase' = [ phase EXCEPT ![f] = "submitted" ]
    /\ id' = [ id EXCEPT ![f] = 0 ]
    /\ UNCHANGED << tick, snap, cur, alive, pend, queue, completed, swaps, lastId >>

\* submit2 throws after signal(): the value is reserved, never signalled
FailReserved(f) ==
    /\ phase[f] = "snapped"
    /\ reserved' = reserved + 1
    /\ val' = val
    /\ phase' = [ phase EXCEPT ![f] = "ended" ]
    /\ id' = [ id EXCEPT ![f] = 0 ]
    /\ snap' = [ snap EXCEPT ![f] = 0 ]
    /\ UNCHANGED << tick, cur, alive, pend, queue, signalled, completed, swaps, lastId >>

\* fill, compile or the prologue throws before any value is reserved
FailEarly(f) ==
    /\ phase[f] = "snapped"
    /\ phase' = [ phase EXCEPT ![f] = "ended" ]
    /\ id' = [ id EXCEPT ![f] = 0 ]
    /\ snap' = [ snap EXCEPT ![f] = 0 ]
    /\ UNCHANGED << tick, val, cur, alive, pend, queue, reserved, signalled, completed, swaps, lastId >>

\* one queue: the lowest pending value signals next; skipped values are passed
Gpu ==
    /\ Pending # {}
    /\ completed' = CHOOSE v \in Pending : \A w \in Pending : v <= w
    \* R1: a completed frame's val, snap and phase are dead (Safe no longer reads them): reset to "ended"
    /\ val' = [ f \in Frames |-> IF val[f] > 0 /\ val[f] <= completed' THEN 0 ELSE val[f] ]
    /\ snap' = [ f \in Frames |-> IF phase[f] = "submitted" /\ val[f] <= completed' THEN 0 ELSE snap[f] ]
    /\ phase' = [ f \in Frames |-> IF phase[f] = "submitted" /\ val[f] <= completed' THEN "ended" ELSE phase[f] ]
    \* R2: signalled values <= completed are dead (only Pending reads signalled)
    /\ signalled' = signalled \ { completed' }
    /\ UNCHANGED << tick, id, cur, alive, pend, queue, reserved, swaps, lastId >>

Stamp ==
    /\ StampN > 0
    /\ queue' = queue \o [ i \in 1..StampN |-> << pend[i][1], Tag >> ]
    /\ pend' = SubSeq(pend, StampN + 1, Len(pend))
    /\ UNCHANGED << tick, phase, id, snap, val, cur, alive, reserved, signalled, completed, swaps, lastId >>

Retire ==
    /\ queue # << >>
    /\ Head(queue)[2] <= completed
    /\ alive' = alive \ { Head(queue)[1] }
    /\ queue' = Tail(queue)
    /\ UNCHANGED << tick, phase, id, snap, val, cur, pend, reserved, signalled, completed, swaps, lastId >>

AllDone == tick = Ticks /\ \A f \in Frames : Finished(f)

Drain ==
    /\ AllDone
    /\ Pending = {}
    /\ (queue # << >> \/ pend # << >>)
    /\ alive' = alive \ ({ queue[i][1] : i \in 1..Len(queue) } \cup { pend[i][1] : i \in 1..Len(pend) })
    /\ queue' = << >>
    /\ pend' = << >>
    /\ UNCHANGED << tick, phase, id, snap, val, cur, reserved, signalled, completed, swaps, lastId >>

Terminated ==
    /\ AllDone /\ Pending = {} /\ queue = << >> /\ pend = << >>
    /\ UNCHANGED vars

\* R4: Stamp and Retire run as soon as enabled (see header)
Urgent == StampN > 0 \/ (queue # << >> /\ Head(queue)[2] <= completed)

Next ==
    \/ Stamp \/ Retire
    \/ /\ ~Urgent
       /\ \/ ExtractKeep \/ Publish \/ Gpu \/ Drain \/ Terminated
          \/ \E f \in Frames : Begin(f) \/ Submit(f) \/ FailReserved(f) \/ FailEarly(f) \/ Persist(f)

Spec == Init /\ [][Next]_vars /\ WF_vars(Next)

\* a frame still recording, or submitted and not yet complete, reads only live versions
Safe ==
    \A f \in Frames :
        (phase[f] = "snapped" \/ (phase[f] = "submitted" /\ val[f] > completed)) => snap[f] \in alive

\* the ripe queue stays sorted by tag, so popping only the head never blocks a ripe entry
Sorted == \A i \in 1..Len(queue) - 1 : queue[i][2] <= queue[i + 1][2]

\* no leak: everything replaced is destroyed, only the current version survives
NoLeak == <>[](queue = << >> /\ pend = << >> /\ alive = { cur })

=============================================================================
