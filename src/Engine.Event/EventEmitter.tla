---------------------------- MODULE EventEmitter ----------------------------
(* Model of EmitterCore in EventEmitter.hpp (emit, remove; on() is folded into the
   initial registration because handles are never reused).
   State: _listener (registered) and _active (running: the handle each context is
   calling). "Removed" is "not registered"; "in flight" is "some _active entry has
   the handle".
   Every SpinMutex section touches only guarded state and never blocks, so each is
   one atomic step. The poll loop in remove() (lock; look for handle in _active;
   unlock; relax()) is folded into one `await`: same safety behaviours, and it makes
   CHECK_DEADLOCK meaningful (a livelocked poll would otherwise hide as a cycle).
   relax() and executionContextId() come from Engine.Common/Concurrent/ExecutionContext
   and the scheduler hooks; the fiber park/yield handshake is covered by Schedule.tla.
   Nested emits from a listener are folded (call depth 1): re-entrancy is
   "running[self] /= None", the same test as any_of(_active, ctx == self).
   The listener may throw; the scope guard makes EExit run on both paths, and a throw
   (or a stateful cancel) ends the emit, so EExit may drop the rest of the snapshot.
   remove()'s first lock section (erase, re-entrancy test, isActive fast path) is split
   into RLock and the first RWait poll; harmless because after the erase no new _active
   entry for h can appear (EEnter re-checks registered), so the extra interleaving only
   adds behaviours.
   Run (from src/Engine.Event):
     java -cp ../../verify/tla2tools.jar pcal.trans EventEmitter.tla
     java -XX:+UseParallelGC -Xmx4g -XX:MaxDirectMemorySize=2g -cp ../../verify/tla2tools.jar tlc2.TLC -workers 4 -cleanup EventEmitter.tla *)
EXTENDS Naturals, FiniteSets, Sequences, TLC

CONSTANTS Procs, Listeners, MaxOps, None

(* --algorithm EventEmitter
variables
    registered = [l \in Listeners |-> TRUE],   \* _listener contains l
    running    = [p \in Procs |-> None],       \* _active entry of p (the handle it is calling)
    removeDone = [l \in Listeners |-> FALSE];  \* ghost: a non-reentrant remove(l) returned

define
    \* Contract: after a non-reentrant remove(l) returned (found or not), l is not running,
    \* and cannot start again (EEnter re-checks registered).
    NoCallAfterRemove ==
        \A l \in Listeners : removeDone[l] => \A p \in Procs : running[p] /= l
    RemoveReturns ==
        \A p \in Procs : (pc[p] = "RWait") ~> (pc[p] /= "RWait")
end define;

procedure Remove(h)
variables wait = FALSE;
begin
RLock:                                  \* SpinMutex: erase; reentrant (own ctx in _active)?
    registered[h] := FALSE;
    wait := running[self] = None;
RWait:                                  \* for(;;) { relax(); lock; no _active entry with h ? return }
    if wait then
        await \A p \in Procs : running[p] /= h;
    end if;
    if running[self] = None then        \* ghost: every non-reentrant return, found or not
        removeDone[h] := TRUE;
    end if;
RRet:                                   \* return restores wait from the stack
    return;
end procedure;

fair process ctx \in Procs
variables ops = 0, snap = {}, cur = None, tgt = None;
begin
Loop:
    while ops < MaxOps do
        ops := ops + 1;
        either
        ESnap:                          \* SpinMutex: copy _listener values
            snap := {l \in Listeners : registered[l]};
        EIter:
            while snap /= {} do
                with l \in snap do      \* any order (superset of map order)
                    cur := l;
                    snap := snap \ {l};
                end with;
        EEnter:                         \* SpinMutex: skip erased; push _active
                if ~registered[cur] then
                    cur := None;
                    goto EIter;
                else
                    running[self] := cur;
                end if;
        ECall:                          \* fn(event): returns, throws, or removes a listener
                either
                    goto EExit;
                or
                    with l \in Listeners do tgt := l; end with;
        EReRemove:
                    call Remove(tgt);
                end either;
        EExit:                          \* scope guard (return and throw): pop _active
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
        RReset:
            tgt := None;
        end either;
    end while;
end process;
end algorithm; *)
\* BEGIN TRANSLATION
CONSTANT defaultInitValue
VARIABLES registered, running, removeDone, pc, stack

(* define statement *)
NoCallAfterRemove ==
    \A l \in Listeners : removeDone[l] => \A p \in Procs : running[p] /= l
RemoveReturns ==
    \A p \in Procs : (pc[p] = "RWait") ~> (pc[p] /= "RWait")

VARIABLES h, wait, ops, snap, cur, tgt

vars == << registered, running, removeDone, pc, stack, h, wait, ops, snap, 
           cur, tgt >>

ProcSet == (Procs)

Init == (* Global variables *)
        /\ registered = [l \in Listeners |-> TRUE]
        /\ running = [p \in Procs |-> None]
        /\ removeDone = [l \in Listeners |-> FALSE]
        (* Procedure Remove *)
        /\ h = [ self \in ProcSet |-> defaultInitValue]
        /\ wait = [ self \in ProcSet |-> FALSE]
        (* Process ctx *)
        /\ ops = [self \in Procs |-> 0]
        /\ snap = [self \in Procs |-> {}]
        /\ cur = [self \in Procs |-> None]
        /\ tgt = [self \in Procs |-> None]
        /\ stack = [self \in ProcSet |-> << >>]
        /\ pc = [self \in ProcSet |-> "Loop"]

RLock(self) == /\ pc[self] = "RLock"
               /\ registered' = [registered EXCEPT ![h[self]] = FALSE]
               /\ wait' = [wait EXCEPT ![self] = running[self] = None]
               /\ pc' = [pc EXCEPT ![self] = "RWait"]
               /\ UNCHANGED << running, removeDone, stack, h, ops, snap, cur, 
                               tgt >>

RWait(self) == /\ pc[self] = "RWait"
               /\ IF wait[self]
                     THEN /\ \A p \in Procs : running[p] /= h[self]
                     ELSE /\ TRUE
               /\ IF running[self] = None
                     THEN /\ removeDone' = [removeDone EXCEPT ![h[self]] = TRUE]
                     ELSE /\ TRUE
                          /\ UNCHANGED removeDone
               /\ pc' = [pc EXCEPT ![self] = "RRet"]
               /\ UNCHANGED << registered, running, stack, h, wait, ops, snap, 
                               cur, tgt >>

RRet(self) == /\ pc[self] = "RRet"
              /\ pc' = [pc EXCEPT ![self] = Head(stack[self]).pc]
              /\ wait' = [wait EXCEPT ![self] = Head(stack[self]).wait]
              /\ h' = [h EXCEPT ![self] = Head(stack[self]).h]
              /\ stack' = [stack EXCEPT ![self] = Tail(stack[self])]
              /\ UNCHANGED << registered, running, removeDone, ops, snap, cur, 
                              tgt >>

Remove(self) == RLock(self) \/ RWait(self) \/ RRet(self)

Loop(self) == /\ pc[self] = "Loop"
              /\ IF ops[self] < MaxOps
                    THEN /\ ops' = [ops EXCEPT ![self] = ops[self] + 1]
                         /\ \/ /\ pc' = [pc EXCEPT ![self] = "ESnap"]
                               /\ tgt' = tgt
                            \/ /\ \E l \in Listeners:
                                    tgt' = [tgt EXCEPT ![self] = l]
                               /\ pc' = [pc EXCEPT ![self] = "ROut"]
                    ELSE /\ pc' = [pc EXCEPT ![self] = "Done"]
                         /\ UNCHANGED << ops, tgt >>
              /\ UNCHANGED << registered, running, removeDone, stack, h, wait, 
                              snap, cur >>

ESnap(self) == /\ pc[self] = "ESnap"
               /\ snap' = [snap EXCEPT ![self] = {l \in Listeners : registered[l]}]
               /\ pc' = [pc EXCEPT ![self] = "EIter"]
               /\ UNCHANGED << registered, running, removeDone, stack, h, wait, 
                               ops, cur, tgt >>

EIter(self) == /\ pc[self] = "EIter"
               /\ IF snap[self] /= {}
                     THEN /\ \E l \in snap[self]:
                               /\ cur' = [cur EXCEPT ![self] = l]
                               /\ snap' = [snap EXCEPT ![self] = snap[self] \ {l}]
                          /\ pc' = [pc EXCEPT ![self] = "EEnter"]
                     ELSE /\ pc' = [pc EXCEPT ![self] = "Loop"]
                          /\ UNCHANGED << snap, cur >>
               /\ UNCHANGED << registered, running, removeDone, stack, h, wait, 
                               ops, tgt >>

EEnter(self) == /\ pc[self] = "EEnter"
                /\ IF ~registered[cur[self]]
                      THEN /\ cur' = [cur EXCEPT ![self] = None]
                           /\ pc' = [pc EXCEPT ![self] = "EIter"]
                           /\ UNCHANGED running
                      ELSE /\ running' = [running EXCEPT ![self] = cur[self]]
                           /\ pc' = [pc EXCEPT ![self] = "ECall"]
                           /\ cur' = cur
                /\ UNCHANGED << registered, removeDone, stack, h, wait, ops, 
                                snap, tgt >>

ECall(self) == /\ pc[self] = "ECall"
               /\ \/ /\ pc' = [pc EXCEPT ![self] = "EExit"]
                     /\ tgt' = tgt
                  \/ /\ \E l \in Listeners:
                          tgt' = [tgt EXCEPT ![self] = l]
                     /\ pc' = [pc EXCEPT ![self] = "EReRemove"]
               /\ UNCHANGED << registered, running, removeDone, stack, h, wait, 
                               ops, snap, cur >>

EReRemove(self) == /\ pc[self] = "EReRemove"
                   /\ /\ h' = [h EXCEPT ![self] = tgt[self]]
                      /\ stack' = [stack EXCEPT ![self] = << [ procedure |->  "Remove",
                                                               pc        |->  "EExit",
                                                               wait      |->  wait[self],
                                                               h         |->  h[self] ] >>
                                                           \o stack[self]]
                   /\ wait' = [wait EXCEPT ![self] = FALSE]
                   /\ pc' = [pc EXCEPT ![self] = "RLock"]
                   /\ UNCHANGED << registered, running, removeDone, ops, snap, 
                                   cur, tgt >>

EExit(self) == /\ pc[self] = "EExit"
               /\ running' = [running EXCEPT ![self] = None]
               /\ cur' = [cur EXCEPT ![self] = None]
               /\ tgt' = [tgt EXCEPT ![self] = None]
               /\ \E s \in {snap[self], {}}:
                    snap' = [snap EXCEPT ![self] = s]
               /\ pc' = [pc EXCEPT ![self] = "EIter"]
               /\ UNCHANGED << registered, removeDone, stack, h, wait, ops >>

ROut(self) == /\ pc[self] = "ROut"
              /\ /\ h' = [h EXCEPT ![self] = tgt[self]]
                 /\ stack' = [stack EXCEPT ![self] = << [ procedure |->  "Remove",
                                                          pc        |->  "RReset",
                                                          wait      |->  wait[self],
                                                          h         |->  h[self] ] >>
                                                      \o stack[self]]
              /\ wait' = [wait EXCEPT ![self] = FALSE]
              /\ pc' = [pc EXCEPT ![self] = "RLock"]
              /\ UNCHANGED << registered, running, removeDone, ops, snap, cur, 
                              tgt >>

RReset(self) == /\ pc[self] = "RReset"
                /\ tgt' = [tgt EXCEPT ![self] = None]
                /\ pc' = [pc EXCEPT ![self] = "Loop"]
                /\ UNCHANGED << registered, running, removeDone, stack, h, 
                                wait, ops, snap, cur >>

ctx(self) == Loop(self) \/ ESnap(self) \/ EIter(self) \/ EEnter(self)
                \/ ECall(self) \/ EReRemove(self) \/ EExit(self)
                \/ ROut(self) \/ RReset(self)

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == (\E self \in ProcSet: Remove(self))
           \/ (\E self \in Procs: ctx(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ \A self \in Procs : WF_vars(ctx(self)) /\ WF_vars(Remove(self))

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION

\* A remover inside a call never waits (a wait there is a self-deadlock).
\* (After the translation: it reads the procedure local wait.)
NoWaitInsideCall ==
    \A p \in Procs : (pc[p] = "RWait" /\ wait[p]) => running[p] = None
=============================================================================
