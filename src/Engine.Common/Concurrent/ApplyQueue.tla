----------------------------- MODULE ApplyQueue -----------------------------
(* Protocol model of ApplyQueue.hpp (changes submitted by any thread, applied by
   one consumer). Sequential consistency only, as the code uses nothing weaker.

   One label per access to shared state. Lock-held steps stay separate, because
   _count is read without the lock. The swap of _queued and _batch is one step
   (both are only touched under the lock or by the consumer). The spin on the
   flag is folded into one await.

   The consumer applies up to Applies times and then closes. The discarder calls
   discard() once, at any point. A throwing callback is not modelled; the unit
   tests cover it.

   TLC (-workers 4, Changes = 2, Applies = 1): no error, 86,944 distinct states, 25 s.
   Rejected mutations: lower _count before the batch or the dropped changes are
   destroyed breaks PendingCoversBatch; check _closed outside the lock breaks
   RefusedAfterClose; a close which does not apply breaks CloseLeavesNothing;
   a batch which is never cleared breaks BatchIsFree. *)
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS Changes, Applies

Submitters == {1, 2}
Consumer == 3
Discarder == 4
Free == 0

(* --algorithm ApplyQueue
variables
    lock = Free,
    queued = {},        \* _queued
    batch = {},         \* _batch: changes still alive in the running batch
    count = 0,          \* _count
    closed = FALSE,     \* _closed
    dying = {},         \* discard()'s local vector: changes still alive in it
    accepted = {},      \* ghost: submit returned true
    dropped = {},       \* ghost: discard() destroyed the change
    applied = {},       \* ghost: each_ ran for the change
    twice = FALSE,      \* ghost: each_ ran a second time
    late = FALSE;       \* ghost: a change was queued after close

fair process submitter \in Submitters
variables n = 0, refused = FALSE, change = << 0, 0 >>;
begin
SubmitNext:
    while n < Changes do
        change := << self, n >>;
Lock:
        await lock = Free;
        lock := self;
CheckClosed:
        refused := closed;
Push:
        if ~refused then
            late := late \/ closed;
            queued := queued \cup {change};
Raise:
            count := count + 1;
        end if;
Unlock:
        lock := Free;
        if ~refused then
            accepted := accepted \cup {change};
        end if;
        n := n + 1;
    end while;
end process;

fair process consumer = Consumer
variables rounds = 0, closing = FALSE, taken = 0, todo = {};
begin
Choose:
    either
        await rounds < Applies;
        rounds := rounds + 1;
    or
        closing := TRUE;
    end either;
CloseLock:
    if closing then
        await lock = Free;
        lock := Consumer;
SetClosed:
        closed := TRUE;
CloseUnlock:
        lock := Free;
    end if;
Load:
    if count # 0 then
SwapLock:
        await lock = Free;
        lock := Consumer;
Swap:
        batch := queued;
        queued := {};
SwapUnlock:
        lock := Free;
        taken := Cardinality(batch);
        todo := batch;
Each:
        while todo # {} do
            with c \in todo do
                twice := twice \/ c \in applied;
                applied := applied \cup {c};
                todo := todo \ {c};
            end with;
        end while;
Clear:
        batch := {};
Lower:
        count := count - taken;
    end if;
Again:
    if ~closing then
        goto Choose;
    end if;
end process;

fair process discarder = Discarder
variables dropCount = 0;
begin
DiscardLock:
    await lock = Free;
    lock := Discarder;
DiscardSwap:
    closed := TRUE;
    dying := queued;
    queued := {};
DiscardUnlock:
    lock := Free;
    dropCount := Cardinality(dying);
Destroy:
    dropped := dropped \cup dying;
    dying := {};
DiscardLower:
    count := count - dropCount;
end process;

end algorithm; *)
\* BEGIN TRANSLATION (chksum(pcal) = "2092bd23" /\ chksum(tla) = "7a537f35")
VARIABLES lock, queued, batch, count, closed, dying, accepted, dropped, 
          applied, twice, late, pc, n, refused, change, rounds, closing, 
          taken, todo, dropCount

vars == << lock, queued, batch, count, closed, dying, accepted, dropped, 
           applied, twice, late, pc, n, refused, change, rounds, closing, 
           taken, todo, dropCount >>

ProcSet == (Submitters) \cup {Consumer} \cup {Discarder}

Init == (* Global variables *)
        /\ lock = Free
        /\ queued = {}
        /\ batch = {}
        /\ count = 0
        /\ closed = FALSE
        /\ dying = {}
        /\ accepted = {}
        /\ dropped = {}
        /\ applied = {}
        /\ twice = FALSE
        /\ late = FALSE
        (* Process submitter *)
        /\ n = [self \in Submitters |-> 0]
        /\ refused = [self \in Submitters |-> FALSE]
        /\ change = [self \in Submitters |-> << 0, 0 >>]
        (* Process consumer *)
        /\ rounds = 0
        /\ closing = FALSE
        /\ taken = 0
        /\ todo = {}
        (* Process discarder *)
        /\ dropCount = 0
        /\ pc = [self \in ProcSet |-> CASE self \in Submitters -> "SubmitNext"
                                        [] self = Consumer -> "Choose"
                                        [] self = Discarder -> "DiscardLock"]

SubmitNext(self) == /\ pc[self] = "SubmitNext"
                    /\ IF n[self] < Changes
                          THEN /\ change' = [change EXCEPT ![self] = << self, n[self] >>]
                               /\ pc' = [pc EXCEPT ![self] = "Lock"]
                          ELSE /\ pc' = [pc EXCEPT ![self] = "Done"]
                               /\ UNCHANGED change
                    /\ UNCHANGED << lock, queued, batch, count, closed, dying, 
                                    accepted, dropped, applied, twice, late, n, 
                                    refused, rounds, closing, taken, todo, 
                                    dropCount >>

Lock(self) == /\ pc[self] = "Lock"
              /\ lock = Free
              /\ lock' = self
              /\ pc' = [pc EXCEPT ![self] = "CheckClosed"]
              /\ UNCHANGED << queued, batch, count, closed, dying, accepted, 
                              dropped, applied, twice, late, n, refused, 
                              change, rounds, closing, taken, todo, dropCount >>

CheckClosed(self) == /\ pc[self] = "CheckClosed"
                     /\ refused' = [refused EXCEPT ![self] = closed]
                     /\ pc' = [pc EXCEPT ![self] = "Push"]
                     /\ UNCHANGED << lock, queued, batch, count, closed, dying, 
                                     accepted, dropped, applied, twice, late, 
                                     n, change, rounds, closing, taken, todo, 
                                     dropCount >>

Push(self) == /\ pc[self] = "Push"
              /\ IF ~refused[self]
                    THEN /\ late' = (late \/ closed)
                         /\ queued' = (queued \cup {change[self]})
                         /\ pc' = [pc EXCEPT ![self] = "Raise"]
                    ELSE /\ pc' = [pc EXCEPT ![self] = "Unlock"]
                         /\ UNCHANGED << queued, late >>
              /\ UNCHANGED << lock, batch, count, closed, dying, accepted, 
                              dropped, applied, twice, n, refused, change, 
                              rounds, closing, taken, todo, dropCount >>

Raise(self) == /\ pc[self] = "Raise"
               /\ count' = count + 1
               /\ pc' = [pc EXCEPT ![self] = "Unlock"]
               /\ UNCHANGED << lock, queued, batch, closed, dying, accepted, 
                               dropped, applied, twice, late, n, refused, 
                               change, rounds, closing, taken, todo, dropCount >>

Unlock(self) == /\ pc[self] = "Unlock"
                /\ lock' = Free
                /\ IF ~refused[self]
                      THEN /\ accepted' = (accepted \cup {change[self]})
                      ELSE /\ TRUE
                           /\ UNCHANGED accepted
                /\ n' = [n EXCEPT ![self] = n[self] + 1]
                /\ pc' = [pc EXCEPT ![self] = "SubmitNext"]
                /\ UNCHANGED << queued, batch, count, closed, dying, dropped, 
                                applied, twice, late, refused, change, rounds, 
                                closing, taken, todo, dropCount >>

submitter(self) == SubmitNext(self) \/ Lock(self) \/ CheckClosed(self)
                      \/ Push(self) \/ Raise(self) \/ Unlock(self)

Choose == /\ pc[Consumer] = "Choose"
          /\ \/ /\ rounds < Applies
                /\ rounds' = rounds + 1
                /\ UNCHANGED closing
             \/ /\ closing' = TRUE
                /\ UNCHANGED rounds
          /\ pc' = [pc EXCEPT ![Consumer] = "CloseLock"]
          /\ UNCHANGED << lock, queued, batch, count, closed, dying, accepted, 
                          dropped, applied, twice, late, n, refused, change, 
                          taken, todo, dropCount >>

CloseLock == /\ pc[Consumer] = "CloseLock"
             /\ IF closing
                   THEN /\ lock = Free
                        /\ lock' = Consumer
                        /\ pc' = [pc EXCEPT ![Consumer] = "SetClosed"]
                   ELSE /\ pc' = [pc EXCEPT ![Consumer] = "Load"]
                        /\ lock' = lock
             /\ UNCHANGED << queued, batch, count, closed, dying, accepted, 
                             dropped, applied, twice, late, n, refused, change, 
                             rounds, closing, taken, todo, dropCount >>

SetClosed == /\ pc[Consumer] = "SetClosed"
             /\ closed' = TRUE
             /\ pc' = [pc EXCEPT ![Consumer] = "CloseUnlock"]
             /\ UNCHANGED << lock, queued, batch, count, dying, accepted, 
                             dropped, applied, twice, late, n, refused, change, 
                             rounds, closing, taken, todo, dropCount >>

CloseUnlock == /\ pc[Consumer] = "CloseUnlock"
               /\ lock' = Free
               /\ pc' = [pc EXCEPT ![Consumer] = "Load"]
               /\ UNCHANGED << queued, batch, count, closed, dying, accepted, 
                               dropped, applied, twice, late, n, refused, 
                               change, rounds, closing, taken, todo, dropCount >>

Load == /\ pc[Consumer] = "Load"
        /\ IF count # 0
              THEN /\ pc' = [pc EXCEPT ![Consumer] = "SwapLock"]
              ELSE /\ pc' = [pc EXCEPT ![Consumer] = "Again"]
        /\ UNCHANGED << lock, queued, batch, count, closed, dying, accepted, 
                        dropped, applied, twice, late, n, refused, change, 
                        rounds, closing, taken, todo, dropCount >>

SwapLock == /\ pc[Consumer] = "SwapLock"
            /\ lock = Free
            /\ lock' = Consumer
            /\ pc' = [pc EXCEPT ![Consumer] = "Swap"]
            /\ UNCHANGED << queued, batch, count, closed, dying, accepted, 
                            dropped, applied, twice, late, n, refused, change, 
                            rounds, closing, taken, todo, dropCount >>

Swap == /\ pc[Consumer] = "Swap"
        /\ batch' = queued
        /\ queued' = {}
        /\ pc' = [pc EXCEPT ![Consumer] = "SwapUnlock"]
        /\ UNCHANGED << lock, count, closed, dying, accepted, dropped, applied, 
                        twice, late, n, refused, change, rounds, closing, 
                        taken, todo, dropCount >>

SwapUnlock == /\ pc[Consumer] = "SwapUnlock"
              /\ lock' = Free
              /\ taken' = Cardinality(batch)
              /\ todo' = batch
              /\ pc' = [pc EXCEPT ![Consumer] = "Each"]
              /\ UNCHANGED << queued, batch, count, closed, dying, accepted, 
                              dropped, applied, twice, late, n, refused, 
                              change, rounds, closing, dropCount >>

Each == /\ pc[Consumer] = "Each"
        /\ IF todo # {}
              THEN /\ \E c \in todo:
                        /\ twice' = (twice \/ c \in applied)
                        /\ applied' = (applied \cup {c})
                        /\ todo' = todo \ {c}
                   /\ pc' = [pc EXCEPT ![Consumer] = "Each"]
              ELSE /\ pc' = [pc EXCEPT ![Consumer] = "Clear"]
                   /\ UNCHANGED << applied, twice, todo >>
        /\ UNCHANGED << lock, queued, batch, count, closed, dying, accepted, 
                        dropped, late, n, refused, change, rounds, closing, 
                        taken, dropCount >>

Clear == /\ pc[Consumer] = "Clear"
         /\ batch' = {}
         /\ pc' = [pc EXCEPT ![Consumer] = "Lower"]
         /\ UNCHANGED << lock, queued, count, closed, dying, accepted, dropped, 
                         applied, twice, late, n, refused, change, rounds, 
                         closing, taken, todo, dropCount >>

Lower == /\ pc[Consumer] = "Lower"
         /\ count' = count - taken
         /\ pc' = [pc EXCEPT ![Consumer] = "Again"]
         /\ UNCHANGED << lock, queued, batch, closed, dying, accepted, dropped, 
                         applied, twice, late, n, refused, change, rounds, 
                         closing, taken, todo, dropCount >>

Again == /\ pc[Consumer] = "Again"
         /\ IF ~closing
               THEN /\ pc' = [pc EXCEPT ![Consumer] = "Choose"]
               ELSE /\ pc' = [pc EXCEPT ![Consumer] = "Done"]
         /\ UNCHANGED << lock, queued, batch, count, closed, dying, accepted, 
                         dropped, applied, twice, late, n, refused, change, 
                         rounds, closing, taken, todo, dropCount >>

consumer == Choose \/ CloseLock \/ SetClosed \/ CloseUnlock \/ Load
               \/ SwapLock \/ Swap \/ SwapUnlock \/ Each \/ Clear \/ Lower
               \/ Again

DiscardLock == /\ pc[Discarder] = "DiscardLock"
               /\ lock = Free
               /\ lock' = Discarder
               /\ pc' = [pc EXCEPT ![Discarder] = "DiscardSwap"]
               /\ UNCHANGED << queued, batch, count, closed, dying, accepted, 
                               dropped, applied, twice, late, n, refused, 
                               change, rounds, closing, taken, todo, dropCount >>

DiscardSwap == /\ pc[Discarder] = "DiscardSwap"
               /\ closed' = TRUE
               /\ dying' = queued
               /\ queued' = {}
               /\ pc' = [pc EXCEPT ![Discarder] = "DiscardUnlock"]
               /\ UNCHANGED << lock, batch, count, accepted, dropped, applied, 
                               twice, late, n, refused, change, rounds, 
                               closing, taken, todo, dropCount >>

DiscardUnlock == /\ pc[Discarder] = "DiscardUnlock"
                 /\ lock' = Free
                 /\ dropCount' = Cardinality(dying)
                 /\ pc' = [pc EXCEPT ![Discarder] = "Destroy"]
                 /\ UNCHANGED << queued, batch, count, closed, dying, accepted, 
                                 dropped, applied, twice, late, n, refused, 
                                 change, rounds, closing, taken, todo >>

Destroy == /\ pc[Discarder] = "Destroy"
           /\ dropped' = (dropped \cup dying)
           /\ dying' = {}
           /\ pc' = [pc EXCEPT ![Discarder] = "DiscardLower"]
           /\ UNCHANGED << lock, queued, batch, count, closed, accepted, 
                           applied, twice, late, n, refused, change, rounds, 
                           closing, taken, todo, dropCount >>

DiscardLower == /\ pc[Discarder] = "DiscardLower"
                /\ count' = count - dropCount
                /\ pc' = [pc EXCEPT ![Discarder] = "Done"]
                /\ UNCHANGED << lock, queued, batch, closed, dying, accepted, 
                                dropped, applied, twice, late, n, refused, 
                                change, rounds, closing, taken, todo, 
                                dropCount >>

discarder == DiscardLock \/ DiscardSwap \/ DiscardUnlock \/ Destroy
                \/ DiscardLower

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == consumer \/ discarder
           \/ (\E self \in Submitters: submitter(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ \A self \in Submitters : WF_vars(submitter(self))
        /\ WF_vars(consumer)
        /\ WF_vars(discarder)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION 

Finished == \A p \in Submitters \cup {Consumer, Discarder} : pc[p] = "Done"

\* each accepted change is applied once or dropped, never both
NothingLostOrTwice ==
    /\ ~twice
    /\ applied \cap dropped = {}
    /\ Finished => applied \cup dropped = accepted

\* _count = 0: no change alive in a batch or being dropped, none queued by a submit that left the lock
PendingCoversBatch ==
    count = 0 => /\ batch = {}
                 /\ dying = {}
                 /\ (lock = Free => queued = {})

\* assertd in apply(): never fires for the one consumer
BatchIsFree == pc[Consumer] = "Swap" => batch = {}

\* the discarder may run later, so without this a close that applies nothing passes
CloseLeavesNothing == pc[Consumer] = "Done" => queued = {}

RefusedAfterClose == ~late

AcceptedIsSettled ==
    \A c \in Submitters \X (0..Changes - 1) : (c \in accepted) ~> (c \in applied \cup dropped)

=============================================================================
