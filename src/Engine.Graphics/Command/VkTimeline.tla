------------------------------ MODULE VkTimeline ------------------------------
(* Model of src/Engine.Graphics/Command/VkTimeline.cpp: one GPU advancing the
   timeline counter, the completer thread (complete()), N waiters calling
   waitable(v).wait(), and the owner running shutdown() then the destructor.
   lock is the SpinMutex _lock; sig is the Signal map; wake/wakeTarget model
   the host-signalled `wake` semaphore (wake is _wakeValue, wakeSem the
   semaphore counter: vkSignalSemaphore may fail with out-of-memory and leave
   wakeSem behind); CWait is vkWaitSemaphores WAIT_ANY with its 1 s VK_TIMEOUT
   branch, CFail its device-lost error branch; the CSet error branch is a
   failing vkGetSemaphoreCounterValue. Only the GPU raises `lost`.
   Checks: a wake is issued whenever a pending Signal is unreachable by the
   completer's wait (NoLostWakeup; a failed wake costs at most one timeout
   round, so liveness alone no longer catches a missing wake), every waiter
   returns, nothing touches the
   object after the destructor, and every process terminates.
   Waiters and the owner are weakly fair (fair). After a timeout the
   completer only try-locks (CTry): when the lock is held or a caller has
   announced itself (want = _contenders, WAcq/OAnn before the blocking
   acquire) it re-waits (CWait) without the lock, so a contender's acquire
   stays enabled while the completer loops. waitable() reads the counter first (WReg): it sets every pending
   Signal the counter reached and raises completed like CSet; a failing read
   (only possible once the device is lost) falls through to the slow path.
   Mutations: M1 waitable() skips the wake for a value below
   waitingFor (NoLostWakeup); M2 the stop branch skips setting pending
   Signals (deadlock); M4 the counter-read error branch in CSet skips the
   release (deadlock); M5 CWait without the timeout branch (deadlock);
   M6 the waitable() fast path raises completed without setting the Signals
   (NoLostWakeup).
   M7 CTry ignores want (liveness).
   Results (weak fairness): N=2/V=2 and N=3/V=3 clean for invariants,
   deadlock and liveness (N=3/V=3: 11,252,794 distinct states).
   Pruning is not modelled: waiters share-own their Signal (sptr), header.  *)
EXTENDS Naturals, FiniteSets, TLC

CONSTANTS N, V
Waiters == 1..N
Gpu == 100
Completer == 101
Owner == 102
Inf == V + 1
Pending(s) == {k \in 1..V : s[k] = "Pending"}
Min(S) == CHOOSE m \in S : \A o \in S : m <= o

(* --algorithm VkTimeline
variables
    counter = 0,            \* timeline counter value
    lock = FALSE,           \* _lock
    sig = [k \in 1..V |-> "None"],
    completed = 0,          \* _completed
    waitingFor = Inf,       \* _waitingFor
    want = 0,               \* _contenders
    wake = 0,               \* _wakeValue
    wakeSem = 0,            \* counter of `wake`, behind wake after a failed signal
    stopped = FALSE,        \* _stopped
    destroyed = FALSE,
    lost = FALSE,           \* device lost: vkWaitSemaphores returns an error
    target = Inf,           \* completer local: lowest pending value waited on
    wakeTarget = 1;         \* completer local: wake value waited on

define
    CTarget == IF Pending(sig) \cap (completed + 1..V) = {} THEN Inf
               ELSE Min(Pending(sig) \cap (completed + 1..V))
    NoLostWakeup ==
        pc[Completer] = "CWait" =>
            \/ wake >= wakeTarget
            \/ \A k \in Pending(sig) : k >= target
    NoUseAfterDestroy == destroyed => \A w \in Waiters : pc[w] = "Done"
    WaitersReturn == \A w \in Waiters : pc[w] = "WWait" ~> pc[w] = "Done"
    AllTerminate == <>(\A p \in Waiters \cup {Gpu, Completer, Owner} : pc[p] = "Done")
end define;

fair process gpu = Gpu
begin
GAdvance:
    while counter < V do
        either counter := counter + 1;
        or goto GDone;                      \* the GPU may never reach a value
        end either;
    end while;
GDone:
    either skip;
    or lost := TRUE;                    \* the device may be lost
    end either;
end process;

fair process completer = Completer
begin
CAcq:
    await ~lock;
    lock := TRUE;
CSet:
    either
        await lost;                         \* vkGetSemaphoreCounterValue fails
        sig := [k \in 1..V |-> IF sig[k] = "Pending" THEN "Set" ELSE sig[k]];
        stopped := TRUE;
        lock := FALSE;
        goto CDone;
    or
        sig := [k \in 1..V |-> IF k > completed /\ k <= counter /\ sig[k] = "Pending"
                               THEN "Set" ELSE sig[k]];
        completed := IF counter > completed THEN counter ELSE completed;
    end either;
CEval:
    if stopped then
        sig := [k \in 1..V |-> IF sig[k] = "Pending" THEN "Set" ELSE sig[k]];
        lock := FALSE;
        goto CDone;
    else
        target := CTarget;
        waitingFor := CTarget;
        wakeTarget := wake + 1;
        lock := FALSE;
    end if;
CWait:
    either
        await (target # Inf /\ counter >= target) \/ wakeSem >= wakeTarget \/ lost;
        if lost then
            goto CFail;                     \* vkWaitSemaphores returns an error
        else
            goto CAcq;
        end if;
    or                                      \* VK_TIMEOUT: re-evaluate
        await ~((target # Inf /\ counter >= target) \/ wakeSem >= wakeTarget \/ lost);
        goto CTry;
    end either;
CTry:                                       \* try_lock after a timeout
    if ~lock /\ want = 0 then
        lock := TRUE;
        goto CSet;
    else
        goto CWait;                         \* contended: skip the round
    end if;
CFail:
    await ~lock;
    lock := TRUE;
CFailSet:
    sig := [k \in 1..V |-> IF sig[k] = "Pending" THEN "Set" ELSE sig[k]];
    stopped := TRUE;
    lock := FALSE;
CDone:
    skip;
end process;

fair process waiter \in Waiters
variables myv = 0, reached = FALSE;
begin
WAcq:
    assert ~destroyed;
    want := want + 1;                       \* announce
WLock:
    await ~lock;
    lock := TRUE;
    want := want - 1;
WReg:
    with v \in 1..V do
        myv := v;
        if stopped then
            reached := TRUE;
        else
            \* counter first; the read only fails once the device is lost
            with rd \in (IF lost THEN BOOLEAN ELSE {TRUE}),
                 c = IF rd /\ v > completed /\ counter > completed THEN counter ELSE completed,
                 s2 = [k \in 1..V |-> IF k > completed /\ k <= c /\ sig[k] = "Pending"
                                     THEN "Set" ELSE sig[k]] do
                completed := c;
                if s2[v] # "None" then
                    sig := s2;                  \* share the existing Signal
                elsif v <= c then
                    sig := s2;
                    reached := TRUE;
                else
                    sig := [s2 EXCEPT ![v] = "Pending"];
                    if v < waitingFor then
                        either wakeSem := wake + 1;
                        or skip;                \* vkSignalSemaphore fails
                        end either;
                        wake := wake + 1;
                    end if;
                end if;
            end with;
        end if;
    end with;
    lock := FALSE;
WWait:
    assert ~destroyed;
    await reached \/ sig[myv] = "Set";
end process;

fair process owner = Owner
begin
OAnn:
    want := want + 1;                       \* announce
OAcq:
    await ~lock;
    lock := TRUE;
    want := want - 1;
OStop:
    if ~stopped then
        stopped := TRUE;
        either wakeSem := wake + 1;
        or skip;                            \* vkSignalSemaphore fails
        end either;
        wake := wake + 1;
    end if;
    lock := FALSE;
OJoin:
    await pc[Completer] = "Done";
OWaiters:                                   \* destructor precondition
    await \A w \in Waiters : pc[w] = "Done";
ODestroy:
    destroyed := TRUE;
end process;

end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES counter, lock, sig, completed, waitingFor, want, wake, wakeSem, 
          stopped, destroyed, lost, target, wakeTarget, pc

(* define statement *)
CTarget == IF Pending(sig) \cap (completed + 1..V) = {} THEN Inf
           ELSE Min(Pending(sig) \cap (completed + 1..V))
NoLostWakeup ==
    pc[Completer] = "CWait" =>
        \/ wake >= wakeTarget
        \/ \A k \in Pending(sig) : k >= target
NoUseAfterDestroy == destroyed => \A w \in Waiters : pc[w] = "Done"
WaitersReturn == \A w \in Waiters : pc[w] = "WWait" ~> pc[w] = "Done"
AllTerminate == <>(\A p \in Waiters \cup {Gpu, Completer, Owner} : pc[p] = "Done")

VARIABLES myv, reached

vars == << counter, lock, sig, completed, waitingFor, want, wake, wakeSem, 
           stopped, destroyed, lost, target, wakeTarget, pc, myv, reached >>

ProcSet == {Gpu} \cup {Completer} \cup (Waiters) \cup {Owner}

Init == (* Global variables *)
        /\ counter = 0
        /\ lock = FALSE
        /\ sig = [k \in 1..V |-> "None"]
        /\ completed = 0
        /\ waitingFor = Inf
        /\ want = 0
        /\ wake = 0
        /\ wakeSem = 0
        /\ stopped = FALSE
        /\ destroyed = FALSE
        /\ lost = FALSE
        /\ target = Inf
        /\ wakeTarget = 1
        (* Process waiter *)
        /\ myv = [self \in Waiters |-> 0]
        /\ reached = [self \in Waiters |-> FALSE]
        /\ pc = [self \in ProcSet |-> CASE self = Gpu -> "GAdvance"
                                        [] self = Completer -> "CAcq"
                                        [] self \in Waiters -> "WAcq"
                                        [] self = Owner -> "OAnn"]

GAdvance == /\ pc[Gpu] = "GAdvance"
            /\ IF counter < V
                  THEN /\ \/ /\ counter' = counter + 1
                             /\ pc' = [pc EXCEPT ![Gpu] = "GAdvance"]
                          \/ /\ pc' = [pc EXCEPT ![Gpu] = "GDone"]
                             /\ UNCHANGED counter
                  ELSE /\ pc' = [pc EXCEPT ![Gpu] = "GDone"]
                       /\ UNCHANGED counter
            /\ UNCHANGED << lock, sig, completed, waitingFor, want, wake, 
                            wakeSem, stopped, destroyed, lost, target, 
                            wakeTarget, myv, reached >>

GDone == /\ pc[Gpu] = "GDone"
         /\ \/ /\ TRUE
               /\ lost' = lost
            \/ /\ lost' = TRUE
         /\ pc' = [pc EXCEPT ![Gpu] = "Done"]
         /\ UNCHANGED << counter, lock, sig, completed, waitingFor, want, wake, 
                         wakeSem, stopped, destroyed, target, wakeTarget, myv, 
                         reached >>

gpu == GAdvance \/ GDone

CAcq == /\ pc[Completer] = "CAcq"
        /\ ~lock
        /\ lock' = TRUE
        /\ pc' = [pc EXCEPT ![Completer] = "CSet"]
        /\ UNCHANGED << counter, sig, completed, waitingFor, want, wake, 
                        wakeSem, stopped, destroyed, lost, target, wakeTarget, 
                        myv, reached >>

CSet == /\ pc[Completer] = "CSet"
        /\ \/ /\ lost
              /\ sig' = [k \in 1..V |-> IF sig[k] = "Pending" THEN "Set" ELSE sig[k]]
              /\ stopped' = TRUE
              /\ lock' = FALSE
              /\ pc' = [pc EXCEPT ![Completer] = "CDone"]
              /\ UNCHANGED completed
           \/ /\ sig' = [k \in 1..V |-> IF k > completed /\ k <= counter /\ sig[k] = "Pending"
                                        THEN "Set" ELSE sig[k]]
              /\ completed' = (IF counter > completed THEN counter ELSE completed)
              /\ pc' = [pc EXCEPT ![Completer] = "CEval"]
              /\ UNCHANGED <<lock, stopped>>
        /\ UNCHANGED << counter, waitingFor, want, wake, wakeSem, destroyed, 
                        lost, target, wakeTarget, myv, reached >>

CEval == /\ pc[Completer] = "CEval"
         /\ IF stopped
               THEN /\ sig' = [k \in 1..V |-> IF sig[k] = "Pending" THEN "Set" ELSE sig[k]]
                    /\ lock' = FALSE
                    /\ pc' = [pc EXCEPT ![Completer] = "CDone"]
                    /\ UNCHANGED << waitingFor, target, wakeTarget >>
               ELSE /\ target' = CTarget
                    /\ waitingFor' = CTarget
                    /\ wakeTarget' = wake + 1
                    /\ lock' = FALSE
                    /\ pc' = [pc EXCEPT ![Completer] = "CWait"]
                    /\ sig' = sig
         /\ UNCHANGED << counter, completed, want, wake, wakeSem, stopped, 
                         destroyed, lost, myv, reached >>

CWait == /\ pc[Completer] = "CWait"
         /\ \/ /\ (target # Inf /\ counter >= target) \/ wakeSem >= wakeTarget \/ lost
               /\ IF lost
                     THEN /\ pc' = [pc EXCEPT ![Completer] = "CFail"]
                     ELSE /\ pc' = [pc EXCEPT ![Completer] = "CAcq"]
            \/ /\ ~((target # Inf /\ counter >= target) \/ wakeSem >= wakeTarget \/ lost)
               /\ pc' = [pc EXCEPT ![Completer] = "CTry"]
         /\ UNCHANGED << counter, lock, sig, completed, waitingFor, want, wake, 
                         wakeSem, stopped, destroyed, lost, target, wakeTarget, 
                         myv, reached >>

CTry == /\ pc[Completer] = "CTry"
        /\ IF ~lock /\ want = 0
              THEN /\ lock' = TRUE
                   /\ pc' = [pc EXCEPT ![Completer] = "CSet"]
              ELSE /\ pc' = [pc EXCEPT ![Completer] = "CWait"]
                   /\ lock' = lock
        /\ UNCHANGED << counter, sig, completed, waitingFor, want, wake, 
                        wakeSem, stopped, destroyed, lost, target, wakeTarget, 
                        myv, reached >>

CFail == /\ pc[Completer] = "CFail"
         /\ ~lock
         /\ lock' = TRUE
         /\ pc' = [pc EXCEPT ![Completer] = "CFailSet"]
         /\ UNCHANGED << counter, sig, completed, waitingFor, want, wake, 
                         wakeSem, stopped, destroyed, lost, target, wakeTarget, 
                         myv, reached >>

CFailSet == /\ pc[Completer] = "CFailSet"
            /\ sig' = [k \in 1..V |-> IF sig[k] = "Pending" THEN "Set" ELSE sig[k]]
            /\ stopped' = TRUE
            /\ lock' = FALSE
            /\ pc' = [pc EXCEPT ![Completer] = "CDone"]
            /\ UNCHANGED << counter, completed, waitingFor, want, wake, 
                            wakeSem, destroyed, lost, target, wakeTarget, myv, 
                            reached >>

CDone == /\ pc[Completer] = "CDone"
         /\ TRUE
         /\ pc' = [pc EXCEPT ![Completer] = "Done"]
         /\ UNCHANGED << counter, lock, sig, completed, waitingFor, want, wake, 
                         wakeSem, stopped, destroyed, lost, target, wakeTarget, 
                         myv, reached >>

completer == CAcq \/ CSet \/ CEval \/ CWait \/ CTry \/ CFail \/ CFailSet
                \/ CDone

WAcq(self) == /\ pc[self] = "WAcq"
              /\ Assert(~destroyed, 
                        "Failure of assertion at line 148, column 5.")
              /\ want' = want + 1
              /\ pc' = [pc EXCEPT ![self] = "WLock"]
              /\ UNCHANGED << counter, lock, sig, completed, waitingFor, wake, 
                              wakeSem, stopped, destroyed, lost, target, 
                              wakeTarget, myv, reached >>

WLock(self) == /\ pc[self] = "WLock"
               /\ ~lock
               /\ lock' = TRUE
               /\ want' = want - 1
               /\ pc' = [pc EXCEPT ![self] = "WReg"]
               /\ UNCHANGED << counter, sig, completed, waitingFor, wake, 
                               wakeSem, stopped, destroyed, lost, target, 
                               wakeTarget, myv, reached >>

WReg(self) == /\ pc[self] = "WReg"
              /\ \E v \in 1..V:
                   /\ myv' = [myv EXCEPT ![self] = v]
                   /\ IF stopped
                         THEN /\ reached' = [reached EXCEPT ![self] = TRUE]
                              /\ UNCHANGED << sig, completed, wake, wakeSem >>
                         ELSE /\ \E rd \in (IF lost THEN BOOLEAN ELSE {TRUE}):
                                   LET c == IF rd /\ v > completed /\ counter > completed THEN counter ELSE completed IN
                                     LET s2 == [k \in 1..V |-> IF k > completed /\ k <= c /\ sig[k] = "Pending"
                                                              THEN "Set" ELSE sig[k]] IN
                                       /\ completed' = c
                                       /\ IF s2[v] # "None"
                                             THEN /\ sig' = s2
                                                  /\ UNCHANGED << wake, 
                                                                  wakeSem, 
                                                                  reached >>
                                             ELSE /\ IF v <= c
                                                        THEN /\ sig' = s2
                                                             /\ reached' = [reached EXCEPT ![self] = TRUE]
                                                             /\ UNCHANGED << wake, 
                                                                             wakeSem >>
                                                        ELSE /\ sig' = [s2 EXCEPT ![v] = "Pending"]
                                                             /\ IF v < waitingFor
                                                                   THEN /\ \/ /\ wakeSem' = wake + 1
                                                                           \/ /\ TRUE
                                                                              /\ UNCHANGED wakeSem
                                                                        /\ wake' = wake + 1
                                                                   ELSE /\ TRUE
                                                                        /\ UNCHANGED << wake, 
                                                                                        wakeSem >>
                                                             /\ UNCHANGED reached
              /\ lock' = FALSE
              /\ pc' = [pc EXCEPT ![self] = "WWait"]
              /\ UNCHANGED << counter, waitingFor, want, stopped, destroyed, 
                              lost, target, wakeTarget >>

WWait(self) == /\ pc[self] = "WWait"
               /\ Assert(~destroyed, 
                         "Failure of assertion at line 185, column 5.")
               /\ reached[self] \/ sig[myv[self]] = "Set"
               /\ pc' = [pc EXCEPT ![self] = "Done"]
               /\ UNCHANGED << counter, lock, sig, completed, waitingFor, want, 
                               wake, wakeSem, stopped, destroyed, lost, target, 
                               wakeTarget, myv, reached >>

waiter(self) == WAcq(self) \/ WLock(self) \/ WReg(self) \/ WWait(self)

OAnn == /\ pc[Owner] = "OAnn"
        /\ want' = want + 1
        /\ pc' = [pc EXCEPT ![Owner] = "OAcq"]
        /\ UNCHANGED << counter, lock, sig, completed, waitingFor, wake, 
                        wakeSem, stopped, destroyed, lost, target, wakeTarget, 
                        myv, reached >>

OAcq == /\ pc[Owner] = "OAcq"
        /\ ~lock
        /\ lock' = TRUE
        /\ want' = want - 1
        /\ pc' = [pc EXCEPT ![Owner] = "OStop"]
        /\ UNCHANGED << counter, sig, completed, waitingFor, wake, wakeSem, 
                        stopped, destroyed, lost, target, wakeTarget, myv, 
                        reached >>

OStop == /\ pc[Owner] = "OStop"
         /\ IF ~stopped
               THEN /\ stopped' = TRUE
                    /\ \/ /\ wakeSem' = wake + 1
                       \/ /\ TRUE
                          /\ UNCHANGED wakeSem
                    /\ wake' = wake + 1
               ELSE /\ TRUE
                    /\ UNCHANGED << wake, wakeSem, stopped >>
         /\ lock' = FALSE
         /\ pc' = [pc EXCEPT ![Owner] = "OJoin"]
         /\ UNCHANGED << counter, sig, completed, waitingFor, want, destroyed, 
                         lost, target, wakeTarget, myv, reached >>

OJoin == /\ pc[Owner] = "OJoin"
         /\ pc[Completer] = "Done"
         /\ pc' = [pc EXCEPT ![Owner] = "OWaiters"]
         /\ UNCHANGED << counter, lock, sig, completed, waitingFor, want, wake, 
                         wakeSem, stopped, destroyed, lost, target, wakeTarget, 
                         myv, reached >>

OWaiters == /\ pc[Owner] = "OWaiters"
            /\ \A w \in Waiters : pc[w] = "Done"
            /\ pc' = [pc EXCEPT ![Owner] = "ODestroy"]
            /\ UNCHANGED << counter, lock, sig, completed, waitingFor, want, 
                            wake, wakeSem, stopped, destroyed, lost, target, 
                            wakeTarget, myv, reached >>

ODestroy == /\ pc[Owner] = "ODestroy"
            /\ destroyed' = TRUE
            /\ pc' = [pc EXCEPT ![Owner] = "Done"]
            /\ UNCHANGED << counter, lock, sig, completed, waitingFor, want, 
                            wake, wakeSem, stopped, lost, target, wakeTarget, 
                            myv, reached >>

owner == OAnn \/ OAcq \/ OStop \/ OJoin \/ OWaiters \/ ODestroy

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == gpu \/ completer \/ owner
           \/ (\E self \in Waiters: waiter(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ WF_vars(gpu)
        /\ WF_vars(completer)
        /\ \A self \in Waiters : WF_vars(waiter(self))
        /\ WF_vars(owner)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION
===============================================================================
