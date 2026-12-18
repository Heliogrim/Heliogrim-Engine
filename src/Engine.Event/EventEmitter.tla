---------------------------- MODULE EventEmitter ----------------------------
(* Model of EmitterCore in EventEmitter.hpp (emit, remove, waitIdle; on() is folded into the
   initial registration because handles are never reused).
   State: _listener (registered) and _active (running: the handle each context is
   calling). "Removed" is "not registered"; "in flight" is "some _active entry has
   the handle".
   Contract: remove(h) never blocks. It erases h under the lock, so no call of h starts after
   it returned; calls already running finish on their own listener reference. waitIdle(h) is a
   separate step for callers about to free state the listener does not own: it waits until no
   call of h is running, and is legal only outside any listener of the emitter (asserted in the
   code). The correct protocol never does it: ListenerWaits = FALSE removes the EWaitIn step, and with TRUE
   the step models the assert (abort, assertFired), which NoAssertFired turns into an error. The mutation
   runs set it to TRUE.
   The scope guard drops the listener reference (EDrop) and then erases the running entry (EErase), so
   waitIdle cannot return while a call still holds the reference (NoRefWithoutEntry).
   Modelling gaps: nesting deeper than one, multiple emitters, a waitIdle reached through another
   emitter's listener (not caught by the assert).
   Every SpinMutex section touches only guarded state and never blocks, so each is
   one atomic step. The poll loop in waitIdle() (lock; look for handle in _active;
   unlock; yield()) is folded into one `await`: same safety behaviours, and it makes
   CHECK_DEADLOCK meaningful (a livelocked poll would otherwise hide as a cycle).
   yield() and the context identity (fiber, else thread id) come from Engine.Scheduler;
   the fiber park/yield handshake is covered by Schedule.tla.
   Nested emits from a listener are folded (call depth 1). A listener may remove itself or a
   sibling, from several concurrent calls of the same listener (several contexts); remove()
   never waits, so no state is excluded.
   The listener may throw; the scope guard makes EDrop/EErase run on both paths, and a throw
   (or a stateful cancel) ends the emit, so EErase may drop the rest of the snapshot.
   Run (from src/Engine.Event):
     java -cp ../../verify/tla2tools.jar pcal.trans EventEmitter.tla
     java -XX:+UseParallelGC -Xmx4g -XX:MaxDirectMemorySize=2g -cp ../../verify/tla2tools.jar tlc2.TLC -workers 4 -cleanup EventEmitter.tla *)
EXTENDS Naturals, FiniteSets, Sequences, TLC

CONSTANTS Procs, Listeners, MaxOps, None, ListenerWaits

(* --algorithm EventEmitter
variables
    registered = [l \in Listeners |-> TRUE],   \* _listener contains l
    running    = [p \in Procs |-> None],       \* _active entry of p (the handle it is calling)
    holdsRef   = [p \in Procs |-> FALSE],      \* p holds the sptr of the listener it is calling
    returned   = [l \in Listeners |-> FALSE],  \* ghost: some remove(l) has returned
    late       = FALSE,                        \* ghost: a call started after a remove returned
    assertFired = FALSE;                       \* ghost: waitIdle asserted because it was called inside a call

define
    \* Contract: no call of l starts after a remove(l) returned (running calls may finish).
    NoCallStartsAfterRemove == ~late
    \* The assert of waitIdle never fires in the correct protocol.
    NoAssertFired == ~assertFired
    \* No call holds a listener reference once its running entry is gone (so waitIdle returning means released).
    NoRefWithoutEntry == \A p \in Procs : holdsRef[p] => running[p] /= None
    \* waitIdle is only ever waiting from outside every call (the in-call attempt is the EWaitIn assert).
    WaitOnlyOutsideCalls ==
        \A p \in Procs : pc[p] = "WWait" => running[p] = None
    RemoveReturns ==
        \A p \in Procs : (pc[p] = "RErase") ~> (pc[p] /= "RErase")
    WaitReturns ==
        \A p \in Procs : (pc[p] = "WWait") ~> (pc[p] /= "WWait")
end define;

procedure Remove(h)
begin
RErase:                                 \* SpinMutex: erase; never waits
    registered[h] := FALSE;
RRet:                                   \* every return, found or not
    returned[h] := TRUE;
    return;
end procedure;

procedure Wait(w)
begin
WWait:                                  \* for(;;) { lock; no _active entry with w ? return; yield() }
    await \A p \in Procs : running[p] /= w;
WRet:
    return;
end procedure;

fair process ctx \in Procs
variables ops = 0, snap = {}, cur = None, tgt = None;
begin
Loop:
    while ops < MaxOps do
        ops := ops + 1;
        either
        ESnap:                          \* SpinMutex: copy _listener keys
            snap := {l \in Listeners : registered[l]};
        EIter:
            while snap /= {} do
                with l \in snap do      \* any order (superset of map order)
                    cur := l;
                    snap := snap \ {l};
                end with;
        EEnter:                         \* SpinMutex: skip erased; take the reference; push _active
                if ~registered[cur] then
                    cur := None;
                    goto EIter;
                else
                    late := late \/ returned[cur];
                    running[self] := cur;
                    holdsRef[self] := TRUE;
                end if;
        ECall:                          \* fn(event): returns, throws, or removes a listener (itself or a sibling)
                either
                    goto EDrop;
                or
                    with l \in Listeners do tgt := l; end with;
        EReRemove:
                    call Remove(tgt);
                or
                    await ListenerWaits;
                    with l \in Listeners do tgt := l; end with;
        EWaitIn:                        \* waitIdle(tgt) from inside a listener: assertrt(not isActiveOn(ctx))
                    if running[self] /= None then
                        assertFired := TRUE;
                        holdsRef[self] := FALSE;
                        running[self] := None;  \* abort: the process ends, no call is left behind
                        goto Halt;
                    else
                        call Wait(tgt);
                    end if;
                end either;
        EDrop:                          \* scope guard (return and throw): drop the listener reference
                holdsRef[self] := FALSE;
        EErase:                         \* SpinMutex: pop _active
                running[self] := None;
                cur := None;
                tgt := None;
                \* a throw propagates out of forEach and a stateful cancel breaks: rest of snapshot skipped
                with s \in {snap, {}} do snap := s; end with;
            end while;
        or
            with l \in Listeners do tgt := l; end with;
        ROut:
            call Remove(tgt);
        WOut:                           \* removeAndWait pattern: outside any call
            either
                call Wait(tgt);
            or
                skip;
            end either;
        RReset:
            tgt := None;
        end either;
    end while;
Halt:
    skip;
end process;
end algorithm; *)
\* BEGIN TRANSLATION
CONSTANT defaultInitValue
VARIABLES registered, running, holdsRef, returned, late, assertFired, pc, 
          stack

(* define statement *)
NoCallStartsAfterRemove == ~late

NoAssertFired == ~assertFired

NoRefWithoutEntry == \A p \in Procs : holdsRef[p] => running[p] /= None

WaitOnlyOutsideCalls ==
    \A p \in Procs : pc[p] = "WWait" => running[p] = None
RemoveReturns ==
    \A p \in Procs : (pc[p] = "RErase") ~> (pc[p] /= "RErase")
WaitReturns ==
    \A p \in Procs : (pc[p] = "WWait") ~> (pc[p] /= "WWait")

VARIABLES h, w, ops, snap, cur, tgt

vars == << registered, running, holdsRef, returned, late, assertFired, pc, 
           stack, h, w, ops, snap, cur, tgt >>

ProcSet == (Procs)

Init == (* Global variables *)
        /\ registered = [l \in Listeners |-> TRUE]
        /\ running = [p \in Procs |-> None]
        /\ holdsRef = [p \in Procs |-> FALSE]
        /\ returned = [l \in Listeners |-> FALSE]
        /\ late = FALSE
        /\ assertFired = FALSE
        (* Procedure Remove *)
        /\ h = [ self \in ProcSet |-> defaultInitValue]
        (* Procedure Wait *)
        /\ w = [ self \in ProcSet |-> defaultInitValue]
        (* Process ctx *)
        /\ ops = [self \in Procs |-> 0]
        /\ snap = [self \in Procs |-> {}]
        /\ cur = [self \in Procs |-> None]
        /\ tgt = [self \in Procs |-> None]
        /\ stack = [self \in ProcSet |-> << >>]
        /\ pc = [self \in ProcSet |-> "Loop"]

RErase(self) == /\ pc[self] = "RErase"
                /\ registered' = [registered EXCEPT ![h[self]] = FALSE]
                /\ pc' = [pc EXCEPT ![self] = "RRet"]
                /\ UNCHANGED << running, holdsRef, returned, late, assertFired, 
                                stack, h, w, ops, snap, cur, tgt >>

RRet(self) == /\ pc[self] = "RRet"
              /\ returned' = [returned EXCEPT ![h[self]] = TRUE]
              /\ pc' = [pc EXCEPT ![self] = Head(stack[self]).pc]
              /\ h' = [h EXCEPT ![self] = Head(stack[self]).h]
              /\ stack' = [stack EXCEPT ![self] = Tail(stack[self])]
              /\ UNCHANGED << registered, running, holdsRef, late, assertFired, 
                              w, ops, snap, cur, tgt >>

Remove(self) == RErase(self) \/ RRet(self)

WWait(self) == /\ pc[self] = "WWait"
               /\ \A p \in Procs : running[p] /= w[self]
               /\ pc' = [pc EXCEPT ![self] = "WRet"]
               /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                               assertFired, stack, h, w, ops, snap, cur, tgt >>

WRet(self) == /\ pc[self] = "WRet"
              /\ pc' = [pc EXCEPT ![self] = Head(stack[self]).pc]
              /\ w' = [w EXCEPT ![self] = Head(stack[self]).w]
              /\ stack' = [stack EXCEPT ![self] = Tail(stack[self])]
              /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                              assertFired, h, ops, snap, cur, tgt >>

Wait(self) == WWait(self) \/ WRet(self)

Loop(self) == /\ pc[self] = "Loop"
              /\ IF ops[self] < MaxOps
                    THEN /\ ops' = [ops EXCEPT ![self] = ops[self] + 1]
                         /\ \/ /\ pc' = [pc EXCEPT ![self] = "ESnap"]
                               /\ tgt' = tgt
                            \/ /\ \E l \in Listeners:
                                    tgt' = [tgt EXCEPT ![self] = l]
                               /\ pc' = [pc EXCEPT ![self] = "ROut"]
                    ELSE /\ pc' = [pc EXCEPT ![self] = "Halt"]
                         /\ UNCHANGED << ops, tgt >>
              /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                              assertFired, stack, h, w, snap, cur >>

ESnap(self) == /\ pc[self] = "ESnap"
               /\ snap' = [snap EXCEPT ![self] = {l \in Listeners : registered[l]}]
               /\ pc' = [pc EXCEPT ![self] = "EIter"]
               /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                               assertFired, stack, h, w, ops, cur, tgt >>

EIter(self) == /\ pc[self] = "EIter"
               /\ IF snap[self] /= {}
                     THEN /\ \E l \in snap[self]:
                               /\ cur' = [cur EXCEPT ![self] = l]
                               /\ snap' = [snap EXCEPT ![self] = snap[self] \ {l}]
                          /\ pc' = [pc EXCEPT ![self] = "EEnter"]
                     ELSE /\ pc' = [pc EXCEPT ![self] = "Loop"]
                          /\ UNCHANGED << snap, cur >>
               /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                               assertFired, stack, h, w, ops, tgt >>

EEnter(self) == /\ pc[self] = "EEnter"
                /\ IF ~registered[cur[self]]
                      THEN /\ cur' = [cur EXCEPT ![self] = None]
                           /\ pc' = [pc EXCEPT ![self] = "EIter"]
                           /\ UNCHANGED << running, holdsRef, late >>
                      ELSE /\ late' = (late \/ returned[cur[self]])
                           /\ running' = [running EXCEPT ![self] = cur[self]]
                           /\ holdsRef' = [holdsRef EXCEPT ![self] = TRUE]
                           /\ pc' = [pc EXCEPT ![self] = "ECall"]
                           /\ cur' = cur
                /\ UNCHANGED << registered, returned, assertFired, stack, h, w, 
                                ops, snap, tgt >>

ECall(self) == /\ pc[self] = "ECall"
               /\ \/ /\ pc' = [pc EXCEPT ![self] = "EDrop"]
                     /\ tgt' = tgt
                  \/ /\ \E l \in Listeners:
                          tgt' = [tgt EXCEPT ![self] = l]
                     /\ pc' = [pc EXCEPT ![self] = "EReRemove"]
                  \/ /\ ListenerWaits
                     /\ \E l \in Listeners:
                          tgt' = [tgt EXCEPT ![self] = l]
                     /\ pc' = [pc EXCEPT ![self] = "EWaitIn"]
               /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                               assertFired, stack, h, w, ops, snap, cur >>

EReRemove(self) == /\ pc[self] = "EReRemove"
                   /\ /\ h' = [h EXCEPT ![self] = tgt[self]]
                      /\ stack' = [stack EXCEPT ![self] = << [ procedure |->  "Remove",
                                                               pc        |->  "EDrop",
                                                               h         |->  h[self] ] >>
                                                           \o stack[self]]
                   /\ pc' = [pc EXCEPT ![self] = "RErase"]
                   /\ UNCHANGED << registered, running, holdsRef, returned, 
                                   late, assertFired, w, ops, snap, cur, tgt >>

EWaitIn(self) == /\ pc[self] = "EWaitIn"
                 /\ IF running[self] /= None
                       THEN /\ assertFired' = TRUE
                            /\ holdsRef' = [holdsRef EXCEPT ![self] = FALSE]
                            /\ running' = [running EXCEPT ![self] = None]
                            /\ pc' = [pc EXCEPT ![self] = "Halt"]
                            /\ UNCHANGED << stack, w >>
                       ELSE /\ /\ stack' = [stack EXCEPT ![self] = << [ procedure |->  "Wait",
                                                                        pc        |->  "EDrop",
                                                                        w         |->  w[self] ] >>
                                                                    \o stack[self]]
                               /\ w' = [w EXCEPT ![self] = tgt[self]]
                            /\ pc' = [pc EXCEPT ![self] = "WWait"]
                            /\ UNCHANGED << running, holdsRef, assertFired >>
                 /\ UNCHANGED << registered, returned, late, h, ops, snap, cur, 
                                 tgt >>

EDrop(self) == /\ pc[self] = "EDrop"
               /\ holdsRef' = [holdsRef EXCEPT ![self] = FALSE]
               /\ pc' = [pc EXCEPT ![self] = "EErase"]
               /\ UNCHANGED << registered, running, returned, late, 
                               assertFired, stack, h, w, ops, snap, cur, tgt >>

EErase(self) == /\ pc[self] = "EErase"
                /\ running' = [running EXCEPT ![self] = None]
                /\ cur' = [cur EXCEPT ![self] = None]
                /\ tgt' = [tgt EXCEPT ![self] = None]
                /\ \E s \in {snap[self], {}}:
                     snap' = [snap EXCEPT ![self] = s]
                /\ pc' = [pc EXCEPT ![self] = "EIter"]
                /\ UNCHANGED << registered, holdsRef, returned, late, 
                                assertFired, stack, h, w, ops >>

ROut(self) == /\ pc[self] = "ROut"
              /\ /\ h' = [h EXCEPT ![self] = tgt[self]]
                 /\ stack' = [stack EXCEPT ![self] = << [ procedure |->  "Remove",
                                                          pc        |->  "WOut",
                                                          h         |->  h[self] ] >>
                                                      \o stack[self]]
              /\ pc' = [pc EXCEPT ![self] = "RErase"]
              /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                              assertFired, w, ops, snap, cur, tgt >>

WOut(self) == /\ pc[self] = "WOut"
              /\ \/ /\ /\ stack' = [stack EXCEPT ![self] = << [ procedure |->  "Wait",
                                                                pc        |->  "RReset",
                                                                w         |->  w[self] ] >>
                                                            \o stack[self]]
                       /\ w' = [w EXCEPT ![self] = tgt[self]]
                    /\ pc' = [pc EXCEPT ![self] = "WWait"]
                 \/ /\ TRUE
                    /\ pc' = [pc EXCEPT ![self] = "RReset"]
                    /\ UNCHANGED <<stack, w>>
              /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                              assertFired, h, ops, snap, cur, tgt >>

RReset(self) == /\ pc[self] = "RReset"
                /\ tgt' = [tgt EXCEPT ![self] = None]
                /\ pc' = [pc EXCEPT ![self] = "Loop"]
                /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                                assertFired, stack, h, w, ops, snap, cur >>

Halt(self) == /\ pc[self] = "Halt"
              /\ TRUE
              /\ pc' = [pc EXCEPT ![self] = "Done"]
              /\ UNCHANGED << registered, running, holdsRef, returned, late, 
                              assertFired, stack, h, w, ops, snap, cur, tgt >>

ctx(self) == Loop(self) \/ ESnap(self) \/ EIter(self) \/ EEnter(self)
                \/ ECall(self) \/ EReRemove(self) \/ EWaitIn(self)
                \/ EDrop(self) \/ EErase(self) \/ ROut(self) \/ WOut(self)
                \/ RReset(self) \/ Halt(self)

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == (\E self \in ProcSet: Remove(self) \/ Wait(self))
           \/ (\E self \in Procs: ctx(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ \A self \in Procs : WF_vars(ctx(self)) /\ WF_vars(Remove(self)) /\ WF_vars(Wait(self))

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION
=============================================================================

(* TLC run 2026-12-20 (4 workers, CHECK_DEADLOCK on, no CONSTRAINT), Listeners = {l1, l2}, MaxOps = 2:
   Invariants NoCallStartsAfterRemove WaitOnlyOutsideCalls NoAssertFired NoRefWithoutEntry, ListenerWaits = FALSE.
   Procs = {p1, p2}, full cfg incl. PROPERTIES: no error; 113045 states generated, 46808 distinct.
   Procs = {p1, p2, p3}, safety only (no PROPERTIES): no error; 26637113 generated, 7308984 distinct, depth 67, 52 s.
   Procs = {p1, p2, p3}, liveness only (PROPERTIES RemoveReturns WaitReturns, no INVARIANTS): no error;
      26637113 generated, 7308984 distinct, temporal check over 43853904 graph states, 67 min.
   Mutations (Procs = {p1, p2}, safety only), each found by TLC:
   M1 RErase `registered' = registered` -> NoCallStartsAfterRemove violated (612 distinct).
   M2a ListenerWaits = TRUE (a listener calls waitIdle on its own emitter; the assert fires) -> NoAssertFired
      violated (192 distinct).
   M2b ListenerWaits = TRUE and the EWaitIn assert guard replaced by FALSE (waitIdle polls inside a call) ->
      WaitOnlyOutsideCalls violated (146 distinct): the wait would be for its own call, a deadlock.
   M3 EDrop and EErase swapped (running entry erased before the reference is dropped) -> NoRefWithoutEntry
      violated (245 distinct). *)
