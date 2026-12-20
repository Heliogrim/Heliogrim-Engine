------------------------- MODULE FiberJobSystemCap -------------------------
(* Model of the in-flight cap in src/Engine.Physics.Jolt/FiberJobSystem.cpp:
   QueueJob/tryAdmit (:152, :171), submit (:214), runJob (:187), the body
   wrapper set in CreateJob (:110) with bodyDone (:210), and the destructor
   checks (:78). All cap state is under _readyLock, so every labelled step
   that touches it is one critical section.
   Jobs 1 and 2 are queued by external threads; job j > 2 is queued from
   inside the body of job j - 2 (jobs that queue jobs). Each job is one
   process that is also the worker running it.
   Folded: AddRef/Release (no cap state, outside the lock), the body of a job
   that queues nothing (empty step), Jolt's OnJobFinished barrier count and
   the WaitForJobs side (BarrierDone only records that the barrier fired; the
   JoinCounter has its own model), resolveLane (fixed at Queue, no cap
   effect). The scheduler is a fair deliverer of submitted jobs: a push it
   drops (exec returns void) is NOT modelled.
   Assumptions: every job is queued exactly once and with zero open
   dependencies (Jolt's Execute returns early without the body otherwise,
   which would leave _unfinished raised; Jolt only queues a job at 0).
   QueueJobs is N independent QueueJob sections and is covered as such.
   Over-approximation: here the admitted job performs its own Submit; in
   the code the queuing context does (:156-157). Sound, it only adds
   interleavings.
   Checks: Cap, NoStrand, ReadyOnlyWhenFull, DestroySafe, DestroyAfterWait
   (destroy right after WaitForJobs: bodyDone precedes the barrier), every job reaches
   BarrierDone, and inFlight drains to 0 after the last job (destructor wait).
                                                                            *)
EXTENDS Naturals, Sequences, FiniteSets, TLC

CONSTANTS W, J
Jobs == 1..J
Children(j) == {c \in Jobs : c > 2 /\ c - 2 = j}

(* --algorithm FiberJobSystemCap
variables
    inFlight = 0,           \* _inFlight
    ready = << >>,          \* _ready (FIFO of jobs)
    unfinished = 0,         \* _unfinished
    submitted = {},         \* tasks pushed to the scheduler, not yet run
    queuedSet = {},         \* jobs whose QueueJob ran
    doneSet = {};           \* jobs whose barrier count fired

define
    Triggered(j) == IF j <= 2 THEN TRUE ELSE pc[j - 2] = "Body"
    Cap == inFlight <= W
    NoStrand == ready # << >> => inFlight > 0
    ReadyOnlyWhenFull == ready # << >> => inFlight = W
    DestroySafe == unfinished = 0 => ready = << >>
    DestroyAfterWait == doneSet = queuedSet => (unfinished = 0 /\ ready = << >>)
    AllDone == <>(queuedSet = doneSet /\ doneSet = Jobs)
    Drains == (doneSet = Jobs) ~> (inFlight = 0)
end define;

fair process job \in Jobs
variable nxt = 0;
begin
Queue:                                  \* tryAdmit: one critical section
    await Triggered(self);
    queuedSet := queuedSet \cup {self};
    unfinished := unfinished + 1;
    if inFlight < W then
        inFlight := inFlight + 1;
        goto Submit;
    else
        ready := Append(ready, self);
        goto Exec;
    end if;
Submit:                                 \* submit(), outside the lock
    submitted := submitted \cup {self};
Exec:                                   \* worker picks the task up (runJob)
    await self \in submitted;
Body:                                   \* job body; queues its children
    await Children(self) \subseteq queuedSet;
BodyDone:                               \* bodyDone(): own critical section
    unfinished := unfinished - 1;
BarrierDone:                            \* Jolt OnJobFinished, then Release
    doneSet := doneSet \cup {self};
Finish:                                 \* runJob critical section
    if ready = << >> then
        inFlight := inFlight - 1;
        goto Done;
    else
        nxt := Head(ready);
        ready := Tail(ready);
        goto HSubmit;
    end if;
HSubmit:                                \* submit(next), outside the lock
    submitted := submitted \cup {nxt};
    nxt := 0;
end process;
end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES inFlight, ready, unfinished, submitted, queuedSet, doneSet, pc

(* define statement *)
Triggered(j) == IF j <= 2 THEN TRUE ELSE pc[j - 2] = "Body"
Cap == inFlight <= W
NoStrand == ready # << >> => inFlight > 0
ReadyOnlyWhenFull == ready # << >> => inFlight = W
DestroySafe == unfinished = 0 => ready = << >>
DestroyAfterWait == doneSet = queuedSet => (unfinished = 0 /\ ready = << >>)
AllDone == <>(queuedSet = doneSet /\ doneSet = Jobs)
Drains == (doneSet = Jobs) ~> (inFlight = 0)

VARIABLE nxt

vars == << inFlight, ready, unfinished, submitted, queuedSet, doneSet, pc, 
           nxt >>

ProcSet == (Jobs)

Init == (* Global variables *)
        /\ inFlight = 0
        /\ ready = << >>
        /\ unfinished = 0
        /\ submitted = {}
        /\ queuedSet = {}
        /\ doneSet = {}
        (* Process job *)
        /\ nxt = [self \in Jobs |-> 0]
        /\ pc = [self \in ProcSet |-> "Queue"]

Queue(self) == /\ pc[self] = "Queue"
               /\ Triggered(self)
               /\ queuedSet' = (queuedSet \cup {self})
               /\ unfinished' = unfinished + 1
               /\ IF inFlight < W
                     THEN /\ inFlight' = inFlight + 1
                          /\ pc' = [pc EXCEPT ![self] = "Submit"]
                          /\ ready' = ready
                     ELSE /\ ready' = Append(ready, self)
                          /\ pc' = [pc EXCEPT ![self] = "Exec"]
                          /\ UNCHANGED inFlight
               /\ UNCHANGED << submitted, doneSet, nxt >>

Submit(self) == /\ pc[self] = "Submit"
                /\ submitted' = (submitted \cup {self})
                /\ pc' = [pc EXCEPT ![self] = "Exec"]
                /\ UNCHANGED << inFlight, ready, unfinished, queuedSet, 
                                doneSet, nxt >>

Exec(self) == /\ pc[self] = "Exec"
              /\ self \in submitted
              /\ pc' = [pc EXCEPT ![self] = "Body"]
              /\ UNCHANGED << inFlight, ready, unfinished, submitted, 
                              queuedSet, doneSet, nxt >>

Body(self) == /\ pc[self] = "Body"
              /\ Children(self) \subseteq queuedSet
              /\ pc' = [pc EXCEPT ![self] = "BodyDone"]
              /\ UNCHANGED << inFlight, ready, unfinished, submitted, 
                              queuedSet, doneSet, nxt >>

BodyDone(self) == /\ pc[self] = "BodyDone"
                  /\ unfinished' = unfinished - 1
                  /\ pc' = [pc EXCEPT ![self] = "BarrierDone"]
                  /\ UNCHANGED << inFlight, ready, submitted, queuedSet, 
                                  doneSet, nxt >>

BarrierDone(self) == /\ pc[self] = "BarrierDone"
                     /\ doneSet' = (doneSet \cup {self})
                     /\ pc' = [pc EXCEPT ![self] = "Finish"]
                     /\ UNCHANGED << inFlight, ready, unfinished, submitted, 
                                     queuedSet, nxt >>

Finish(self) == /\ pc[self] = "Finish"
                /\ IF ready = << >>
                      THEN /\ inFlight' = inFlight - 1
                           /\ pc' = [pc EXCEPT ![self] = "Done"]
                           /\ UNCHANGED << ready, nxt >>
                      ELSE /\ nxt' = [nxt EXCEPT ![self] = Head(ready)]
                           /\ ready' = Tail(ready)
                           /\ pc' = [pc EXCEPT ![self] = "HSubmit"]
                           /\ UNCHANGED inFlight
                /\ UNCHANGED << unfinished, submitted, queuedSet, doneSet >>

HSubmit(self) == /\ pc[self] = "HSubmit"
                 /\ submitted' = (submitted \cup {nxt[self]})
                 /\ nxt' = [nxt EXCEPT ![self] = 0]
                 /\ pc' = [pc EXCEPT ![self] = "Done"]
                 /\ UNCHANGED << inFlight, ready, unfinished, queuedSet, 
                                 doneSet >>

job(self) == Queue(self) \/ Submit(self) \/ Exec(self) \/ Body(self)
                \/ BodyDone(self) \/ BarrierDone(self) \/ Finish(self)
                \/ HSubmit(self)

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == (\E self \in Jobs: job(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ \A self \in Jobs : WF_vars(job(self))

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION
=============================================================================
