------------------------------ MODULE NumberAge ------------------------------
(***************************************************************************)
(* Ageing of short change numbers: they wrap, so every page is refreshed   *)
(* once in Interval steps, before an old number can look new.              *)
(*                                                                         *)
(* Sources: Registry.cpp (closeChanges), NumberStore.cpp (claim, place,    *)
(* moveRun, collect), NumberPage.hpp, ../Component/HierarchyComponent.cpp. *)
(* Threads and places are the matter of NumberStore.tla.                   *)
(*                                                                         *)
(* Folded:                                                                 *)
(* - A setter and a move are one step each: nobody reads or closes while a *)
(*   writer runs.                                                          *)
(* - A page has one group with one place. One component. A free place keeps*)
(*   its old number. A new component is a moved one that changed long ago. *)
(* - The clock counts modulo Numbers * Interval. Only its rest by each of  *)
(*   the two is used, so this is the same as a clock that never wraps.     *)
(* - A page's own number has 64 bits and never wraps. It is kept as its    *)
(*   true age, as is the time of the last change. True ages stop at Oldest:*)
(*   no reader asks further back.                                          *)
(* - Readers have no state: the invariants ask for every lag in every      *)
(*   state. `behind` counts the closes since the reader last looked, so it *)
(*   has seen the number now - behind - 1.                                 *)
(*                                                                         *)
(* Checked: NumberAge.cfg, NumberAgeLimit.cfg (the largest interval),      *)
(* NumberAgeLastStep.cfg (one more, ages taken from the closed number).    *)
(* The files Mutation*.cfg must fail.                                      *)
(*                                                                         *)
(* The limit Window + 1 + Interval <= Numbers - 1 is exact: at its turn a  *)
(* number can be that old, and one more wraps to age 0. Only a turn that   *)
(* takes ages from the closed number, with nobody reading inside the       *)
(* close, allows Window + Interval <= Numbers - 1.                         *)
(* A number that wraps is reported once too often, never lost.             *)
(***************************************************************************)
EXTENDS Integers

CONSTANTS
    Numbers,        \* count of stored numbers: 2^16 in the code, the largest is one less
    Window,         \* changeWindow: closes a reader may be behind
    Interval,       \* ageInterval: every page has its turn once in so many closes
    OldAge,         \* age that older numbers are set to: Window + 1
    FullAfter,      \* a reader further behind reads everything: Window
    ReadInClose,    \* TRUE: somebody reads between the advance and the page's turn
    AgeFromClosed,  \* TRUE: the turn takes ages from the number just closed and adds one in a wider type
    Bug             \* "none" or the name of a mutation

Pages == 1..2
Lags == 0..Window
Oldest == Window + 3

Older(age) == IF age < Oldest THEN age + 1 ELSE Oldest

(*--algorithm NumberAge
variables
    now = 0,                                        \* ChangeClock
    at = 1,                                         \* the page where the component lives
    number = [p \in Pages |-> (0 - OldAge) % Numbers],
    group = [p \in Pages |-> (0 - OldAge) % Numbers],  \* newestIn
    newest = [p \in Pages |-> Oldest],              \* true age of the page's number, which is also the group's
    changed = Oldest;                               \* ghost: true age of the last change

define
    Stored(n) == n % Numbers
    Age(n) == Stored(now - n)
    \* An age that is too high becomes OldAge.
    Refreshed(n, age) == IF age > OldAge THEN Stored(now - OldAge) ELSE n
    AgeAtTurn(n) == IF AgeFromClosed THEN Stored(now - 1 - n) + 1 ELSE Age(n)
end define;

begin
Open:
    either \* a setter
        number[at] := Stored(now);
        group[at] := Stored(now);
        newest[at] := 0;
        changed := 0;
        goto Open;
    or \* a move: claim() raises, then the number is copied
        with to = 3 - at do
            number[to] := IF Bug = "CopyNotRefreshed" THEN number[at]
                          ELSE Refreshed(number[at], Age(number[at]));
            if Bug # "ClaimLeavesGroup" then
                group[to] := Stored(now);
            end if;
            if Bug # "ClaimLeavesPage" then
                newest[to] := 0;
            end if;
            at := to;
        end with;
        goto Open;
    or \* closeChanges()
        now := (now + 1) % (Numbers * Interval);
        newest := [p \in Pages |-> Older(newest[p])];
        changed := Older(changed);
    end either;
Turn:
    with due = {p \in Pages : now % Interval = p % Interval},
         missed \in IF Bug = "TurnMissed" THEN SUBSET due ELSE {{}} do
        number := [p \in Pages |-> IF p \in due \ missed THEN Refreshed(number[p], AgeAtTurn(number[p])) ELSE number[p]];
        group := [p \in Pages |-> IF p \in due \ missed /\ Bug # "GroupNotRefreshed"
                                  THEN Refreshed(group[p], AgeAtTurn(group[p])) ELSE group[p]];
    end with;
    goto Open;
end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES now, at, number, group, newest, changed, pc

(* define statement *)
Stored(n) == n % Numbers
Age(n) == Stored(now - n)

Refreshed(n, age) == IF age > OldAge THEN Stored(now - OldAge) ELSE n
AgeAtTurn(n) == IF AgeFromClosed THEN Stored(now - 1 - n) + 1 ELSE Age(n)


vars == << now, at, number, group, newest, changed, pc >>

Init == (* Global variables *)
        /\ now = 0
        /\ at = 1
        /\ number = [p \in Pages |-> (0 - OldAge) % Numbers]
        /\ group = [p \in Pages |-> (0 - OldAge) % Numbers]
        /\ newest = [p \in Pages |-> Oldest]
        /\ changed = Oldest
        /\ pc = "Open"

Open == /\ pc = "Open"
        /\ \/ /\ number' = [number EXCEPT ![at] = Stored(now)]
              /\ group' = [group EXCEPT ![at] = Stored(now)]
              /\ newest' = [newest EXCEPT ![at] = 0]
              /\ changed' = 0
              /\ pc' = "Open"
              /\ UNCHANGED <<now, at>>
           \/ /\ LET to == 3 - at IN
                   /\ number' = [number EXCEPT ![to] = IF Bug = "CopyNotRefreshed" THEN number[at]
                                                       ELSE Refreshed(number[at], Age(number[at]))]
                   /\ IF Bug # "ClaimLeavesGroup"
                         THEN /\ group' = [group EXCEPT ![to] = Stored(now)]
                         ELSE /\ TRUE
                              /\ group' = group
                   /\ IF Bug # "ClaimLeavesPage"
                         THEN /\ newest' = [newest EXCEPT ![to] = 0]
                         ELSE /\ TRUE
                              /\ UNCHANGED newest
                   /\ at' = to
              /\ pc' = "Open"
              /\ UNCHANGED <<now, changed>>
           \/ /\ now' = (now + 1) % (Numbers * Interval)
              /\ newest' = [p \in Pages |-> Older(newest[p])]
              /\ changed' = Older(changed)
              /\ pc' = "Turn"
              /\ UNCHANGED <<at, number, group>>

Turn == /\ pc = "Turn"
        /\ LET due == {p \in Pages : now % Interval = p % Interval} IN
             \E missed \in IF Bug = "TurnMissed" THEN SUBSET due ELSE {{}}:
               /\ number' = [p \in Pages |-> IF p \in due \ missed THEN Refreshed(number[p], AgeAtTurn(number[p])) ELSE number[p]]
               /\ group' = [p \in Pages |-> IF p \in due \ missed /\ Bug # "GroupNotRefreshed"
                                            THEN Refreshed(group[p], AgeAtTurn(group[p])) ELSE group[p]]
        /\ pc' = "Open"
        /\ UNCHANGED << now, at, newest, changed >>

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == pc = "Done" /\ UNCHANGED vars

Next == Open \/ Turn
           \/ Terminating

Spec == Init /\ [][Next]_vars

Termination == <>(pc = "Done")

\* END TRANSLATION

Readable == pc = "Open" \/ ReadInClose

LooksNew(n, behind) == Age(n) < behind + 1
IsNew(age, behind) == age < behind + 1

\* collect(): is the component reported?
Reported(behind) ==
    \/ behind > FullAfter
    \/ /\ IsNew(newest[at], behind)
       /\ LooksNew(group[at], behind)
       /\ LooksNew(number[at], behind)

\* A number looks new exactly if it is.
NumberTellsAge == Readable => \A b \in Lags : LooksNew(number[at], b) = IsNew(changed, b)

\* No change is skipped because of its page or its group.
NothingSkipped == Readable => \A b \in Lags :
    IsNew(changed, b) => IsNew(newest[at], b) /\ LooksNew(group[at], b)

\* A quiet group is not opened. Only costs time if it breaks.
GroupTellsAge == Readable => \A p \in Pages, b \in Lags : LooksNew(group[p], b) = IsNew(newest[p], b)

\* What the reader gets in the end.
ReadsRight == Readable => \A b \in 0..(Window + 2) : Reported(b) = (b > Window \/ IsNew(changed, b))
=============================================================================
