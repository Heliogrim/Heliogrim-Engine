------------------------------ MODULE ShardBuffers ------------------------------
(***************************************************************************)
(* Model of ShardBuffers.hpp: the `_live` counter guard with its draining  *)
(* bit, the per-shard `claimed` flag, claim/push/release of one writer,    *)
(* and drain at the barrier.                                               *)
(*                                                                         *)
(* One label per atomic operation: claim (`_live.fetch_add` and the        *)
(* `claimed` exchange folded; the code asserts on either failure, the      *)
(* model aborts the writer, which is the same: it stops before touching    *)
(* the buffer), push, release, drain CAS (`_live` 0 -> Bit), read of every *)
(* buffer, the consumer callback fn_ (one step in which writers may        *)
(* interleave), clear of every buffer, and the store `_live := 0`.         *)
(*                                                                         *)
(* Release is two steps in the code's order: ReleaseClaim (`claimed :=     *)
(* FALSE`), then ReleaseLive (`_live` decrement). Both `either` branches   *)
(* reach DrainClear: the RAII Tail guard runs on every exit, incl. throws  *)
(* from spans.reserve/push_back before fn_. Mutation: throw branch `goto   *)
(* Done` (no guard) fails UnlockedWhenDone.                                *)
(*                                                                         *)
(* Difference to the code: the model barrier WAITS for `live = 0`; the     *)
(* code ASSERTS it, because the stage runner joins its shards before the   *)
(* barrier. The model has no join at all (writers run two rounds and may   *)
(* start a claim at any point), which is the harsher environment: the      *)
(* guard alone must keep claims out of the drain.                          *)
(***************************************************************************)
EXTENDS Naturals, Sequences, FiniteSets

CONSTANTS Writers, Shards, MaxItems, Rounds, Bit

(* --algorithm ShardBuffers

variables
  live = 0,
  claimed = [s \in Shards |-> FALSE],
  buf = [s \in Shards |-> <<>>],
  pushed = {},
  drained = {},
  aborted = {},
  thrown = FALSE;

define
  Range(q) == {q[i] : i \in 1..Len(q)}
  BufItems == UNION {Range(buf[s]) : s \in Shards}
  Draining == live >= Bit
end define;

fair process Writer \in Writers
variables r = 0, target = 0, n = 0, sh = 1;
begin
  Loop:
    while r < Rounds do
      r := r + 1;
  Claim:
      with c \in 0..MaxItems, t \in Shards do
        target := c;
        sh := t;
        n := 0;
        if live >= Bit \/ claimed[t] then
          aborted := aborted \union {self};
          goto Finish;
        else
          live := live + 1;
          claimed[t] := TRUE;
        end if;
      end with;
  Push:
      while n < target do
        n := n + 1;
        buf[sh] := Append(buf[sh], <<self, r, n>>);
        pushed := pushed \union {<<self, r, n>>};
      end while;
  ReleaseClaim:
      claimed[sh] := FALSE;
  ReleaseLive:
      live := live - 1;
    end while;
  Finish:
    skip;
end process;

fair process Barrier = 0
begin
  Cas:
    await live = 0;
    live := Bit;
  DrainRead:
    drained := drained \union BufItems;
  Fn:
    \* fn_ may throw; drain's scope guard runs DrainClear and Unlock on both paths.
    either skip; or thrown := TRUE; end either;
  DrainClear:
    buf := [x \in Shards |-> <<>>];
  Unlock:
    live := 0;
end process;

end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES live, claimed, buf, pushed, drained, aborted, thrown, pc

(* define statement *)
Range(q) == {q[i] : i \in 1..Len(q)}
BufItems == UNION {Range(buf[s]) : s \in Shards}
Draining == live >= Bit

VARIABLES r, target, n, sh

vars == << live, claimed, buf, pushed, drained, aborted, thrown, pc, r, 
           target, n, sh >>

ProcSet == (Writers) \cup {0}

Init == (* Global variables *)
        /\ live = 0
        /\ claimed = [s \in Shards |-> FALSE]
        /\ buf = [s \in Shards |-> <<>>]
        /\ pushed = {}
        /\ drained = {}
        /\ aborted = {}
        /\ thrown = FALSE
        (* Process Writer *)
        /\ r = [self \in Writers |-> 0]
        /\ target = [self \in Writers |-> 0]
        /\ n = [self \in Writers |-> 0]
        /\ sh = [self \in Writers |-> 1]
        /\ pc = [self \in ProcSet |-> CASE self \in Writers -> "Loop"
                                        [] self = 0 -> "Cas"]

Loop(self) == /\ pc[self] = "Loop"
              /\ IF r[self] < Rounds
                    THEN /\ r' = [r EXCEPT ![self] = r[self] + 1]
                         /\ pc' = [pc EXCEPT ![self] = "Claim"]
                    ELSE /\ pc' = [pc EXCEPT ![self] = "Finish"]
                         /\ r' = r
              /\ UNCHANGED << live, claimed, buf, pushed, drained, aborted, 
                              thrown, target, n, sh >>

Claim(self) == /\ pc[self] = "Claim"
               /\ \E c \in 0..MaxItems:
                    \E t \in Shards:
                      /\ target' = [target EXCEPT ![self] = c]
                      /\ sh' = [sh EXCEPT ![self] = t]
                      /\ n' = [n EXCEPT ![self] = 0]
                      /\ IF live >= Bit \/ claimed[t]
                            THEN /\ aborted' = (aborted \union {self})
                                 /\ pc' = [pc EXCEPT ![self] = "Finish"]
                                 /\ UNCHANGED << live, claimed >>
                            ELSE /\ live' = live + 1
                                 /\ claimed' = [claimed EXCEPT ![t] = TRUE]
                                 /\ pc' = [pc EXCEPT ![self] = "Push"]
                                 /\ UNCHANGED aborted
               /\ UNCHANGED << buf, pushed, drained, thrown, r >>

Push(self) == /\ pc[self] = "Push"
              /\ IF n[self] < target[self]
                    THEN /\ n' = [n EXCEPT ![self] = n[self] + 1]
                         /\ buf' = [buf EXCEPT ![sh[self]] = Append(buf[sh[self]], <<self, r[self], n'[self]>>)]
                         /\ pushed' = (pushed \union {<<self, r[self], n'[self]>>})
                         /\ pc' = [pc EXCEPT ![self] = "Push"]
                    ELSE /\ pc' = [pc EXCEPT ![self] = "ReleaseClaim"]
                         /\ UNCHANGED << buf, pushed, n >>
              /\ UNCHANGED << live, claimed, drained, aborted, thrown, r, 
                              target, sh >>

ReleaseClaim(self) == /\ pc[self] = "ReleaseClaim"
                      /\ claimed' = [claimed EXCEPT ![sh[self]] = FALSE]
                      /\ pc' = [pc EXCEPT ![self] = "ReleaseLive"]
                      /\ UNCHANGED << live, buf, pushed, drained, aborted, 
                                      thrown, r, target, n, sh >>

ReleaseLive(self) == /\ pc[self] = "ReleaseLive"
                     /\ live' = live - 1
                     /\ pc' = [pc EXCEPT ![self] = "Loop"]
                     /\ UNCHANGED << claimed, buf, pushed, drained, aborted, 
                                     thrown, r, target, n, sh >>

Finish(self) == /\ pc[self] = "Finish"
                /\ TRUE
                /\ pc' = [pc EXCEPT ![self] = "Done"]
                /\ UNCHANGED << live, claimed, buf, pushed, drained, aborted, 
                                thrown, r, target, n, sh >>

Writer(self) == Loop(self) \/ Claim(self) \/ Push(self)
                   \/ ReleaseClaim(self) \/ ReleaseLive(self)
                   \/ Finish(self)

Cas == /\ pc[0] = "Cas"
       /\ live = 0
       /\ live' = Bit
       /\ pc' = [pc EXCEPT ![0] = "DrainRead"]
       /\ UNCHANGED << claimed, buf, pushed, drained, aborted, thrown, r, 
                       target, n, sh >>

DrainRead == /\ pc[0] = "DrainRead"
             /\ drained' = (drained \union BufItems)
             /\ pc' = [pc EXCEPT ![0] = "Fn"]
             /\ UNCHANGED << live, claimed, buf, pushed, aborted, thrown, r, 
                             target, n, sh >>

Fn == /\ pc[0] = "Fn"
      /\ \/ /\ TRUE
            /\ UNCHANGED thrown
         \/ /\ thrown' = TRUE
      /\ pc' = [pc EXCEPT ![0] = "DrainClear"]
      /\ UNCHANGED << live, claimed, buf, pushed, drained, aborted, r, target, 
                      n, sh >>

DrainClear == /\ pc[0] = "DrainClear"
              /\ buf' = [x \in Shards |-> <<>>]
              /\ pc' = [pc EXCEPT ![0] = "Unlock"]
              /\ UNCHANGED << live, claimed, pushed, drained, aborted, thrown, 
                              r, target, n, sh >>

Unlock == /\ pc[0] = "Unlock"
          /\ live' = 0
          /\ pc' = [pc EXCEPT ![0] = "Done"]
          /\ UNCHANGED << claimed, buf, pushed, drained, aborted, thrown, r, 
                          target, n, sh >>

Barrier == Cas \/ DrainRead \/ Fn \/ DrainClear \/ Unlock

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == Barrier
           \/ (\E self \in Writers: Writer(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ \A self \in Writers : WF_vars(Writer(self))
        /\ WF_vars(Barrier)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION

\* Holds its share of `live`: every step before the release fetch_sub.
HoldsClaim(w) == pc[w] \in {"Push", "ReleaseClaim", "ReleaseLive"}

NoDrainUnderWriter ==
  pc[0] \in {"DrainRead", "Fn", "DrainClear"} => \A w \in Writers : ~HoldsClaim(w)

NoPushWhileDraining == Draining => \A w \in Writers : ~HoldsClaim(w)

NoLostItem == pushed = drained \union BufItems

\* The drain reads `claimed` nowhere, but a shard still flagged after the drain started fails the next claim.
NoClaimedWhileDraining == Draining => \A s \in Shards : ~claimed[s]

\* A throwing fn_ must not leave the draining bit set.
UnlockedWhenDone == pc[0] = "Done" => live < Bit

Drained == <>(pc[0] = "Done")
=============================================================================
