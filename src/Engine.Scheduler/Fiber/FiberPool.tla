------------------------------- MODULE FiberPool -------------------------------
(***************************************************************************)
(* Model of FiberPool.cpp: per-worker local free lists (FiberPool::Local)  *)
(* over one global overflow pool behind a SpinLock, with batch spill and   *)
(* refill, the drain of every Local when its worker loop ends, and tidy()  *)
(* of the global pool after CompScheduler::destroy joined all workers.     *)
(*                                                                         *)
(* Steps: a local list is touched only by its owner, so a local pop/push   *)
(* is one step. The global pool is read and written only under `_mtx`, so  *)
(* each locked section (refill, spill) is one step. Destroying fibers a    *)
(* spill could not keep runs after the lock drops: its own step, the       *)
(* fibers sit in the owner's `doomed` set until then.                      *)
(*                                                                         *)
(* Lists are sets: which fibers a spill keeps or a refill takes is chosen  *)
(* nondeterministically, which covers every order the code may pick.       *)
(*                                                                         *)
(* `held` is the finished fiber between leaving `inUse` and the push into *)
(* the local list (private to its worker, like the local list).           *)
(*                                                                         *)
(* A fiber in use runs a task. Any worker may finish it (a parked task     *)
(* resumes on whichever worker pops it), so the release runs on any        *)
(* worker: cross-worker release. A worker may leave its loop at any time  *)
(* (`_interrupt`), also while tasks are parked: their fibers stay in use   *)
(* and nothing destroys them at shutdown (as before this pool). Only the   *)
(* idle fibers must all be destroyed.                                      *)
(*                                                                         *)
(* An idle worker (no task popped) trims its local list to Reserve.      *)
(*                                                                         *)
(* Mutations checked (scratch copies): Drain removed (Local destructor     *)
(* does not spill) fails AllDestroyed; spill keeping every fiber fails     *)
(* GlobalBounded; refill copying instead of moving fails Partition; Tidy   *)
(* not awaiting the workers fails AllDestroyed; an idle trim that keeps  *)
(* the spilled fibers local fails Partition.                             *)
(***************************************************************************)
EXTENDS Naturals, FiniteSets

CONSTANTS Workers, Rounds, LocalCap, Batch, GlobalCap, Reserve

(* --algorithm FiberPool

variables
  local = [w \in Workers |-> {}],
  doomed = [w \in Workers |-> {}],
  held = [w \in Workers |-> {}],
  global = {},
  inUse = {},
  destroyed = {},
  created = 0;

define
  Created == 1..created
  Private(w) == local[w] \cup doomed[w] \cup held[w]
  \* Every created fiber is in exactly one place: none lost, none handed out twice.
  Partition ==
    /\ global \cup inUse \cup destroyed \cup UNION {Private(w) : w \in Workers} = Created
    /\ global \cap inUse = {} /\ global \cap destroyed = {} /\ inUse \cap destroyed = {}
    /\ \A w \in Workers :
         /\ Private(w) \cap (global \cup inUse \cup destroyed) = {}
         /\ local[w] \cap doomed[w] = {} /\ local[w] \cap held[w] = {} /\ doomed[w] \cap held[w] = {}
         /\ \A v \in Workers \ {w} : Private(w) \cap Private(v) = {}
  LocalBounded == \A w \in Workers : Cardinality(local[w]) <= LocalCap
  GlobalBounded == Cardinality(global) <= GlobalCap
  \* After tidy() every fiber not bound to a parked task is destroyed: no idle fiber leaks.
  AllDestroyed == pc[0] = "Done" => destroyed \cup inUse = Created
  Subsets(s, k) == {t \in SUBSET s : Cardinality(t) = k}
  Min(a, b) == IF a < b THEN a ELSE b
  Terminates == <>(\A p \in {0} \cup Workers : pc[p] = "Done")
end define;

\* Locked section of FiberPool::spill: keep what fits under GlobalCap, the rest is destroyed after unlock.
macro spill(s) begin
  with keep \in Subsets(s, Min(Cardinality(s), GlobalCap - Cardinality(global))) do
    global := global \cup keep;
    doomed[self] := s \ keep;
  end with;
end macro;

fair process Worker \in Workers
variables r = 0;
begin
  Loop:
    while r < Rounds \/ inUse # {} do
      either
        \* Local::acquire on a task launch (Worker.cpp acquire site).
        await r < Rounds;
        r := r + 1;
        if local[self] = {} then
  Refill:
          \* Locked section of FiberPool::refill: move up to Batch fibers into the local list.
          with take \in Subsets(global, Min(Batch, Cardinality(global))) do
            global := global \ take;
            local[self] := take;
          end with;
        end if;
  Pop:
        if local[self] # {} then
          with f \in local[self] do
            local[self] := local[self] \ {f};
            inUse := inUse \cup {f};
          end with;
        else
          \* Both lists empty: acquireNew.
          created := created + 1;
          inUse := inUse \cup {created};
        end if;
      or
        \* Local::release after the task body returned, on whichever worker finished it.
        await inUse # {};
        with f \in inUse do
          inUse := inUse \ {f};
          held[self] := {f};
        end with;
        if Cardinality(local[self]) = LocalCap then
  Spill:
          \* Full: spill half first; the finished fiber stays held privately until the push.
          with half \in Subsets(local[self], LocalCap \div 2) do
            local[self] := local[self] \ half;
            spill(half);
          end with;
  DestroySpilled:
          destroyed := destroyed \cup doomed[self];
          doomed[self] := {};
        end if;
  Push:
        local[self] := local[self] \cup held[self];
        held[self] := {};
      or
        \* Local::idle before waitForWork: spill all but Reserve fibers (which ones is free here).
        await Cardinality(local[self]) > Reserve;
        with hot \in Subsets(local[self], Reserve) do
          spill(local[self] \ hot);
          local[self] := hot;
        end with;
  DestroyIdle:
        destroyed := destroyed \cup doomed[self];
        doomed[self] := {};
      or
        \* `_interrupt` set: Worker::handle leaves its loop, parked tasks or not.
        goto Drain;
      end either;
    end while;
  Drain:
    \* ~Local at the end of Worker::handle: spill every fiber to the pool.
    spill(local[self]);
    local[self] := {};
  DestroyDrained:
    destroyed := destroyed \cup doomed[self];
    doomed[self] := {};
end process;

fair process Pool = 0
begin
  Tidy:
    \* CompScheduler::destroy joins every worker before the pool member is destroyed.
    await \A w \in Workers : pc[w] = "Done";
    destroyed := destroyed \cup global;
    global := {};
end process;

end algorithm; *)
\* BEGIN TRANSLATION (chksum(pcal) = "a866c4dc" /\ chksum(tla) = "f84d109a")
VARIABLES local, doomed, held, global, inUse, destroyed, created, pc

(* define statement *)
Created == 1..created
Private(w) == local[w] \cup doomed[w] \cup held[w]

Partition ==
  /\ global \cup inUse \cup destroyed \cup UNION {Private(w) : w \in Workers} = Created
  /\ global \cap inUse = {} /\ global \cap destroyed = {} /\ inUse \cap destroyed = {}
  /\ \A w \in Workers :
       /\ Private(w) \cap (global \cup inUse \cup destroyed) = {}
       /\ local[w] \cap doomed[w] = {} /\ local[w] \cap held[w] = {} /\ doomed[w] \cap held[w] = {}
       /\ \A v \in Workers \ {w} : Private(w) \cap Private(v) = {}
LocalBounded == \A w \in Workers : Cardinality(local[w]) <= LocalCap
GlobalBounded == Cardinality(global) <= GlobalCap

AllDestroyed == pc[0] = "Done" => destroyed \cup inUse = Created
Subsets(s, k) == {t \in SUBSET s : Cardinality(t) = k}
Min(a, b) == IF a < b THEN a ELSE b
Terminates == <>(\A p \in {0} \cup Workers : pc[p] = "Done")

VARIABLE r

vars == << local, doomed, held, global, inUse, destroyed, created, pc, r >>

ProcSet == (Workers) \cup {0}

Init == (* Global variables *)
        /\ local = [w \in Workers |-> {}]
        /\ doomed = [w \in Workers |-> {}]
        /\ held = [w \in Workers |-> {}]
        /\ global = {}
        /\ inUse = {}
        /\ destroyed = {}
        /\ created = 0
        (* Process Worker *)
        /\ r = [self \in Workers |-> 0]
        /\ pc = [self \in ProcSet |-> CASE self \in Workers -> "Loop"
                                        [] self = 0 -> "Tidy"]

Loop(self) == /\ pc[self] = "Loop"
              /\ IF r[self] < Rounds \/ inUse # {}
                    THEN /\ \/ /\ r[self] < Rounds
                               /\ r' = [r EXCEPT ![self] = r[self] + 1]
                               /\ IF local[self] = {}
                                     THEN /\ pc' = [pc EXCEPT ![self] = "Refill"]
                                     ELSE /\ pc' = [pc EXCEPT ![self] = "Pop"]
                               /\ UNCHANGED <<local, doomed, held, global, inUse>>
                            \/ /\ inUse # {}
                               /\ \E f \in inUse:
                                    /\ inUse' = inUse \ {f}
                                    /\ held' = [held EXCEPT ![self] = {f}]
                               /\ IF Cardinality(local[self]) = LocalCap
                                     THEN /\ pc' = [pc EXCEPT ![self] = "Spill"]
                                     ELSE /\ pc' = [pc EXCEPT ![self] = "Push"]
                               /\ UNCHANGED <<local, doomed, global, r>>
                            \/ /\ Cardinality(local[self]) > Reserve
                               /\ \E hot \in Subsets(local[self], Reserve):
                                    /\ \E keep \in Subsets((local[self] \ hot), Min(Cardinality((local[self] \ hot)), GlobalCap - Cardinality(global))):
                                         /\ global' = (global \cup keep)
                                         /\ doomed' = [doomed EXCEPT ![self] = (local[self] \ hot) \ keep]
                                    /\ local' = [local EXCEPT ![self] = hot]
                               /\ pc' = [pc EXCEPT ![self] = "DestroyIdle"]
                               /\ UNCHANGED <<held, inUse, r>>
                            \/ /\ pc' = [pc EXCEPT ![self] = "Drain"]
                               /\ UNCHANGED <<local, doomed, held, global, inUse, r>>
                    ELSE /\ pc' = [pc EXCEPT ![self] = "Drain"]
                         /\ UNCHANGED << local, doomed, held, global, inUse, r >>
              /\ UNCHANGED << destroyed, created >>

Refill(self) == /\ pc[self] = "Refill"
                /\ \E take \in Subsets(global, Min(Batch, Cardinality(global))):
                     /\ global' = global \ take
                     /\ local' = [local EXCEPT ![self] = take]
                /\ pc' = [pc EXCEPT ![self] = "Pop"]
                /\ UNCHANGED << doomed, held, inUse, destroyed, created, r >>

Pop(self) == /\ pc[self] = "Pop"
             /\ IF local[self] # {}
                   THEN /\ \E f \in local[self]:
                             /\ local' = [local EXCEPT ![self] = local[self] \ {f}]
                             /\ inUse' = (inUse \cup {f})
                        /\ UNCHANGED created
                   ELSE /\ created' = created + 1
                        /\ inUse' = (inUse \cup {created'})
                        /\ local' = local
             /\ pc' = [pc EXCEPT ![self] = "Loop"]
             /\ UNCHANGED << doomed, held, global, destroyed, r >>

Spill(self) == /\ pc[self] = "Spill"
               /\ \E half \in Subsets(local[self], LocalCap \div 2):
                    /\ local' = [local EXCEPT ![self] = local[self] \ half]
                    /\ \E keep \in Subsets(half, Min(Cardinality(half), GlobalCap - Cardinality(global))):
                         /\ global' = (global \cup keep)
                         /\ doomed' = [doomed EXCEPT ![self] = half \ keep]
               /\ pc' = [pc EXCEPT ![self] = "DestroySpilled"]
               /\ UNCHANGED << held, inUse, destroyed, created, r >>

DestroySpilled(self) == /\ pc[self] = "DestroySpilled"
                        /\ destroyed' = (destroyed \cup doomed[self])
                        /\ doomed' = [doomed EXCEPT ![self] = {}]
                        /\ pc' = [pc EXCEPT ![self] = "Push"]
                        /\ UNCHANGED << local, held, global, inUse, created, r >>

Push(self) == /\ pc[self] = "Push"
              /\ local' = [local EXCEPT ![self] = local[self] \cup held[self]]
              /\ held' = [held EXCEPT ![self] = {}]
              /\ pc' = [pc EXCEPT ![self] = "Loop"]
              /\ UNCHANGED << doomed, global, inUse, destroyed, created, r >>

DestroyIdle(self) == /\ pc[self] = "DestroyIdle"
                     /\ destroyed' = (destroyed \cup doomed[self])
                     /\ doomed' = [doomed EXCEPT ![self] = {}]
                     /\ pc' = [pc EXCEPT ![self] = "Loop"]
                     /\ UNCHANGED << local, held, global, inUse, created, r >>

Drain(self) == /\ pc[self] = "Drain"
               /\ \E keep \in Subsets((local[self]), Min(Cardinality((local[self])), GlobalCap - Cardinality(global))):
                    /\ global' = (global \cup keep)
                    /\ doomed' = [doomed EXCEPT ![self] = (local[self]) \ keep]
               /\ local' = [local EXCEPT ![self] = {}]
               /\ pc' = [pc EXCEPT ![self] = "DestroyDrained"]
               /\ UNCHANGED << held, inUse, destroyed, created, r >>

DestroyDrained(self) == /\ pc[self] = "DestroyDrained"
                        /\ destroyed' = (destroyed \cup doomed[self])
                        /\ doomed' = [doomed EXCEPT ![self] = {}]
                        /\ pc' = [pc EXCEPT ![self] = "Done"]
                        /\ UNCHANGED << local, held, global, inUse, created, r >>

Worker(self) == Loop(self) \/ Refill(self) \/ Pop(self) \/ Spill(self)
                   \/ DestroySpilled(self) \/ Push(self)
                   \/ DestroyIdle(self) \/ Drain(self)
                   \/ DestroyDrained(self)

Tidy == /\ pc[0] = "Tidy"
        /\ \A w \in Workers : pc[w] = "Done"
        /\ destroyed' = (destroyed \cup global)
        /\ global' = {}
        /\ pc' = [pc EXCEPT ![0] = "Done"]
        /\ UNCHANGED << local, doomed, held, inUse, created, r >>

Pool == Tidy

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == Pool
           \/ (\E self \in Workers: Worker(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ \A self \in Workers : WF_vars(Worker(self))
        /\ WF_vars(Pool)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION 
=============================================================================
