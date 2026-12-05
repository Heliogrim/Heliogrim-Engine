-------------------------- MODULE RetireQueueDrain --------------------------
(* Batch protocol of RetireQueue.cpp: take / run / settle, drain(owner) waiting
   for in-flight batches, and the drain() fixed point with close().
   RetireQueue.tla models the stamp/tag protocol and folds take+run into one
   Retire step; this module keeps them apart and drops tags and frames.
   Sequential consistency only (every RetireQueue step holds the one SpinMutex
   `_lock`; no Relacy, owner ruling Q-4).

   Modelled code paths (RetireQueue.cpp):
   - extract(): ETake = the lock hold that reserves, takes a ripe prefix
     (tags abstracted: any prefix of the entry list), then registers in
     `_running` last (c0cd08add). AllocFail = a bad_alloc on one of the reserves,
     thrown before any mutation, so it changes nothing.
     ERun = one item per step, outside the lock; ESettle = settle().
   - drain(owner): OTake takes the owner's entries from ripe and pending and
     registers; ORun, OSettle; OWait = the `_running.empty()` poll loop, one lock
     hold per check (the yield is folded into the next check). The `self`
     assertd is not modelled: the owner never calls it from inside an item.
   - drain(): SReg pushes `_draining`; STake/SRun/SSettle repeat until a batch
     is empty; SUnreg pops `_draining`. close() is SClose, before it
     (Graphics.cpp: close, then drain).
   - defer() from inside an item (Run macro): accepted when not closed or the
     thread is draining, else runs inline (the debug assert, counted in
     `inline`). Nested defers carry owner 0 (RetireSink::defer). The item's own
     free and its nested defer are one step: no other thread observes the order.
   - draining(): `closed \/ draining # {}`; items block on locks only when it
     is true, which needs the extractor stopped (DrainingIdle).
   Call-site assumptions: shutdown drain starts after the tick thread stopped
   extracting and after the renderer's drain(owner) returned.

   Mutation (CONSTANT): "none" = the code; "nowait" drain(owner) returns
   without the wait; "stale" registers in `_running` before the allocations
   (pre-c0cd08add), so a bad_alloc leaves a stale entry; "once" drain() runs one
   batch only.
   Runs (TLC, -workers 4, Owner=1, MaxNested=3, Iters=3; MaxNested=2/Iters=2
   gives 790 distinct states):
   base (RetireQueueDrain.cfg): no error (OwnerSafe, NoInline, AllRan,
     DrainingIdle, OwnerReturns, Terminates, deadlock), 1,529 distinct states, 0 s
   nowait (RetireQueueDrainM1.cfg): Invariant OwnerSafe is violated, 0 s
   stale (RetireQueueDrainM2.cfg): Temporal properties were violated (the
     owner polls a stale `_running` entry forever), 3,251 distinct states, 0 s
   once (RetireQueueDrainM3.cfg): Invariant AllRan is violated, 0 s *)
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS Owner, MaxNested, Iters, Mutation

\* two entries of the owner around one of another owner (0)
InitOwners == << Owner, 0, Owner >>

MaxId == Len(InitOwners) + MaxNested
Procs == { "ext", "owner", "shutdown" }

(* --algorithm RetireQueueDrain
variables
    queue = [ i \in 1..Len(InitOwners) |-> i ],
    ownerOf = [ i \in 1..MaxId |-> IF i <= Len(InitOwners) THEN InitOwners[i] ELSE 0 ],
    alive = 1..Len(InitOwners),
    next = Len(InitOwners) + 1,
    running = [ p \in Procs |-> 0 ],
    draining = {},
    closed = FALSE,
    inline = 0;

define
    Total == running["ext"] + running["owner"] + running["shutdown"]
    IsDraining == closed \/ draining # {}
    \* drain(owner) returned: no entry of the owner is still waiting to run, taken or not
    OwnerSafe == pc["owner"] = "Done" => \A e \in alive : ownerOf[e] # Owner
    \* no defer ran inline after close (the debug assert in defer)
    NoInline == inline = 0
    \* drain() returned: nothing is left, nested defers included
    AllRan == pc["shutdown"] = "Done" => alive = {} /\ queue = << >>
    DrainingIdle == IsDraining => pc["ext"] = "Done"
    OwnerReturns == <>(pc["owner"] = "Done")
    Terminates == <>(\A p \in Procs : pc[p] = "Done")
end define;

macro Run(me) begin
    \* nested: the item defers one more entry; accepted: defer() takes it into the list
    with nested \in IF next <= MaxId THEN { FALSE, TRUE } ELSE { FALSE },
         accepted = ~closed \/ me \in draining do
        alive := (alive \ { Head(batch) }) \cup (IF nested /\ accepted THEN { next } ELSE {});
        queue := IF nested /\ accepted THEN Append(queue, next) ELSE queue;
        inline := IF nested /\ ~accepted THEN inline + 1 ELSE inline;
        next := IF nested THEN next + 1 ELSE next;
        batch := Tail(batch);
    end with;
end macro;

fair process ext = "ext"
variables batch = << >>, iter = 0;
begin
E0:
    while iter < Iters do
        ETake:
            either
                \* AllocFail: thrown before any mutation
                if Mutation = "stale" then
                    running["ext"] := running["ext"] + 1;
                end if;
                iter := iter + 1;
                goto E0;
            or
                with k \in 0..Len(queue) do
                    batch := SubSeq(queue, 1, k);
                    queue := SubSeq(queue, k + 1, Len(queue));
                end with;
                running["ext"] := running["ext"] + 1;
            end either;
        ERun:
            while batch # << >> do
                Run("ext");
            end while;
        ESettle:
            running["ext"] := running["ext"] - 1;
            iter := iter + 1;
    end while;
end process;

fair process own = "owner"
variables batch = << >>;
begin
OTake:
    batch := SelectSeq(queue, LAMBDA e : ownerOf[e] = Owner);
    queue := SelectSeq(queue, LAMBDA e : ownerOf[e] # Owner);
    running["owner"] := running["owner"] + 1;
ORun:
    while batch # << >> do
        Run("owner");
    end while;
OSettle:
    running["owner"] := running["owner"] - 1;
OWait:
    while Mutation # "nowait" /\ Total # 0 do
        skip;
    end while;
end process;

fair process sd = "shutdown"
variables batch = << >>, size = 0;
begin
SStart:
    await pc["ext"] = "Done" /\ pc["owner"] = "Done";
SClose:
    closed := TRUE;
SReg:
    draining := draining \cup { "shutdown" };
SLoop:
    while TRUE do
        STake:
            batch := queue;
            size := Len(queue);
            queue := << >>;
            running["shutdown"] := running["shutdown"] + 1;
        SRun:
            while batch # << >> do
                Run("shutdown");
            end while;
        SSettle:
            running["shutdown"] := running["shutdown"] - 1;
            if size = 0 \/ Mutation = "once" then
                goto SUnreg;
            end if;
    end while;
SUnreg:
    draining := draining \ { "shutdown" };
end process;
end algorithm; *)
\* BEGIN TRANSLATION (chksum(pcal) = "65561e64" /\ chksum(tla) = "436c6d36")
\* Process variable batch of process ext at line 84 col 11 changed to batch_
\* Process variable batch of process own at line 114 col 11 changed to batch_o
VARIABLES queue, ownerOf, alive, next, running, draining, closed, inline, pc

(* define statement *)
Total == running["ext"] + running["owner"] + running["shutdown"]
IsDraining == closed \/ draining # {}

OwnerSafe == pc["owner"] = "Done" => \A e \in alive : ownerOf[e] # Owner

NoInline == inline = 0

AllRan == pc["shutdown"] = "Done" => alive = {} /\ queue = << >>
DrainingIdle == IsDraining => pc["ext"] = "Done"
OwnerReturns == <>(pc["owner"] = "Done")
Terminates == <>(\A p \in Procs : pc[p] = "Done")

VARIABLES batch_, iter, batch_o, batch, size

vars == << queue, ownerOf, alive, next, running, draining, closed, inline, pc, 
           batch_, iter, batch_o, batch, size >>

ProcSet == {"ext"} \cup {"owner"} \cup {"shutdown"}

Init == (* Global variables *)
        /\ queue = [ i \in 1..Len(InitOwners) |-> i ]
        /\ ownerOf = [ i \in 1..MaxId |-> IF i <= Len(InitOwners) THEN InitOwners[i] ELSE 0 ]
        /\ alive = 1..Len(InitOwners)
        /\ next = Len(InitOwners) + 1
        /\ running = [ p \in Procs |-> 0 ]
        /\ draining = {}
        /\ closed = FALSE
        /\ inline = 0
        (* Process ext *)
        /\ batch_ = << >>
        /\ iter = 0
        (* Process own *)
        /\ batch_o = << >>
        (* Process sd *)
        /\ batch = << >>
        /\ size = 0
        /\ pc = [self \in ProcSet |-> CASE self = "ext" -> "E0"
                                        [] self = "owner" -> "OTake"
                                        [] self = "shutdown" -> "SStart"]

E0 == /\ pc["ext"] = "E0"
      /\ IF iter < Iters
            THEN /\ pc' = [pc EXCEPT !["ext"] = "ETake"]
            ELSE /\ pc' = [pc EXCEPT !["ext"] = "Done"]
      /\ UNCHANGED << queue, ownerOf, alive, next, running, draining, closed, 
                      inline, batch_, iter, batch_o, batch, size >>

ETake == /\ pc["ext"] = "ETake"
         /\ \/ /\ IF Mutation = "stale"
                     THEN /\ running' = [running EXCEPT !["ext"] = running["ext"] + 1]
                     ELSE /\ TRUE
                          /\ UNCHANGED running
               /\ iter' = iter + 1
               /\ pc' = [pc EXCEPT !["ext"] = "E0"]
               /\ UNCHANGED <<queue, batch_>>
            \/ /\ \E k \in 0..Len(queue):
                    /\ batch_' = SubSeq(queue, 1, k)
                    /\ queue' = SubSeq(queue, k + 1, Len(queue))
               /\ running' = [running EXCEPT !["ext"] = running["ext"] + 1]
               /\ pc' = [pc EXCEPT !["ext"] = "ERun"]
               /\ iter' = iter
         /\ UNCHANGED << ownerOf, alive, next, draining, closed, inline, 
                         batch_o, batch, size >>

ERun == /\ pc["ext"] = "ERun"
        /\ IF batch_ # << >>
              THEN /\ \E nested \in IF next <= MaxId THEN { FALSE, TRUE } ELSE { FALSE }:
                        LET accepted == ~closed \/ "ext" \in draining IN
                          /\ alive' = ((alive \ { Head(batch_) }) \cup (IF nested /\ accepted THEN { next } ELSE {}))
                          /\ queue' = (IF nested /\ accepted THEN Append(queue, next) ELSE queue)
                          /\ inline' = (IF nested /\ ~accepted THEN inline + 1 ELSE inline)
                          /\ next' = IF nested THEN next + 1 ELSE next
                          /\ batch_' = Tail(batch_)
                   /\ pc' = [pc EXCEPT !["ext"] = "ERun"]
              ELSE /\ pc' = [pc EXCEPT !["ext"] = "ESettle"]
                   /\ UNCHANGED << queue, alive, next, inline, batch_ >>
        /\ UNCHANGED << ownerOf, running, draining, closed, iter, batch_o, 
                        batch, size >>

ESettle == /\ pc["ext"] = "ESettle"
           /\ running' = [running EXCEPT !["ext"] = running["ext"] - 1]
           /\ iter' = iter + 1
           /\ pc' = [pc EXCEPT !["ext"] = "E0"]
           /\ UNCHANGED << queue, ownerOf, alive, next, draining, closed, 
                           inline, batch_, batch_o, batch, size >>

ext == E0 \/ ETake \/ ERun \/ ESettle

OTake == /\ pc["owner"] = "OTake"
         /\ batch_o' = SelectSeq(queue, LAMBDA e : ownerOf[e] = Owner)
         /\ queue' = SelectSeq(queue, LAMBDA e : ownerOf[e] # Owner)
         /\ running' = [running EXCEPT !["owner"] = running["owner"] + 1]
         /\ pc' = [pc EXCEPT !["owner"] = "ORun"]
         /\ UNCHANGED << ownerOf, alive, next, draining, closed, inline, 
                         batch_, iter, batch, size >>

ORun == /\ pc["owner"] = "ORun"
        /\ IF batch_o # << >>
              THEN /\ \E nested \in IF next <= MaxId THEN { FALSE, TRUE } ELSE { FALSE }:
                        LET accepted == ~closed \/ "owner" \in draining IN
                          /\ alive' = ((alive \ { Head(batch_o) }) \cup (IF nested /\ accepted THEN { next } ELSE {}))
                          /\ queue' = (IF nested /\ accepted THEN Append(queue, next) ELSE queue)
                          /\ inline' = (IF nested /\ ~accepted THEN inline + 1 ELSE inline)
                          /\ next' = IF nested THEN next + 1 ELSE next
                          /\ batch_o' = Tail(batch_o)
                   /\ pc' = [pc EXCEPT !["owner"] = "ORun"]
              ELSE /\ pc' = [pc EXCEPT !["owner"] = "OSettle"]
                   /\ UNCHANGED << queue, alive, next, inline, batch_o >>
        /\ UNCHANGED << ownerOf, running, draining, closed, batch_, iter, 
                        batch, size >>

OSettle == /\ pc["owner"] = "OSettle"
           /\ running' = [running EXCEPT !["owner"] = running["owner"] - 1]
           /\ pc' = [pc EXCEPT !["owner"] = "OWait"]
           /\ UNCHANGED << queue, ownerOf, alive, next, draining, closed, 
                           inline, batch_, iter, batch_o, batch, size >>

OWait == /\ pc["owner"] = "OWait"
         /\ IF Mutation # "nowait" /\ Total # 0
               THEN /\ TRUE
                    /\ pc' = [pc EXCEPT !["owner"] = "OWait"]
               ELSE /\ pc' = [pc EXCEPT !["owner"] = "Done"]
         /\ UNCHANGED << queue, ownerOf, alive, next, running, draining, 
                         closed, inline, batch_, iter, batch_o, batch, size >>

own == OTake \/ ORun \/ OSettle \/ OWait

SStart == /\ pc["shutdown"] = "SStart"
          /\ pc["ext"] = "Done" /\ pc["owner"] = "Done"
          /\ pc' = [pc EXCEPT !["shutdown"] = "SClose"]
          /\ UNCHANGED << queue, ownerOf, alive, next, running, draining, 
                          closed, inline, batch_, iter, batch_o, batch, size >>

SClose == /\ pc["shutdown"] = "SClose"
          /\ closed' = TRUE
          /\ pc' = [pc EXCEPT !["shutdown"] = "SReg"]
          /\ UNCHANGED << queue, ownerOf, alive, next, running, draining, 
                          inline, batch_, iter, batch_o, batch, size >>

SReg == /\ pc["shutdown"] = "SReg"
        /\ draining' = (draining \cup { "shutdown" })
        /\ pc' = [pc EXCEPT !["shutdown"] = "SLoop"]
        /\ UNCHANGED << queue, ownerOf, alive, next, running, closed, inline, 
                        batch_, iter, batch_o, batch, size >>

SLoop == /\ pc["shutdown"] = "SLoop"
         /\ pc' = [pc EXCEPT !["shutdown"] = "STake"]
         /\ UNCHANGED << queue, ownerOf, alive, next, running, draining, 
                         closed, inline, batch_, iter, batch_o, batch, size >>

STake == /\ pc["shutdown"] = "STake"
         /\ batch' = queue
         /\ size' = Len(queue)
         /\ queue' = << >>
         /\ running' = [running EXCEPT !["shutdown"] = running["shutdown"] + 1]
         /\ pc' = [pc EXCEPT !["shutdown"] = "SRun"]
         /\ UNCHANGED << ownerOf, alive, next, draining, closed, inline, 
                         batch_, iter, batch_o >>

SRun == /\ pc["shutdown"] = "SRun"
        /\ IF batch # << >>
              THEN /\ \E nested \in IF next <= MaxId THEN { FALSE, TRUE } ELSE { FALSE }:
                        LET accepted == ~closed \/ "shutdown" \in draining IN
                          /\ alive' = ((alive \ { Head(batch) }) \cup (IF nested /\ accepted THEN { next } ELSE {}))
                          /\ queue' = (IF nested /\ accepted THEN Append(queue, next) ELSE queue)
                          /\ inline' = (IF nested /\ ~accepted THEN inline + 1 ELSE inline)
                          /\ next' = IF nested THEN next + 1 ELSE next
                          /\ batch' = Tail(batch)
                   /\ pc' = [pc EXCEPT !["shutdown"] = "SRun"]
              ELSE /\ pc' = [pc EXCEPT !["shutdown"] = "SSettle"]
                   /\ UNCHANGED << queue, alive, next, inline, batch >>
        /\ UNCHANGED << ownerOf, running, draining, closed, batch_, iter, 
                        batch_o, size >>

SSettle == /\ pc["shutdown"] = "SSettle"
           /\ running' = [running EXCEPT !["shutdown"] = running["shutdown"] - 1]
           /\ IF size = 0 \/ Mutation = "once"
                 THEN /\ pc' = [pc EXCEPT !["shutdown"] = "SUnreg"]
                 ELSE /\ pc' = [pc EXCEPT !["shutdown"] = "SLoop"]
           /\ UNCHANGED << queue, ownerOf, alive, next, draining, closed, 
                           inline, batch_, iter, batch_o, batch, size >>

SUnreg == /\ pc["shutdown"] = "SUnreg"
          /\ draining' = draining \ { "shutdown" }
          /\ pc' = [pc EXCEPT !["shutdown"] = "Done"]
          /\ UNCHANGED << queue, ownerOf, alive, next, running, closed, inline, 
                          batch_, iter, batch_o, batch, size >>

sd == SStart \/ SClose \/ SReg \/ SLoop \/ STake \/ SRun \/ SSettle
         \/ SUnreg

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == ext \/ own \/ sd
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ WF_vars(ext)
        /\ WF_vars(own)
        /\ WF_vars(sd)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION 
=============================================================================
