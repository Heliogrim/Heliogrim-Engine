------------------------------- MODULE TraceRing -------------------------------
(***************************************************************************)
(* Model of TraceRing.cpp (`push`, `drain`) with the drain loop of the     *)
(* RingTest.ConcurrentNoTornRecords harness: one producer, one drainer.    *)
(*                                                                         *)
(* A slot has two fields (A, B) standing for the five relaxed atomic_ref   *)
(* stores; a record is torn when they differ, overwritten when they equal  *)
(* a later index. Push writes `index` into both.                           *)
(*                                                                         *)
(* One label per atomic operation: PClaim (`_claim` store; the relaxed     *)
(* `_head` load is the producer's own value `h` and the release fence is   *)
(* folded), PWriteA, PWriteB, PPublish (`_head` release store). Drain:     *)
(* DHead (`_head` acquire load and the range arithmetic), DLoadA, DLoadB   *)
(* per copied record, DClaim (acquire fence + `_claim` load), DPublish     *)
(* (drainer-local arithmetic, `dropped_` and `_tail`; nothing the          *)
(* producer reads). The `out_` compaction is folded into DPublish.         *)
(*                                                                         *)
(* TLC checks this under sequential consistency; the memory orders (the   *)
(* claim/fence pairing in particular) are Relacy's job.                    *)
(*                                                                         *)
(* The producer has no `await`: every one of its steps is enabled in every *)
(* state, which is "the producer never waits"; ProducerProgress states it  *)
(* as liveness.                                                            *)
(*                                                                         *)
(* Mutation (scratch copy): PClaim moved after PWriteB fails NoTorn.       *)
(* Passes Cap=4 Total=11 Out=3 (590k distinct states, 2 min) and Cap=2   *)
(* Total=7 Out=2 (48k states, 7 s); Out < Cap covers a truncated drain.   *)
(***************************************************************************)
EXTENDS Naturals, Sequences

CONSTANTS Cap, Total, Out, Producer, Drainer

ASSUME Cap \in Nat \ {0} /\ Total \in Nat /\ Out \in Nat \ {0}

(* --algorithm TraceRing
variables
    head = 0,
    claim = 0,
    slotA = [s \in 0..(Cap - 1) |-> Total],
    slotB = [s \in 0..(Cap - 1) |-> Total],
    tail = 0,
    returned = <<>>,
    dropped = 0,
    pdone = FALSE;

define
    Max(x, y) == IF x > y THEN x ELSE y
    Min(x, y) == IF x < y THEN x ELSE y
    Sub0(x, y) == IF x > y THEN x - y ELSE 0

    \* Every returned record is whole and is the record pushed at its index (not torn, not overwritten).
    NoTorn == \A k \in 1..Len(returned) :
        returned[k].a = returned[k].idx /\ returned[k].b = returned[k].idx

    \* Records come back oldest first.
    Ordered == \A k \in 1..(Len(returned) - 1) : returned[k].idx < returned[k + 1].idx

    \* Between drains every consumed index is either returned or counted as dropped.
    Accounted == pc[Drainer] = "DLoop" => Len(returned) + dropped = tail

    \* With the producer idle at the end, nothing is lost or counted twice.
    AllAccounted == pc[Drainer] = "Done" => (tail = Total /\ Len(returned) + dropped = Total)

    \* `_claim` announces at most the one record in flight.
    ClaimBound == head <= claim /\ claim <= head + 1 /\ tail <= head

    ProducerProgress == \A k \in 0..(Total - 1) : head = k ~> head = k + 1
    Finished == <>(pc[Producer] = "Done" /\ pc[Drainer] = "Done")
end define;

fair process producer = Producer
variables h = 0;
begin
PLoop:
    while h < Total do
PClaim:
        claim := h + 1;
PWriteA:
        slotA[h % Cap] := h;
PWriteB:
        slotB[h % Cap] := h;
PPublish:
        head := h + 1;
        h := h + 1;
    end while;
PDone:
    pdone := TRUE;
end process;

fair process drainer = Drainer
variables h1 = 0, start = 0, count = 0, i = 0, a = 0, out = <<>>, c = 0;
begin
DLoop:
    while ~pdone \/ tail < head do
DHead:
        h1 := head;
        start := Max(tail, Sub0(head, Cap));
        count := Min(head - Max(tail, Sub0(head, Cap)), Out);
        i := 0;
DCopy:
        while i < count do
DLoadA:
            a := slotA[(start + i) % Cap];
DLoadB:
            out := Append(out, [idx |-> start + i, a |-> a, b |-> slotB[(start + i) % Cap]]);
            i := i + 1;
            a := 0;
        end while;
DClaim:
        c := claim;
DPublish:
        with fv = Min(Max(start, Sub0(c, Cap)), start + count) do
            returned := returned \o SubSeq(out, fv - start + 1, count);
            dropped := dropped + (fv - tail);
        end with;
        tail := start + count;
        \* Dead locals reset so stale copies do not multiply states.
        h1 := 0; start := 0; count := 0; i := 0; out := <<>>; c := 0;
    end while;
end process;

end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES head, claim, slotA, slotB, tail, returned, dropped, pdone, pc

(* define statement *)
Max(x, y) == IF x > y THEN x ELSE y
Min(x, y) == IF x < y THEN x ELSE y
Sub0(x, y) == IF x > y THEN x - y ELSE 0


NoTorn == \A k \in 1..Len(returned) :
    returned[k].a = returned[k].idx /\ returned[k].b = returned[k].idx


Ordered == \A k \in 1..(Len(returned) - 1) : returned[k].idx < returned[k + 1].idx


Accounted == pc[Drainer] = "DLoop" => Len(returned) + dropped = tail


AllAccounted == pc[Drainer] = "Done" => (tail = Total /\ Len(returned) + dropped = Total)


ClaimBound == head <= claim /\ claim <= head + 1 /\ tail <= head

ProducerProgress == \A k \in 0..(Total - 1) : head = k ~> head = k + 1
Finished == <>(pc[Producer] = "Done" /\ pc[Drainer] = "Done")

VARIABLES h, h1, start, count, i, a, out, c

vars == << head, claim, slotA, slotB, tail, returned, dropped, pdone, pc, h, 
           h1, start, count, i, a, out, c >>

ProcSet == {Producer} \cup {Drainer}

Init == (* Global variables *)
        /\ head = 0
        /\ claim = 0
        /\ slotA = [s \in 0..(Cap - 1) |-> Total]
        /\ slotB = [s \in 0..(Cap - 1) |-> Total]
        /\ tail = 0
        /\ returned = <<>>
        /\ dropped = 0
        /\ pdone = FALSE
        (* Process producer *)
        /\ h = 0
        (* Process drainer *)
        /\ h1 = 0
        /\ start = 0
        /\ count = 0
        /\ i = 0
        /\ a = 0
        /\ out = <<>>
        /\ c = 0
        /\ pc = [self \in ProcSet |-> CASE self = Producer -> "PLoop"
                                        [] self = Drainer -> "DLoop"]

PLoop == /\ pc[Producer] = "PLoop"
         /\ IF h < Total
               THEN /\ pc' = [pc EXCEPT ![Producer] = "PClaim"]
               ELSE /\ pc' = [pc EXCEPT ![Producer] = "PDone"]
         /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, 
                         pdone, h, h1, start, count, i, a, out, c >>

PClaim == /\ pc[Producer] = "PClaim"
          /\ claim' = h + 1
          /\ pc' = [pc EXCEPT ![Producer] = "PWriteA"]
          /\ UNCHANGED << head, slotA, slotB, tail, returned, dropped, pdone, 
                          h, h1, start, count, i, a, out, c >>

PWriteA == /\ pc[Producer] = "PWriteA"
           /\ slotA' = [slotA EXCEPT ![h % Cap] = h]
           /\ pc' = [pc EXCEPT ![Producer] = "PWriteB"]
           /\ UNCHANGED << head, claim, slotB, tail, returned, dropped, pdone, 
                           h, h1, start, count, i, a, out, c >>

PWriteB == /\ pc[Producer] = "PWriteB"
           /\ slotB' = [slotB EXCEPT ![h % Cap] = h]
           /\ pc' = [pc EXCEPT ![Producer] = "PPublish"]
           /\ UNCHANGED << head, claim, slotA, tail, returned, dropped, pdone, 
                           h, h1, start, count, i, a, out, c >>

PPublish == /\ pc[Producer] = "PPublish"
            /\ head' = h + 1
            /\ h' = h + 1
            /\ pc' = [pc EXCEPT ![Producer] = "PLoop"]
            /\ UNCHANGED << claim, slotA, slotB, tail, returned, dropped, 
                            pdone, h1, start, count, i, a, out, c >>

PDone == /\ pc[Producer] = "PDone"
         /\ pdone' = TRUE
         /\ pc' = [pc EXCEPT ![Producer] = "Done"]
         /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, h, 
                         h1, start, count, i, a, out, c >>

producer == PLoop \/ PClaim \/ PWriteA \/ PWriteB \/ PPublish \/ PDone

DLoop == /\ pc[Drainer] = "DLoop"
         /\ IF ~pdone \/ tail < head
               THEN /\ pc' = [pc EXCEPT ![Drainer] = "DHead"]
               ELSE /\ pc' = [pc EXCEPT ![Drainer] = "Done"]
         /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, 
                         pdone, h, h1, start, count, i, a, out, c >>

DHead == /\ pc[Drainer] = "DHead"
         /\ h1' = head
         /\ start' = Max(tail, Sub0(head, Cap))
         /\ count' = Min(head - Max(tail, Sub0(head, Cap)), Out)
         /\ i' = 0
         /\ pc' = [pc EXCEPT ![Drainer] = "DCopy"]
         /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, 
                         pdone, h, a, out, c >>

DCopy == /\ pc[Drainer] = "DCopy"
         /\ IF i < count
               THEN /\ pc' = [pc EXCEPT ![Drainer] = "DLoadA"]
               ELSE /\ pc' = [pc EXCEPT ![Drainer] = "DClaim"]
         /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, 
                         pdone, h, h1, start, count, i, a, out, c >>

DLoadA == /\ pc[Drainer] = "DLoadA"
          /\ a' = slotA[(start + i) % Cap]
          /\ pc' = [pc EXCEPT ![Drainer] = "DLoadB"]
          /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, 
                          pdone, h, h1, start, count, i, out, c >>

DLoadB == /\ pc[Drainer] = "DLoadB"
          /\ out' = Append(out, [idx |-> start + i, a |-> a, b |-> slotB[(start + i) % Cap]])
          /\ i' = i + 1
          /\ a' = 0
          /\ pc' = [pc EXCEPT ![Drainer] = "DCopy"]
          /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, 
                          pdone, h, h1, start, count, c >>

DClaim == /\ pc[Drainer] = "DClaim"
          /\ c' = claim
          /\ pc' = [pc EXCEPT ![Drainer] = "DPublish"]
          /\ UNCHANGED << head, claim, slotA, slotB, tail, returned, dropped, 
                          pdone, h, h1, start, count, i, a, out >>

DPublish == /\ pc[Drainer] = "DPublish"
            /\ LET fv == Min(Max(start, Sub0(c, Cap)), start + count) IN
                 /\ returned' = returned \o SubSeq(out, fv - start + 1, count)
                 /\ dropped' = dropped + (fv - tail)
            /\ tail' = start + count
            /\ h1' = 0
            /\ start' = 0
            /\ count' = 0
            /\ i' = 0
            /\ out' = <<>>
            /\ c' = 0
            /\ pc' = [pc EXCEPT ![Drainer] = "DLoop"]
            /\ UNCHANGED << head, claim, slotA, slotB, pdone, h, a >>

drainer == DLoop \/ DHead \/ DCopy \/ DLoadA \/ DLoadB \/ DClaim
              \/ DPublish

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == producer \/ drainer
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ WF_vars(producer)
        /\ WF_vars(drainer)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION
================================================================================
