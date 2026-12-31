---------------------------- MODULE NumberRefresh ----------------------------
(***************************************************************************)
(* The turn of one page: its numbers are refreshed while setters and a     *)
(* claim write to it, and the clock steps just before.                     *)
(*                                                                         *)
(* Sources: NumberStore.cpp (refresh, aged, claim, place), NumberPage.cpp  *)
(* (raise), ChangeNumber.hpp (isAhead), ../Registry.cpp                    *)
(* (closeChanges), ../Component/HierarchyComponent.cpp (mark).             *)
(* The wrap over many steps is the matter of NumberAge.tla, places and     *)
(* runs that of NumberStore.tla.                                           *)
(*                                                                         *)
(* One label per load, store, compare-exchange and lock operation.         *)
(* Folded:                                                                 *)
(* - One page, one group. Each setter has a place, the claim gets a free   *)
(*   one: a component is written by one thread at a time.                  *)
(* - One step of the clock and one refresh. The first state takes every    *)
(*   mix of the ages at the borders, see Ages.                             *)
(* - The refresh runs right after the step and alone moves the clock, so   *)
(*   its number is the clock.                                              *)
(* - The weak compare-exchange fails only if the value differs.            *)
(* Left out: value numbers (one more place each), refreshAll (the clock    *)
(* rests there), the check of the page count before the lock, new pages,   *)
(* vacate, readers (they need a sync point), memory orders.                *)
(*                                                                         *)
(* A writer may load the clock before the step and store after the         *)
(* refresh. A copied number is then OldAge + 1 old, not OldAge:            *)
(* NumberRefreshExactLimit.cfg must fail for this. The numbers have room   *)
(* for it, see Limit.                                                      *)
(*                                                                         *)
(* Checked: NumberRefresh.cfg, NumberRefreshEnds.cfg (everybody ends, one  *)
(* setter only). The files Mutation*.cfg must fail.                        *)
(***************************************************************************)
EXTENDS Integers

CONSTANTS
    Numbers,    \* count of stored numbers
    Window,     \* changeWindow
    Interval,   \* ageInterval
    Setters,    \* places with a setter, of 1 and 2
    Bug         \* "none" or the name of a mutation

Claimer == 3
Refresher == 4
Places == 1..3                                      \* a writer's place has its number
Start == Numbers                                    \* clock before the step

OldAge == Window + 1                                \* age of a refreshed number
Limit == OldAge + 1                                 \* most a number may be old after the turn
Oldest == OldAge + Interval                         \* before the next turn: Limit after Interval - 1 steps
ASSUME Oldest + 1 < Numbers
Ages == {OldAge - 1, OldAge, Oldest}                \* before the step: stays, just too old, as old as can be

Stored(n) == n % Numbers
Aged(n, at) == IF Stored(at - n) > OldAge THEN Stored(at - OldAge) ELSE n
IsAhead(held, n) == Stored(n - held) > (Oldest + Numbers - 1) \div 2

(*--algorithm NumberRefresh
variables
    now = Start,                                    \* ChangeClock
    lock = 0,                                       \* _lck: its owner, 0 if free
    number \in [Places -> {Stored(Start - a) : a \in Ages}],
    group \in {n \in {Stored(Start - a) : a \in Ages} :  \* newestIn
                 \A p \in Places : Stored(Start - n) <= Stored(Start - number[p])},
    newest = Start - Stored(Start - group),         \* 64 bits, never wraps
    copy \in {Stored(Start - a) : a \in Ages},      \* what the claimed place receives
    written = number;                               \* ghost: what a writer stored last

define
    Age(n) == Stored(now - n)
end define;

fair process Refresh = Refresher
variables current = 0, place = 1;
begin
Step:
    now := now + 1;
LockPages:
    await lock = 0;
    lock := Refresher;
LoadGroup:
    current := group;
    if Aged(current, now) = current then
        goto LoadPlace;
    end if;
SwapGroup:
    if group = current \/ Bug = "RefreshStoresGroup" then
        group := Aged(current, now);
    end if;
LoadPlace:
    current := number[place];
    if Aged(current, now) = current then
        goto NextPlace;
    end if;
SwapPlace:
    if number[place] = current \/ Bug = "RefreshStoresPlace" then
        number[place] := Aged(current, now);
    end if;
NextPlace:
    if place < Claimer then
        place := place + 1;
        goto LoadPlace;
    else
        current := 0;
        lock := 0;
    end if;
end process;

\* mark(), and for the claimer claim() and place()
fair process Writer \in Setters \cup {Claimer}
variables mine = 0, held = 0;
begin
Enter:
    if self = Claimer then
        await lock = 0;
        lock := self;
    end if;
ReadClock:
    mine := now;
LoadNewest:
    held := newest;
RaiseNewest:
    if held < mine then
        if newest = held then
            newest := mine;
        else
            held := newest;
            goto RaiseNewest;
        end if;
    end if;
LoadNewestIn:
    held := group;
RaiseNewestIn:
    if held # Stored(mine) /\ ~IsAhead(held, Stored(mine)) then
        if group = held then
            group := Stored(mine);
        else
            held := group;
            goto RaiseNewestIn;
        end if;
    end if;
Leave:
    held := 0;                                      \* dead from here: fewer states
    if self = Claimer then
        lock := 0;
    else
        goto Store;
    end if;
ReadClockAgain:                                     \* place() has left the lock
    mine := now;
Store:
    with n = IF self = Claimer THEN Aged(copy, mine) ELSE Stored(mine) do
        number[self] := n;
        written[self] := n;
    end with;
    if self = Claimer then
        copy := 0;
        mine := 0;
    end if;
end process;
end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES now, lock, number, group, newest, copy, written, pc

(* define statement *)
Age(n) == Stored(now - n)

VARIABLES current, place, mine, held

vars == << now, lock, number, group, newest, copy, written, pc, current, 
           place, mine, held >>

ProcSet == {Refresher} \cup (Setters \cup {Claimer})

Init == (* Global variables *)
        /\ now = Start
        /\ lock = 0
        /\ number \in [Places -> {Stored(Start - a) : a \in Ages}]
        /\ group \in {n \in {Stored(Start - a) : a \in Ages} :
                        \A p \in Places : Stored(Start - n) <= Stored(Start - number[p])}
        /\ newest = Start - Stored(Start - group)
        /\ copy \in {Stored(Start - a) : a \in Ages}
        /\ written = number
        (* Process Refresh *)
        /\ current = 0
        /\ place = 1
        (* Process Writer *)
        /\ mine = [self \in Setters \cup {Claimer} |-> 0]
        /\ held = [self \in Setters \cup {Claimer} |-> 0]
        /\ pc = [self \in ProcSet |-> CASE self = Refresher -> "Step"
                                        [] self \in Setters \cup {Claimer} -> "Enter"]

Step == /\ pc[Refresher] = "Step"
        /\ now' = now + 1
        /\ pc' = [pc EXCEPT ![Refresher] = "LockPages"]
        /\ UNCHANGED << lock, number, group, newest, copy, written, current, 
                        place, mine, held >>

LockPages == /\ pc[Refresher] = "LockPages"
             /\ lock = 0
             /\ lock' = Refresher
             /\ pc' = [pc EXCEPT ![Refresher] = "LoadGroup"]
             /\ UNCHANGED << now, number, group, newest, copy, written, 
                             current, place, mine, held >>

LoadGroup == /\ pc[Refresher] = "LoadGroup"
             /\ current' = group
             /\ IF Aged(current', now) = current'
                   THEN /\ pc' = [pc EXCEPT ![Refresher] = "LoadPlace"]
                   ELSE /\ pc' = [pc EXCEPT ![Refresher] = "SwapGroup"]
             /\ UNCHANGED << now, lock, number, group, newest, copy, written, 
                             place, mine, held >>

SwapGroup == /\ pc[Refresher] = "SwapGroup"
             /\ IF group = current \/ Bug = "RefreshStoresGroup"
                   THEN /\ group' = Aged(current, now)
                   ELSE /\ TRUE
                        /\ group' = group
             /\ pc' = [pc EXCEPT ![Refresher] = "LoadPlace"]
             /\ UNCHANGED << now, lock, number, newest, copy, written, current, 
                             place, mine, held >>

LoadPlace == /\ pc[Refresher] = "LoadPlace"
             /\ current' = number[place]
             /\ IF Aged(current', now) = current'
                   THEN /\ pc' = [pc EXCEPT ![Refresher] = "NextPlace"]
                   ELSE /\ pc' = [pc EXCEPT ![Refresher] = "SwapPlace"]
             /\ UNCHANGED << now, lock, number, group, newest, copy, written, 
                             place, mine, held >>

SwapPlace == /\ pc[Refresher] = "SwapPlace"
             /\ IF number[place] = current \/ Bug = "RefreshStoresPlace"
                   THEN /\ number' = [number EXCEPT ![place] = Aged(current, now)]
                   ELSE /\ TRUE
                        /\ UNCHANGED number
             /\ pc' = [pc EXCEPT ![Refresher] = "NextPlace"]
             /\ UNCHANGED << now, lock, group, newest, copy, written, current, 
                             place, mine, held >>

NextPlace == /\ pc[Refresher] = "NextPlace"
             /\ IF place < Claimer
                   THEN /\ place' = place + 1
                        /\ pc' = [pc EXCEPT ![Refresher] = "LoadPlace"]
                        /\ UNCHANGED << lock, current >>
                   ELSE /\ current' = 0
                        /\ lock' = 0
                        /\ pc' = [pc EXCEPT ![Refresher] = "Done"]
                        /\ place' = place
             /\ UNCHANGED << now, number, group, newest, copy, written, mine, 
                             held >>

Refresh == Step \/ LockPages \/ LoadGroup \/ SwapGroup \/ LoadPlace
              \/ SwapPlace \/ NextPlace

Enter(self) == /\ pc[self] = "Enter"
               /\ IF self = Claimer
                     THEN /\ lock = 0
                          /\ lock' = self
                     ELSE /\ TRUE
                          /\ lock' = lock
               /\ pc' = [pc EXCEPT ![self] = "ReadClock"]
               /\ UNCHANGED << now, number, group, newest, copy, written, 
                               current, place, mine, held >>

ReadClock(self) == /\ pc[self] = "ReadClock"
                   /\ mine' = [mine EXCEPT ![self] = now]
                   /\ pc' = [pc EXCEPT ![self] = "LoadNewest"]
                   /\ UNCHANGED << now, lock, number, group, newest, copy, 
                                   written, current, place, held >>

LoadNewest(self) == /\ pc[self] = "LoadNewest"
                    /\ held' = [held EXCEPT ![self] = newest]
                    /\ pc' = [pc EXCEPT ![self] = "RaiseNewest"]
                    /\ UNCHANGED << now, lock, number, group, newest, copy, 
                                    written, current, place, mine >>

RaiseNewest(self) == /\ pc[self] = "RaiseNewest"
                     /\ IF held[self] < mine[self]
                           THEN /\ IF newest = held[self]
                                      THEN /\ newest' = mine[self]
                                           /\ pc' = [pc EXCEPT ![self] = "LoadNewestIn"]
                                           /\ held' = held
                                      ELSE /\ held' = [held EXCEPT ![self] = newest]
                                           /\ pc' = [pc EXCEPT ![self] = "RaiseNewest"]
                                           /\ UNCHANGED newest
                           ELSE /\ pc' = [pc EXCEPT ![self] = "LoadNewestIn"]
                                /\ UNCHANGED << newest, held >>
                     /\ UNCHANGED << now, lock, number, group, copy, written, 
                                     current, place, mine >>

LoadNewestIn(self) == /\ pc[self] = "LoadNewestIn"
                      /\ held' = [held EXCEPT ![self] = group]
                      /\ pc' = [pc EXCEPT ![self] = "RaiseNewestIn"]
                      /\ UNCHANGED << now, lock, number, group, newest, copy, 
                                      written, current, place, mine >>

RaiseNewestIn(self) == /\ pc[self] = "RaiseNewestIn"
                       /\ IF held[self] # Stored(mine[self]) /\ ~IsAhead(held[self], Stored(mine[self]))
                             THEN /\ IF group = held[self]
                                        THEN /\ group' = Stored(mine[self])
                                             /\ pc' = [pc EXCEPT ![self] = "Leave"]
                                             /\ held' = held
                                        ELSE /\ held' = [held EXCEPT ![self] = group]
                                             /\ pc' = [pc EXCEPT ![self] = "RaiseNewestIn"]
                                             /\ group' = group
                             ELSE /\ pc' = [pc EXCEPT ![self] = "Leave"]
                                  /\ UNCHANGED << group, held >>
                       /\ UNCHANGED << now, lock, number, newest, copy, 
                                       written, current, place, mine >>

Leave(self) == /\ pc[self] = "Leave"
               /\ held' = [held EXCEPT ![self] = 0]
               /\ IF self = Claimer
                     THEN /\ lock' = 0
                          /\ pc' = [pc EXCEPT ![self] = "ReadClockAgain"]
                     ELSE /\ pc' = [pc EXCEPT ![self] = "Store"]
                          /\ lock' = lock
               /\ UNCHANGED << now, number, group, newest, copy, written, 
                               current, place, mine >>

ReadClockAgain(self) == /\ pc[self] = "ReadClockAgain"
                        /\ mine' = [mine EXCEPT ![self] = now]
                        /\ pc' = [pc EXCEPT ![self] = "Store"]
                        /\ UNCHANGED << now, lock, number, group, newest, copy, 
                                        written, current, place, held >>

Store(self) == /\ pc[self] = "Store"
               /\ LET n == IF self = Claimer THEN Aged(copy, mine[self]) ELSE Stored(mine[self]) IN
                    /\ number' = [number EXCEPT ![self] = n]
                    /\ written' = [written EXCEPT ![self] = n]
               /\ IF self = Claimer
                     THEN /\ copy' = 0
                          /\ mine' = [mine EXCEPT ![self] = 0]
                     ELSE /\ TRUE
                          /\ UNCHANGED << copy, mine >>
               /\ pc' = [pc EXCEPT ![self] = "Done"]
               /\ UNCHANGED << now, lock, group, newest, current, place, held >>

Writer(self) == Enter(self) \/ ReadClock(self) \/ LoadNewest(self)
                   \/ RaiseNewest(self) \/ LoadNewestIn(self)
                   \/ RaiseNewestIn(self) \/ Leave(self)
                   \/ ReadClockAgain(self) \/ Store(self)

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == Refresh
           \/ (\E self \in Setters \cup {Claimer}: Writer(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ WF_vars(Refresh)
        /\ \A self \in Setters \cup {Claimer} : WF_vars(Writer(self))

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION

\* A refresh changes only what is too old to matter, and never what a writer stored meanwhile.
NoFreshLost == \A p \in Places :
    \/ number[p] = written[p]
    \/ Age(written[p]) > OldAge /\ Age(number[p]) = OldAge

\* A reader may skip the group, whether its writers are finished or not.
GroupCovers == \A p \in Places : Age(group) <= Age(number[p])

PageCovers == \A s \in Setters : pc[s] = "Done" => newest >= mine[s]

NoneOlderThan(age) == pc[Refresher] = "Done" =>
    Age(group) <= OldAge /\ \A p \in Places : Age(number[p]) <= age
NoneTooOld == NoneOlderThan(Limit)
ExactLimit == NoneOlderThan(OldAge)
=============================================================================
