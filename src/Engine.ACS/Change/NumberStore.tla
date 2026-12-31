----------------------------- MODULE NumberStore -----------------------------
(***************************************************************************)
(* Change numbers of components, kept side by side in pages per domain.   *)
(*                                                                        *)
(* Sources: NumberStore.cpp (claim, vacate, extend, moveRun,              *)
(* acquire, append, release, collect), NumberPage.cpp (raise),            *)
(* ../Component/HierarchyComponent.cpp (setters), ChangeClock.cpp.        *)
(*                                                                        *)
(* Folded:                                                                *)
(* - A section under the store lock is one step. A claim drops the lock   *)
(*   while it allocates a slab, so it is split there.                     *)
(* - A slab has one page. Only a changed transform is modelled.           *)
(* - Claimed places are filled in the step that claims them: nobody reads *)
(*   them before the actor is done.                                       *)
(* - Raising the page and the group inside a locked section is one step.  *)
(*   A setter has one step per load and per store, in the order page,     *)
(*   group, number. The page is raised with a compare-exchange, the group *)
(*   too, if it does not hold the current number yet.                     *)
(*   The model loads and stores instead: it is the same here, as Advance  *)
(*   waits for the writers, so all of them write the same number.         *)
(* - One process stands for all threads that work on one actor: nobody    *)
(*   writes an actor while its components are added, removed or moved.    *)
(* - Numbers do not wrap (the clock's prune is not modelled). The number  *)
(*   of an unchanged component is 0.                                      *)
(* - Reading and advancing is one step, and waits until nobody writes.    *)
(*   After the reader looked, every number is old, so the clock and the   *)
(*   numbers start again at their first values. Frames never end.         *)
(*                                                                        *)
(* Checked: NumberStore.cfg (two domains, moves),                         *)
(* NumberStoreSlowReader.cfg (a reader that skips a step, an actor too    *)
(* large for a group), NumberStoreOldValues.cfg (free places keep old     *)
(* values), NumberStoreEnds.cfg (no work hangs: no error, 632,852         *)
(* distinct states, 7 min 22 s), NumberStoreGroups.cfg (pages of two      *)
(* groups, two domains). The files Mutation*.cfg must fail.               *)
(* The order of a setter's stores is free for the reader, who waits until *)
(* nobody writes. NewestCovers and GroupCovers hold in the middle of a    *)
(* setter only because the number is stored last.                         *)
(*                                                                        *)
(* Kinds and a late reader (Late), from NumberStore.cpp (claim, extend,   *)
(* mark, vacate, fill, collect), ReaderMask.hpp, ChangeReaders.cpp and    *)
(* Registry.cpp (addChangeReader, visitChanged):                          *)
(* - One reader that wants the transform of the kinds in Wish. A wish for *)
(*   a base class is the same as naming its kinds.                        *)
(* - The kinds are looked up inside the store lock, so entering the       *)
(*   reader table is one step, and a claim sees it or the fill comes      *)
(*   after the claim.                                                     *)
(* - The fill empties the masks of a store in one locked step and then    *)
(*   takes the lock once per page. Pages added in between are left to     *)
(*   claim.                                                               *)
(* - held is NumberPage::components as the kind: it stays until vacate,   *)
(*   while component is emptied earlier.                                  *)
(* - Left out: removing a reader, equal wishes, value, rebind, and the    *)
(*   first full read of a new cursor. A look before the reader is filled  *)
(*   stands for other readers and checks nothing.                         *)
(* Checked with Late: NumberStoreReaders.cfg (two domains, moves: no      *)
(* error, 6,170,572 distinct states, 5 min), NumberStoreReadersShared.cfg *)
(* (an actor too large for a group: no error, 2,297,908 distinct states,  *)
(* 1 min 15 s).                                                           *)
(***************************************************************************)
EXTENDS Integers, Sequences, FiniteSets, TLC

CONSTANTS
    Stores,     \* one or two domains
    Sizes,      \* Sizes[a]: most components of actor a. Component 1 is the root, the others are its children.
    Group,      \* places of a group, and the longest run
    Groups,     \* groups of a page
    MaxLag,     \* most advances between two looks of the reader
    KeepOld,    \* TRUE: free places and pages keep their old values, as in the code. FALSE: fewer states.
    MaxPages,   \* bound of the arrays, asserted
    Bug,        \* "none" or the name of a mutation
    Late,       \* TRUE: components have kinds and a reader registers while they are created
    KindOf,     \* KindOf[k]: kind of component k of every actor, 1 or 2
    Wish        \* kinds the late reader wants

Actors == 1..Len(Sizes)
TwoAndOne == <<2, 1>>
OneAndOne == <<1, 1>>
RootApart == <<1, 2, 2>>                            \* the root has one kind, the children the other
ThreeAndOne == <<3, 1>>
Same == Permutations(Stores)
Other(s) == CHOOSE t \in Stores : t # s
Pages == 1..MaxPages
Lengths == 1..Group
Places == 1..(Group * Groups)
GroupOf(i) == (i - 1) \div Group + 1
PlacesOf(g) == {i \in Places : GroupOf(i) = g}
Nobody == <<0, 0>>
Nowhere == <<0, 0, 0>>
Components == {<<a, k>> : a \in Actors, k \in 1..3}
Kind(c) == IF Late THEN KindOf[c[2]] ELSE 0          \* 0: no kinds

Min(S) == CHOOSE x \in S : \A y \in S : x <= y
Max(S) == CHOOSE x \in S : \A y \in S : x >= y

RECURSIVE Ordered(_)
Ordered(S) == IF S = {} THEN << >> ELSE <<Min(S)>> \o Ordered(S \ {Min(S)})

(*--algorithm NumberStore
variables
    now = 1,
    changed = {},                                   \* ghost: set since the reader looked
    where = [c \in Components |-> Nowhere],         \* HierarchyComponent::_numbers
    count = [s \in Stores |-> 0],                   \* _pages.size()
    spare = [s \in Stores |-> 0],
    first = [s \in Stores |-> [n \in Lengths |-> 1]],  \* _firstFree
    live = [s \in Stores |-> [p \in Pages |-> {}]],
    shared = [s \in Stores |-> [p \in Pages |-> {}]],
    last = [s \in Stores |-> [p \in Pages |-> {}]],
    newest = [s \in Stores |-> [p \in Pages |-> 0]],
    newestIn = [s \in Stores |-> [p \in Pages |-> [g \in 1..Groups |-> 0]]],
    number = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]],
    parent = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]],
    component = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> Nobody]]],
    held = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]],  \* kind behind components[i], 0 without one
    wanted = [s \in Stores |-> [p \in Pages |-> {}]],   \* _masks[reader][page].transform
    registered = FALSE,                             \* the reader is in the reader table
    finished = FALSE,                               \* and every store is filled
    masked = [s \in Stores |-> FALSE],              \* the reader's bit in _masked
    todo = {}, filling = "none", atPage = 1, upTo = 0;  \* Registry::addChangeReader, NumberStore::fill

define
    Starts(s, p, n) == {i \in Places : i + n - 1 <= GroupOf(i) * Group /\ (i..(i + n - 1)) \cap live[s][p] = {}}
    Fitting(s, n) == {p \in first[s][n]..count[s] : Starts(s, p, n) # {}}
    \* End of the run that holds place i.
    EndOf(s, p, i) == Min({l \in last[s][p] : l >= i})

    \* collect() for one page: places whose component or, inside the run, a parent changed.
    IsNew(s, p, i) == i \in live[s][p] /\ number[s][p][i] > 0
    RECURSIVE Reached(_, _, _)
    Reached(s, p, i) ==
        \/ IsNew(s, p, i)
        \/ /\ \E f \in PlacesOf(GroupOf(i)) : f < i /\ IsNew(s, p, f) /\ (f..(i - 1)) \cap last[s][p] = {}
           /\ parent[s][p][i] > 0
           /\ parent[s][p][i] < i
           /\ Reached(s, p, i - parent[s][p][i])
    \* Shared places pass the mask: the walk over their actor drops what is unwanted.
    Mask(s, p, i) == ~Late \/ i \in wanted[s][p] \/ i \in shared[s][p]
    Hits == {<<s, p, i>> \in Stores \X Pages \X Places :
                p <= count[s] /\ newest[s][p] > 0 /\ newestIn[s][p][GroupOf(i)] > 0 /\ Reached(s, p, i)
                /\ Mask(s, p, i)}
    NewAt(c) == where[c] # Nowhere /\ IsNew(where[c][1], where[c][2], where[c][3])
    \* With Late a shared hit is not reported itself, and the first changed component starts the walk (leadsChange).
    Direct(h) == ~Late \/ h[3] \notin shared[h[1]][h[2]]
    Leads(c) == IF Late THEN c[2] = Min({k \in 1..3 : NewAt(<<c[1], k>>)}) ELSE c[2] = 1
    \* visitChanged
    Walked(c) == where[c] # Nowhere /\
        (~Late \/ /\ NewAt(c) \/ NewAt(<<c[1], 1>>)
                  /\ where[c][3] \in wanted[where[c][1]][where[c][2]])
    \* The visit follows the parents itself for a component in no run.
    Visited == {component[h[1]][h[2]][h[3]] : h \in {g \in Hits : Direct(g)}}
        \cup UNION {IF h[3] \in shared[h[1]][h[2]] /\ Leads(component[h[1]][h[2]][h[3]])
                    THEN {c \in Components : c[1] = component[h[1]][h[2]][h[3]][1] /\ Walked(c)}
                    ELSE {} : h \in Hits}
    Expected == {c \in Components : /\ where[c] # Nowhere
                                    /\ c \in changed \/ <<c[1], 1>> \in changed
                                    /\ ~Late \/ Kind(c) \in Wish}
end define;

fair process Actor \in Actors
variables
    store \in Stores, members = {}, target = Nobody, read = 0,
    list = << >>,                                   \* components to place, parents first
    carried = [k \in 1..3 |-> 0],                   \* their numbers
    gone = {}, batch = Nowhere, bits = {},          \* releaseAll()
    after = "Idle", asShared = FALSE, from = Nowhere, fresh = 0;
begin
Idle:
    either \* a setter
        with k \in members do
            target := <<self, k>>;
            changed := changed \cup {<<self, k>>};
        end with;
        goto Load;
    or \* create
        await members = {};
        with rest \in SUBSET (2..Sizes[self]) do
            members := rest \cup {1};
            list := Ordered(rest \cup {1});
        end with;
        carried := [k \in 1..3 |-> 0];
        goto Place;
    or \* append()
        with k \in (1..Sizes[self]) \ members do
            await 1 \in members;
            members := members \cup {k};
            fresh := k;
        end with;
        goto AddOne;
    or \* release() of a branch: a child, or everything
        with left \in {members \ {k} : k \in members \ {1}} \cup {{}} do
            await members # {};
            gone := members \ left;
            changed := changed \ {<<self, k>> : k \in members \ left};
            members := left;
        end with;
        after := "Repair";
        goto Clear;
    or \* move to the other domain
        await members # {} /\ Cardinality(Stores) > 1;
        store := Other(store);
        if Cardinality(members) > 1
            /\ where[<<self, 1>>][3] \notin shared[where[<<self, 1>>][1]][where[<<self, 1>>][2]] then
            from := where[<<self, 1>>];
            assert EndOf(from[1], from[2], from[3]) - from[3] + 1 = Cardinality(members);
            goto MoveRun;
        else
            goto Again;
        end if;
    end either;

\* HierarchyComponent: the page's number, the group's number, then the number itself.
Load:
    if newest[where[target][1]][where[target][2]] < now then
        read := newest[where[target][1]][where[target][2]];
    else
        goto LoadGroup;
    end if;
Raise:
    if newest[where[target][1]][where[target][2]] = read then
        newest[where[target][1]][where[target][2]] := now;
        read := 0;
    else
        goto Load;
    end if;
LoadGroup:
    if newestIn[where[target][1]][where[target][2]][GroupOf(where[target][3])] = now \/ Bug = "SetterLeavesGroup" then
        goto Store;
    end if;
RaiseGroup:
    newestIn[where[target][1]][where[target][2]][GroupOf(where[target][3])] := now;
Store:
    number[where[target][1]][where[target][2]][where[target][3]] := now;
    target := Nobody;
    goto Idle;

AddOne:
    with r = where[<<self, 1>>] do
        if r[3] \in shared[r[1]][r[2]] then
            list := <<fresh>>; carried := [k \in 1..3 |-> 0];
            asShared := TRUE;
            goto Place;
        elsif Cardinality(members) <= Group
            /\ EndOf(r[1], r[2], r[3]) % Group # 0
            /\ (EndOf(r[1], r[2], r[3]) + 1) \notin live[r[1]][r[2]] then
            \* extend()
            with e = EndOf(r[1], r[2], r[3]) do
                live[r[1]][r[2]] := @ \cup {e + 1};
                shared[r[1]][r[2]] := @ \ {e + 1};
                last[r[1]][r[2]] := (@ \ {e}) \cup {e + 1};
                newest[r[1]][r[2]] := Max({@, now});
                if Bug # "ExtendLeavesGroup" then
                    newestIn[r[1]][r[2]][GroupOf(e + 1)] := now;
                end if;
                parent[r[1]][r[2]][e + 1] := e + 1 - r[3];
                number[r[1]][r[2]][e + 1] := 0;
                component[r[1]][r[2]][e + 1] := <<self, fresh>>;
                held[r[1]][r[2]][e + 1] := Kind(<<self, fresh>>);
                wanted[r[1]][r[2]] := @ \cup (IF registered /\ Kind(<<self, fresh>>) \in Wish THEN {e + 1} ELSE {});
                masked[r[1]] := @ \/ (registered /\ Kind(<<self, fresh>>) \in Wish);
                where[<<self, fresh>>] := <<r[1], r[2], e + 1>>;
            end with;
            fresh := 0;
            goto Idle;
        else
            goto Again;
        end if;
    end with;
\* moveRun()
MoveRun:
    if Fitting(store, Cardinality(members)) # {} \/ spare[store] > 0 then
        with n = Cardinality(members),
             grown = Fitting(store, n) = {},
             p = IF grown THEN count[store] + 1 ELSE Min(Fitting(store, n)),
             b = IF grown THEN 1 ELSE Min(Starts(store, p, n)),
             old = [i \in 0..(n - 1) |-> component[from[1]][from[2]][from[3] + i]] do
            assert p <= MaxPages;
            if grown then
                count[store] := p;
                spare[store] := spare[store] - 1;
            end if;
            first[store][n] := p;
            live[store][p] := @ \cup (b..(b + n - 1));
            shared[store][p] := @ \ (b..(b + n - 1));
            last[store][p] := (@ \ (b..(b + n - 1))) \cup {b + n - 1};
            newest[store][p] := Max({@, now});
            if Bug # "MoveLeavesGroup" then
                newestIn[store][p][GroupOf(b)] := now;
            end if;
            number[store][p] := [i \in Places |->
                IF i \in b..(b + n - 1) THEN number[from[1]][from[2]][from[3] + i - b] ELSE @[i]];
            parent[store][p] := [i \in Places |->
                IF i \in b..(b + n - 1) THEN parent[from[1]][from[2]][from[3] + i - b] ELSE @[i]];
            component := [component EXCEPT
                ![store][p] = [i \in Places |-> IF i \in b..(b + n - 1) THEN old[i - b] ELSE @[i]],
                ![from[1]][from[2]] = [i \in Places |-> IF i \in from[3]..(from[3] + n - 1) THEN Nobody ELSE @[i]]];
            held[store][p] := [i \in Places |->
                IF i \in b..(b + n - 1) THEN held[from[1]][from[2]][from[3] + i - b] ELSE @[i]];
            wanted[store][p] := @ \cup
                {i \in b..(b + n - 1) : registered /\ held[from[1]][from[2]][from[3] + i - b] \in Wish};
            masked[store] := @ \/ (registered /\ \E i \in 0..(n - 1) : held[from[1]][from[2]][from[3] + i] \in Wish);
            where := [c \in Components |->
                IF \E i \in 0..(n - 1) : old[i] = c
                THEN <<store, p, b + (CHOOSE i \in 0..(n - 1) : old[i] = c)>>
                ELSE where[c]];
            batch := from;
            bits := from[3]..(from[3] + n - 1);
            from := Nowhere;
        end with;
        after := "Idle";
        goto Vacate;
    else
        first[store][Cardinality(members)] := count[store] + 1;
        after := "MoveRun";
        goto Allocate;
    end if;
\* releaseAll(): one group at a time, first the pointers, then the places.
Clear:
    if gone = {} then
        if after = "Repair" then after := "Idle"; goto Repair; else after := "Idle"; goto Place; end if;
    else
        with w = where[<<self, Min(gone)>>],
             part = {k \in gone : where[<<self, k>>][1] = w[1] /\ where[<<self, k>>][2] = w[2]
                                  /\ GroupOf(where[<<self, k>>][3]) = GroupOf(w[3])} do
            batch := w;
            bits := {where[<<self, k>>][3] : k \in part};
            assert \A k \in part : component[w[1]][w[2]][where[<<self, k>>][3]] = <<self, k>>;
            component[w[1]][w[2]] := [i \in Places |->
                IF \E k \in part : where[<<self, k>>][3] = i THEN Nobody ELSE @[i]];
            where := [c \in Components |-> IF c[1] = self /\ c[2] \in part THEN Nowhere ELSE where[c]];
            gone := gone \ part;
        end with;
    end if;
Vacate:
    with s = batch[1], p = batch[2], free = Places \ (live[batch[1]][batch[2]] \ bits),
         lengths = {n \in Lengths : \E i \in Places : /\ i + n - 1 <= GroupOf(i) * Group
                                                      /\ (i..(i + n - 1)) \subseteq free
                                                      /\ (i..(i + n - 1)) \cap bits # {}} do
        live[s][p] := @ \ bits;
        held[s][p] := [i \in Places |-> IF i \in bits THEN 0 ELSE @[i]];
        wanted[s][p] := IF masked[s] THEN @ \ bits ELSE @;
        if ~KeepOld then
            number[s][p] := [i \in Places |-> IF i \in bits THEN 0 ELSE @[i]];
            parent[s][p] := [i \in Places |-> IF i \in bits THEN 0 ELSE @[i]];
            last[s][p] := @ \ bits;
            shared[s][p] := @ \ bits;
            newestIn[s][p] := [g \in 1..Groups |-> IF PlacesOf(g) \cap live[s][p] = {} THEN 0 ELSE @[g]];
            if live[s][p] = {} then
                newest[s][p] := 0;
            end if;
        end if;
        first[s] := [n \in Lengths |-> IF n \in lengths THEN Min({@[n], p}) ELSE @[n]];
    end with;
    batch := Nowhere; bits := {};
    if after = "Idle" then goto Idle; else goto Clear; end if;

\* release(components_, rest_): the run of the components that stay
Repair:
    if members = {} \/ Cardinality(members) > Group then
        goto Idle;
    elsif where[<<self, 1>>][3] \in shared[where[<<self, 1>>][1]][where[<<self, 1>>][2]] then
        \* Only a shared actor that fits into a run again is placed again.
        if Cardinality(members) = Group then goto Again; else goto Idle; end if;
    else
        with w = where[<<self, 1>>], taken = {where[<<self, k>>][3] : k \in members} do
            if Max(taken) - Min(taken) + 1 # Cardinality(members) then
                goto Again;
            else
                last[w[1]][w[2]] := @ \cup {Max(taken)};
                goto Idle;
            end if;
        end with;
    end if;

\* acquire(components_, from_): remember the numbers, release, claim, place
Again:
    carried := [k \in 1..3 |->
        IF k \in members /\ where[<<self, k>>] # Nowhere
        THEN number[where[<<self, k>>][1]][where[<<self, k>>][2]][where[<<self, k>>][3]] ELSE 0];
    list := Ordered(members);
    gone := {k \in members : where[<<self, k>>] # Nowhere};
    fresh := 0;
    after := "Place";
    goto Clear;

Place:
    if list = << >> then
        carried := [k \in 1..3 |-> 0]; asShared := FALSE; fresh := 0;
        goto Idle;
    elsif Fitting(store, Min({Len(list), Group})) # {} \/ spare[store] > 0 then
        asShared := asShared \/ Len(list) > Group;
        with n = Min({Len(list), Group}),
             grown = Fitting(store, n) = {},
             p = IF grown THEN count[store] + 1 ELSE Min(Fitting(store, n)),
             b = IF grown THEN 1 ELSE Min(Starts(store, p, n)),
             run = b..(b + n - 1) do
            assert p <= MaxPages;
            if grown then
                count[store] := p;
                spare[store] := spare[store] - 1;
            end if;
            first[store][n] := p;
            live[store][p] := @ \cup run;
            shared[store][p] := IF asShared THEN @ \cup run ELSE @ \ run;
            last[store][p] := (@ \ run) \cup (IF asShared THEN run ELSE {b + n - 1});
            newest[store][p] := Max({@, now});
            if Bug # "ClaimLeavesGroup" then
                newestIn[store][p][GroupOf(b)] := now;
            end if;
            number[store][p] := [i \in Places |-> IF i \in run THEN carried[list[i - b + 1]] ELSE @[i]];
            component[store][p] := [i \in Places |-> IF i \in run THEN <<self, list[i - b + 1]>> ELSE @[i]];
            held[store][p] := [i \in Places |-> IF i \in run THEN Kind(<<self, list[i - b + 1]>>) ELSE @[i]];
            wanted[store][p] := @ \cup {i \in run : registered /\ Kind(<<self, list[i - b + 1]>>) \in Wish};
            masked[store] := @ \/ (registered /\ \E i \in 1..n : Kind(<<self, list[i]>>) \in Wish);
            \* Shared places of a large actor keep the old distance.
            parent[store][p] := [i \in Places |-> IF i \in run /\ ~(asShared \/ Len(list) > Group) THEN i - b ELSE @[i]];
            where := [c \in Components |->
                IF c[1] = self /\ \E i \in 1..n : list[i] = c[2]
                THEN <<store, p, b - 1 + (CHOOSE i \in 1..n : list[i] = c[2])>> ELSE where[c]];
            list := SubSeq(list, n + 1, Len(list));
        end with;
        goto Place;
    else
        first[store][Min({Len(list), Group})] := count[store] + 1;
        after := "Place";
        goto Allocate;
    end if;
\* claim() without the lock for a new slab, then with it again
Allocate:
    if spare[store] = 0 then
        spare[store] := 1;
    end if;
    if after = "MoveRun" then after := "Idle"; goto MoveRun; else after := "Idle"; goto Place; end if;
end process;

process Frame = 0
begin
Advance:
    await \A a \in Actors : pc[a] = "Idle";
    either \* the reader looks
        if ~Late \/ finished then
            assert Visited = Expected;
        end if;
        now := 1;
        changed := {};
        number := [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]];
        newest := [s \in Stores |-> [p \in Pages |-> 0]];
        newestIn := [s \in Stores |-> [p \in Pages |-> [g \in 1..Groups |-> 0]]];
    or \* the reader comes later
        await now <= MaxLag;
        now := now + 1;
    end either;
    goto Advance;
end process;

\* Registry::addChangeReader, domain by domain and page by page
fair process Register = 9
begin
Enter:
    await Late;
    registered := TRUE;
    todo := Stores;
PickStore:
    if todo = {} then
        finished := TRUE;
        filling := "none";
        atPage := 1;
        upTo := 0;
        goto Done;
    else
        with s \in todo do
            filling := s;
            todo := todo \ {s};
            \* fill(), first section: masks.assign
            wanted[s] := [p \in Pages |-> {}];
            masked[s] := TRUE;
            upTo := count[s];
        end with;
        atPage := 1;
    end if;
FillPage:
    if atPage <= upTo then
        wanted[filling][atPage] := @ \cup {i \in live[filling][atPage] : held[filling][atPage][i] \in Wish};
        atPage := atPage + 1;
        goto FillPage;
    else
        goto PickStore;
    end if;
end process;
end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES now, changed, where, count, spare, first, live, shared, last, 
          newest, newestIn, number, parent, component, held, wanted, 
          registered, finished, masked, todo, filling, atPage, upTo, pc

(* define statement *)
Starts(s, p, n) == {i \in Places : i + n - 1 <= GroupOf(i) * Group /\ (i..(i + n - 1)) \cap live[s][p] = {}}
Fitting(s, n) == {p \in first[s][n]..count[s] : Starts(s, p, n) # {}}

EndOf(s, p, i) == Min({l \in last[s][p] : l >= i})


IsNew(s, p, i) == i \in live[s][p] /\ number[s][p][i] > 0
RECURSIVE Reached(_, _, _)
Reached(s, p, i) ==
    \/ IsNew(s, p, i)
    \/ /\ \E f \in PlacesOf(GroupOf(i)) : f < i /\ IsNew(s, p, f) /\ (f..(i - 1)) \cap last[s][p] = {}
       /\ parent[s][p][i] > 0
       /\ parent[s][p][i] < i
       /\ Reached(s, p, i - parent[s][p][i])

Mask(s, p, i) == ~Late \/ i \in wanted[s][p] \/ i \in shared[s][p]
Hits == {<<s, p, i>> \in Stores \X Pages \X Places :
            p <= count[s] /\ newest[s][p] > 0 /\ newestIn[s][p][GroupOf(i)] > 0 /\ Reached(s, p, i)
            /\ Mask(s, p, i)}
NewAt(c) == where[c] # Nowhere /\ IsNew(where[c][1], where[c][2], where[c][3])

Direct(h) == ~Late \/ h[3] \notin shared[h[1]][h[2]]
Leads(c) == IF Late THEN c[2] = Min({k \in 1..3 : NewAt(<<c[1], k>>)}) ELSE c[2] = 1

Walked(c) == where[c] # Nowhere /\
    (~Late \/ /\ NewAt(c) \/ NewAt(<<c[1], 1>>)
              /\ where[c][3] \in wanted[where[c][1]][where[c][2]])

Visited == {component[h[1]][h[2]][h[3]] : h \in {g \in Hits : Direct(g)}}
    \cup UNION {IF h[3] \in shared[h[1]][h[2]] /\ Leads(component[h[1]][h[2]][h[3]])
                THEN {c \in Components : c[1] = component[h[1]][h[2]][h[3]][1] /\ Walked(c)}
                ELSE {} : h \in Hits}
Expected == {c \in Components : /\ where[c] # Nowhere
                                /\ c \in changed \/ <<c[1], 1>> \in changed
                                /\ ~Late \/ Kind(c) \in Wish}

VARIABLES store, members, target, read, list, carried, gone, batch, bits, 
          after, asShared, from, fresh

vars == << now, changed, where, count, spare, first, live, shared, last, 
           newest, newestIn, number, parent, component, held, wanted, 
           registered, finished, masked, todo, filling, atPage, upTo, pc, 
           store, members, target, read, list, carried, gone, batch, bits, 
           after, asShared, from, fresh >>

ProcSet == (Actors) \cup {0} \cup {9}

Init == (* Global variables *)
        /\ now = 1
        /\ changed = {}
        /\ where = [c \in Components |-> Nowhere]
        /\ count = [s \in Stores |-> 0]
        /\ spare = [s \in Stores |-> 0]
        /\ first = [s \in Stores |-> [n \in Lengths |-> 1]]
        /\ live = [s \in Stores |-> [p \in Pages |-> {}]]
        /\ shared = [s \in Stores |-> [p \in Pages |-> {}]]
        /\ last = [s \in Stores |-> [p \in Pages |-> {}]]
        /\ newest = [s \in Stores |-> [p \in Pages |-> 0]]
        /\ newestIn = [s \in Stores |-> [p \in Pages |-> [g \in 1..Groups |-> 0]]]
        /\ number = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]]
        /\ parent = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]]
        /\ component = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> Nobody]]]
        /\ held = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]]
        /\ wanted = [s \in Stores |-> [p \in Pages |-> {}]]
        /\ registered = FALSE
        /\ finished = FALSE
        /\ masked = [s \in Stores |-> FALSE]
        /\ todo = {}
        /\ filling = "none"
        /\ atPage = 1
        /\ upTo = 0
        (* Process Actor *)
        /\ store \in [Actors -> Stores]
        /\ members = [self \in Actors |-> {}]
        /\ target = [self \in Actors |-> Nobody]
        /\ read = [self \in Actors |-> 0]
        /\ list = [self \in Actors |-> << >>]
        /\ carried = [self \in Actors |-> [k \in 1..3 |-> 0]]
        /\ gone = [self \in Actors |-> {}]
        /\ batch = [self \in Actors |-> Nowhere]
        /\ bits = [self \in Actors |-> {}]
        /\ after = [self \in Actors |-> "Idle"]
        /\ asShared = [self \in Actors |-> FALSE]
        /\ from = [self \in Actors |-> Nowhere]
        /\ fresh = [self \in Actors |-> 0]
        /\ pc = [self \in ProcSet |-> CASE self \in Actors -> "Idle"
                                        [] self = 0 -> "Advance"
                                        [] self = 9 -> "Enter"]

Idle(self) == /\ pc[self] = "Idle"
              /\ \/ /\ \E k \in members[self]:
                         /\ target' = [target EXCEPT ![self] = <<self, k>>]
                         /\ changed' = (changed \cup {<<self, k>>})
                    /\ pc' = [pc EXCEPT ![self] = "Load"]
                    /\ UNCHANGED <<store, members, list, carried, gone, after, from, fresh>>
                 \/ /\ members[self] = {}
                    /\ \E rest \in SUBSET (2..Sizes[self]):
                         /\ members' = [members EXCEPT ![self] = rest \cup {1}]
                         /\ list' = [list EXCEPT ![self] = Ordered(rest \cup {1})]
                    /\ carried' = [carried EXCEPT ![self] = [k \in 1..3 |-> 0]]
                    /\ pc' = [pc EXCEPT ![self] = "Place"]
                    /\ UNCHANGED <<changed, store, target, gone, after, from, fresh>>
                 \/ /\ \E k \in (1..Sizes[self]) \ members[self]:
                         /\ 1 \in members[self]
                         /\ members' = [members EXCEPT ![self] = members[self] \cup {k}]
                         /\ fresh' = [fresh EXCEPT ![self] = k]
                    /\ pc' = [pc EXCEPT ![self] = "AddOne"]
                    /\ UNCHANGED <<changed, store, target, list, carried, gone, after, from>>
                 \/ /\ \E left \in {members[self] \ {k} : k \in members[self] \ {1}} \cup {{}}:
                         /\ members[self] # {}
                         /\ gone' = [gone EXCEPT ![self] = members[self] \ left]
                         /\ changed' = changed \ {<<self, k>> : k \in members[self] \ left}
                         /\ members' = [members EXCEPT ![self] = left]
                    /\ after' = [after EXCEPT ![self] = "Repair"]
                    /\ pc' = [pc EXCEPT ![self] = "Clear"]
                    /\ UNCHANGED <<store, target, list, carried, from, fresh>>
                 \/ /\ members[self] # {} /\ Cardinality(Stores) > 1
                    /\ store' = [store EXCEPT ![self] = Other(store[self])]
                    /\ IF Cardinality(members[self]) > 1
                           /\ where[<<self, 1>>][3] \notin shared[where[<<self, 1>>][1]][where[<<self, 1>>][2]]
                          THEN /\ from' = [from EXCEPT ![self] = where[<<self, 1>>]]
                               /\ Assert(EndOf(from'[self][1], from'[self][2], from'[self][3]) - from'[self][3] + 1 = Cardinality(members[self]), 
                                         "Failure of assertion at line 204, column 13.")
                               /\ pc' = [pc EXCEPT ![self] = "MoveRun"]
                          ELSE /\ pc' = [pc EXCEPT ![self] = "Again"]
                               /\ from' = from
                    /\ UNCHANGED <<changed, members, target, list, carried, gone, after, fresh>>
              /\ UNCHANGED << now, where, count, spare, first, live, shared, 
                              last, newest, newestIn, number, parent, 
                              component, held, wanted, registered, finished, 
                              masked, todo, filling, atPage, upTo, read, batch, 
                              bits, asShared >>

Load(self) == /\ pc[self] = "Load"
              /\ IF newest[where[target[self]][1]][where[target[self]][2]] < now
                    THEN /\ read' = [read EXCEPT ![self] = newest[where[target[self]][1]][where[target[self]][2]]]
                         /\ pc' = [pc EXCEPT ![self] = "Raise"]
                    ELSE /\ pc' = [pc EXCEPT ![self] = "LoadGroup"]
                         /\ read' = read
              /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                              shared, last, newest, newestIn, number, parent, 
                              component, held, wanted, registered, finished, 
                              masked, todo, filling, atPage, upTo, store, 
                              members, target, list, carried, gone, batch, 
                              bits, after, asShared, from, fresh >>

Raise(self) == /\ pc[self] = "Raise"
               /\ IF newest[where[target[self]][1]][where[target[self]][2]] = read[self]
                     THEN /\ newest' = [newest EXCEPT ![where[target[self]][1]][where[target[self]][2]] = now]
                          /\ read' = [read EXCEPT ![self] = 0]
                          /\ pc' = [pc EXCEPT ![self] = "LoadGroup"]
                     ELSE /\ pc' = [pc EXCEPT ![self] = "Load"]
                          /\ UNCHANGED << newest, read >>
               /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                               shared, last, newestIn, number, parent, 
                               component, held, wanted, registered, finished, 
                               masked, todo, filling, atPage, upTo, store, 
                               members, target, list, carried, gone, batch, 
                               bits, after, asShared, from, fresh >>

LoadGroup(self) == /\ pc[self] = "LoadGroup"
                   /\ IF newestIn[where[target[self]][1]][where[target[self]][2]][GroupOf(where[target[self]][3])] = now \/ Bug = "SetterLeavesGroup"
                         THEN /\ pc' = [pc EXCEPT ![self] = "Store"]
                         ELSE /\ pc' = [pc EXCEPT ![self] = "RaiseGroup"]
                   /\ UNCHANGED << now, changed, where, count, spare, first, 
                                   live, shared, last, newest, newestIn, 
                                   number, parent, component, held, wanted, 
                                   registered, finished, masked, todo, filling, 
                                   atPage, upTo, store, members, target, read, 
                                   list, carried, gone, batch, bits, after, 
                                   asShared, from, fresh >>

RaiseGroup(self) == /\ pc[self] = "RaiseGroup"
                    /\ newestIn' = [newestIn EXCEPT ![where[target[self]][1]][where[target[self]][2]][GroupOf(where[target[self]][3])] = now]
                    /\ pc' = [pc EXCEPT ![self] = "Store"]
                    /\ UNCHANGED << now, changed, where, count, spare, first, 
                                    live, shared, last, newest, number, parent, 
                                    component, held, wanted, registered, 
                                    finished, masked, todo, filling, atPage, 
                                    upTo, store, members, target, read, list, 
                                    carried, gone, batch, bits, after, 
                                    asShared, from, fresh >>

Store(self) == /\ pc[self] = "Store"
               /\ number' = [number EXCEPT ![where[target[self]][1]][where[target[self]][2]][where[target[self]][3]] = now]
               /\ target' = [target EXCEPT ![self] = Nobody]
               /\ pc' = [pc EXCEPT ![self] = "Idle"]
               /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                               shared, last, newest, newestIn, parent, 
                               component, held, wanted, registered, finished, 
                               masked, todo, filling, atPage, upTo, store, 
                               members, read, list, carried, gone, batch, bits, 
                               after, asShared, from, fresh >>

AddOne(self) == /\ pc[self] = "AddOne"
                /\ LET r == where[<<self, 1>>] IN
                     IF r[3] \in shared[r[1]][r[2]]
                        THEN /\ list' = [list EXCEPT ![self] = <<fresh[self]>>]
                             /\ carried' = [carried EXCEPT ![self] = [k \in 1..3 |-> 0]]
                             /\ asShared' = [asShared EXCEPT ![self] = TRUE]
                             /\ pc' = [pc EXCEPT ![self] = "Place"]
                             /\ UNCHANGED << where, live, shared, last, newest, 
                                             newestIn, number, parent, 
                                             component, held, wanted, masked, 
                                             fresh >>
                        ELSE /\ IF   Cardinality(members[self]) <= Group
                                   /\ EndOf(r[1], r[2], r[3]) % Group # 0
                                   /\ (EndOf(r[1], r[2], r[3]) + 1) \notin live[r[1]][r[2]]
                                   THEN /\ LET e == EndOf(r[1], r[2], r[3]) IN
                                             /\ live' = [live EXCEPT ![r[1]][r[2]] = @ \cup {e + 1}]
                                             /\ shared' = [shared EXCEPT ![r[1]][r[2]] = @ \ {e + 1}]
                                             /\ last' = [last EXCEPT ![r[1]][r[2]] = (@ \ {e}) \cup {e + 1}]
                                             /\ newest' = [newest EXCEPT ![r[1]][r[2]] = Max({@, now})]
                                             /\ IF Bug # "ExtendLeavesGroup"
                                                   THEN /\ newestIn' = [newestIn EXCEPT ![r[1]][r[2]][GroupOf(e + 1)] = now]
                                                   ELSE /\ TRUE
                                                        /\ UNCHANGED newestIn
                                             /\ parent' = [parent EXCEPT ![r[1]][r[2]][e + 1] = e + 1 - r[3]]
                                             /\ number' = [number EXCEPT ![r[1]][r[2]][e + 1] = 0]
                                             /\ component' = [component EXCEPT ![r[1]][r[2]][e + 1] = <<self, fresh[self]>>]
                                             /\ held' = [held EXCEPT ![r[1]][r[2]][e + 1] = Kind(<<self, fresh[self]>>)]
                                             /\ wanted' = [wanted EXCEPT ![r[1]][r[2]] = @ \cup (IF registered /\ Kind(<<self, fresh[self]>>) \in Wish THEN {e + 1} ELSE {})]
                                             /\ masked' = [masked EXCEPT ![r[1]] = @ \/ (registered /\ Kind(<<self, fresh[self]>>) \in Wish)]
                                             /\ where' = [where EXCEPT ![<<self, fresh[self]>>] = <<r[1], r[2], e + 1>>]
                                        /\ fresh' = [fresh EXCEPT ![self] = 0]
                                        /\ pc' = [pc EXCEPT ![self] = "Idle"]
                                   ELSE /\ pc' = [pc EXCEPT ![self] = "Again"]
                                        /\ UNCHANGED << where, live, shared, 
                                                        last, newest, newestIn, 
                                                        number, parent, 
                                                        component, held, 
                                                        wanted, masked, fresh >>
                             /\ UNCHANGED << list, carried, asShared >>
                /\ UNCHANGED << now, changed, count, spare, first, registered, 
                                finished, todo, filling, atPage, upTo, store, 
                                members, target, read, gone, batch, bits, 
                                after, from >>

MoveRun(self) == /\ pc[self] = "MoveRun"
                 /\ IF Fitting(store[self], Cardinality(members[self])) # {} \/ spare[store[self]] > 0
                       THEN /\ LET n == Cardinality(members[self]) IN
                                 LET grown == Fitting(store[self], n) = {} IN
                                   LET p == IF grown THEN count[store[self]] + 1 ELSE Min(Fitting(store[self], n)) IN
                                     LET b == IF grown THEN 1 ELSE Min(Starts(store[self], p, n)) IN
                                       LET old == [i \in 0..(n - 1) |-> component[from[self][1]][from[self][2]][from[self][3] + i]] IN
                                         /\ Assert(p <= MaxPages, 
                                                   "Failure of assertion at line 276, column 13.")
                                         /\ IF grown
                                               THEN /\ count' = [count EXCEPT ![store[self]] = p]
                                                    /\ spare' = [spare EXCEPT ![store[self]] = spare[store[self]] - 1]
                                               ELSE /\ TRUE
                                                    /\ UNCHANGED << count, 
                                                                    spare >>
                                         /\ first' = [first EXCEPT ![store[self]][n] = p]
                                         /\ live' = [live EXCEPT ![store[self]][p] = @ \cup (b..(b + n - 1))]
                                         /\ shared' = [shared EXCEPT ![store[self]][p] = @ \ (b..(b + n - 1))]
                                         /\ last' = [last EXCEPT ![store[self]][p] = (@ \ (b..(b + n - 1))) \cup {b + n - 1}]
                                         /\ newest' = [newest EXCEPT ![store[self]][p] = Max({@, now})]
                                         /\ IF Bug # "MoveLeavesGroup"
                                               THEN /\ newestIn' = [newestIn EXCEPT ![store[self]][p][GroupOf(b)] = now]
                                               ELSE /\ TRUE
                                                    /\ UNCHANGED newestIn
                                         /\ number' = [number EXCEPT ![store[self]][p] =                 [i \in Places |->
                                                                                         IF i \in b..(b + n - 1) THEN number[from[self][1]][from[self][2]][from[self][3] + i - b] ELSE @[i]]]
                                         /\ parent' = [parent EXCEPT ![store[self]][p] =                 [i \in Places |->
                                                                                         IF i \in b..(b + n - 1) THEN parent[from[self][1]][from[self][2]][from[self][3] + i - b] ELSE @[i]]]
                                         /\ component' =          [component EXCEPT
                                                         ![store[self]][p] = [i \in Places |-> IF i \in b..(b + n - 1) THEN old[i - b] ELSE @[i]],
                                                         ![from[self][1]][from[self][2]] = [i \in Places |-> IF i \in from[self][3]..(from[self][3] + n - 1) THEN Nobody ELSE @[i]]]
                                         /\ held' = [held EXCEPT ![store[self]][p] =               [i \in Places |->
                                                                                     IF i \in b..(b + n - 1) THEN held[from[self][1]][from[self][2]][from[self][3] + i - b] ELSE @[i]]]
                                         /\ wanted' = [wanted EXCEPT ![store[self]][p] =                 @ \cup
                                                                                         {i \in b..(b + n - 1) : registered /\ held'[from[self][1]][from[self][2]][from[self][3] + i - b] \in Wish}]
                                         /\ masked' = [masked EXCEPT ![store[self]] = @ \/ (registered /\ \E i \in 0..(n - 1) : held'[from[self][1]][from[self][2]][from[self][3] + i] \in Wish)]
                                         /\ where' =      [c \in Components |->
                                                     IF \E i \in 0..(n - 1) : old[i] = c
                                                     THEN <<store[self], p, b + (CHOOSE i \in 0..(n - 1) : old[i] = c)>>
                                                     ELSE where[c]]
                                         /\ batch' = [batch EXCEPT ![self] = from[self]]
                                         /\ bits' = [bits EXCEPT ![self] = from[self][3]..(from[self][3] + n - 1)]
                                         /\ from' = [from EXCEPT ![self] = Nowhere]
                            /\ after' = [after EXCEPT ![self] = "Idle"]
                            /\ pc' = [pc EXCEPT ![self] = "Vacate"]
                       ELSE /\ first' = [first EXCEPT ![store[self]][Cardinality(members[self])] = count[store[self]] + 1]
                            /\ after' = [after EXCEPT ![self] = "MoveRun"]
                            /\ pc' = [pc EXCEPT ![self] = "Allocate"]
                            /\ UNCHANGED << where, count, spare, live, shared, 
                                            last, newest, newestIn, number, 
                                            parent, component, held, wanted, 
                                            masked, batch, bits, from >>
                 /\ UNCHANGED << now, changed, registered, finished, todo, 
                                 filling, atPage, upTo, store, members, target, 
                                 read, list, carried, gone, asShared, fresh >>

Clear(self) == /\ pc[self] = "Clear"
               /\ IF gone[self] = {}
                     THEN /\ IF after[self] = "Repair"
                                THEN /\ after' = [after EXCEPT ![self] = "Idle"]
                                     /\ pc' = [pc EXCEPT ![self] = "Repair"]
                                ELSE /\ after' = [after EXCEPT ![self] = "Idle"]
                                     /\ pc' = [pc EXCEPT ![self] = "Place"]
                          /\ UNCHANGED << where, component, gone, batch, bits >>
                     ELSE /\ LET w == where[<<self, Min(gone[self])>>] IN
                               LET part == {k \in gone[self] : where[<<self, k>>][1] = w[1] /\ where[<<self, k>>][2] = w[2]
                                                               /\ GroupOf(where[<<self, k>>][3]) = GroupOf(w[3])} IN
                                 /\ batch' = [batch EXCEPT ![self] = w]
                                 /\ bits' = [bits EXCEPT ![self] = {where[<<self, k>>][3] : k \in part}]
                                 /\ Assert(\A k \in part : component[w[1]][w[2]][where[<<self, k>>][3]] = <<self, k>>, 
                                           "Failure of assertion at line 326, column 13.")
                                 /\ component' = [component EXCEPT ![w[1]][w[2]] =                      [i \in Places |->
                                                                                   IF \E k \in part : where[<<self, k>>][3] = i THEN Nobody ELSE @[i]]]
                                 /\ where' = [c \in Components |-> IF c[1] = self /\ c[2] \in part THEN Nowhere ELSE where[c]]
                                 /\ gone' = [gone EXCEPT ![self] = gone[self] \ part]
                          /\ pc' = [pc EXCEPT ![self] = "Vacate"]
                          /\ after' = after
               /\ UNCHANGED << now, changed, count, spare, first, live, shared, 
                               last, newest, newestIn, number, parent, held, 
                               wanted, registered, finished, masked, todo, 
                               filling, atPage, upTo, store, members, target, 
                               read, list, carried, asShared, from, fresh >>

Vacate(self) == /\ pc[self] = "Vacate"
                /\ LET s == batch[self][1] IN
                     LET p == batch[self][2] IN
                       LET free == Places \ (live[batch[self][1]][batch[self][2]] \ bits[self]) IN
                         LET lengths == {n \in Lengths : \E i \in Places : /\ i + n - 1 <= GroupOf(i) * Group
                                                                           /\ (i..(i + n - 1)) \subseteq free
                                                                           /\ (i..(i + n - 1)) \cap bits[self] # {}} IN
                           /\ live' = [live EXCEPT ![s][p] = @ \ bits[self]]
                           /\ held' = [held EXCEPT ![s][p] = [i \in Places |-> IF i \in bits[self] THEN 0 ELSE @[i]]]
                           /\ wanted' = [wanted EXCEPT ![s][p] = IF masked[s] THEN @ \ bits[self] ELSE @]
                           /\ IF ~KeepOld
                                 THEN /\ number' = [number EXCEPT ![s][p] = [i \in Places |-> IF i \in bits[self] THEN 0 ELSE @[i]]]
                                      /\ parent' = [parent EXCEPT ![s][p] = [i \in Places |-> IF i \in bits[self] THEN 0 ELSE @[i]]]
                                      /\ last' = [last EXCEPT ![s][p] = @ \ bits[self]]
                                      /\ shared' = [shared EXCEPT ![s][p] = @ \ bits[self]]
                                      /\ newestIn' = [newestIn EXCEPT ![s][p] = [g \in 1..Groups |-> IF PlacesOf(g) \cap live'[s][p] = {} THEN 0 ELSE @[g]]]
                                      /\ IF live'[s][p] = {}
                                            THEN /\ newest' = [newest EXCEPT ![s][p] = 0]
                                            ELSE /\ TRUE
                                                 /\ UNCHANGED newest
                                 ELSE /\ TRUE
                                      /\ UNCHANGED << shared, last, newest, 
                                                      newestIn, number, parent >>
                           /\ first' = [first EXCEPT ![s] = [n \in Lengths |-> IF n \in lengths THEN Min({@[n], p}) ELSE @[n]]]
                /\ batch' = [batch EXCEPT ![self] = Nowhere]
                /\ bits' = [bits EXCEPT ![self] = {}]
                /\ IF after[self] = "Idle"
                      THEN /\ pc' = [pc EXCEPT ![self] = "Idle"]
                      ELSE /\ pc' = [pc EXCEPT ![self] = "Clear"]
                /\ UNCHANGED << now, changed, where, count, spare, component, 
                                registered, finished, masked, todo, filling, 
                                atPage, upTo, store, members, target, read, 
                                list, carried, gone, after, asShared, from, 
                                fresh >>

Repair(self) == /\ pc[self] = "Repair"
                /\ IF members[self] = {} \/ Cardinality(members[self]) > Group
                      THEN /\ pc' = [pc EXCEPT ![self] = "Idle"]
                           /\ last' = last
                      ELSE /\ IF where[<<self, 1>>][3] \in shared[where[<<self, 1>>][1]][where[<<self, 1>>][2]]
                                 THEN /\ IF Cardinality(members[self]) = Group
                                            THEN /\ pc' = [pc EXCEPT ![self] = "Again"]
                                            ELSE /\ pc' = [pc EXCEPT ![self] = "Idle"]
                                      /\ last' = last
                                 ELSE /\ LET w == where[<<self, 1>>] IN
                                           LET taken == {where[<<self, k>>][3] : k \in members[self]} IN
                                             IF Max(taken) - Min(taken) + 1 # Cardinality(members[self])
                                                THEN /\ pc' = [pc EXCEPT ![self] = "Again"]
                                                     /\ last' = last
                                                ELSE /\ last' = [last EXCEPT ![w[1]][w[2]] = @ \cup {Max(taken)}]
                                                     /\ pc' = [pc EXCEPT ![self] = "Idle"]
                /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                                shared, newest, newestIn, number, parent, 
                                component, held, wanted, registered, finished, 
                                masked, todo, filling, atPage, upTo, store, 
                                members, target, read, list, carried, gone, 
                                batch, bits, after, asShared, from, fresh >>

Again(self) == /\ pc[self] = "Again"
               /\ carried' = [carried EXCEPT ![self] =        [k \in 1..3 |->
                                                       IF k \in members[self] /\ where[<<self, k>>] # Nowhere
                                                       THEN number[where[<<self, k>>][1]][where[<<self, k>>][2]][where[<<self, k>>][3]] ELSE 0]]
               /\ list' = [list EXCEPT ![self] = Ordered(members[self])]
               /\ gone' = [gone EXCEPT ![self] = {k \in members[self] : where[<<self, k>>] # Nowhere}]
               /\ fresh' = [fresh EXCEPT ![self] = 0]
               /\ after' = [after EXCEPT ![self] = "Place"]
               /\ pc' = [pc EXCEPT ![self] = "Clear"]
               /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                               shared, last, newest, newestIn, number, parent, 
                               component, held, wanted, registered, finished, 
                               masked, todo, filling, atPage, upTo, store, 
                               members, target, read, batch, bits, asShared, 
                               from >>

Place(self) == /\ pc[self] = "Place"
               /\ IF list[self] = << >>
                     THEN /\ carried' = [carried EXCEPT ![self] = [k \in 1..3 |-> 0]]
                          /\ asShared' = [asShared EXCEPT ![self] = FALSE]
                          /\ fresh' = [fresh EXCEPT ![self] = 0]
                          /\ pc' = [pc EXCEPT ![self] = "Idle"]
                          /\ UNCHANGED << where, count, spare, first, live, 
                                          shared, last, newest, newestIn, 
                                          number, parent, component, held, 
                                          wanted, masked, list, after >>
                     ELSE /\ IF Fitting(store[self], Min({Len(list[self]), Group})) # {} \/ spare[store[self]] > 0
                                THEN /\ asShared' = [asShared EXCEPT ![self] = asShared[self] \/ Len(list[self]) > Group]
                                     /\ LET n == Min({Len(list[self]), Group}) IN
                                          LET grown == Fitting(store[self], n) = {} IN
                                            LET p == IF grown THEN count[store[self]] + 1 ELSE Min(Fitting(store[self], n)) IN
                                              LET b == IF grown THEN 1 ELSE Min(Starts(store[self], p, n)) IN
                                                LET run == b..(b + n - 1) IN
                                                  /\ Assert(p <= MaxPages, 
                                                            "Failure of assertion at line 396, column 13.")
                                                  /\ IF grown
                                                        THEN /\ count' = [count EXCEPT ![store[self]] = p]
                                                             /\ spare' = [spare EXCEPT ![store[self]] = spare[store[self]] - 1]
                                                        ELSE /\ TRUE
                                                             /\ UNCHANGED << count, 
                                                                             spare >>
                                                  /\ first' = [first EXCEPT ![store[self]][n] = p]
                                                  /\ live' = [live EXCEPT ![store[self]][p] = @ \cup run]
                                                  /\ shared' = [shared EXCEPT ![store[self]][p] = IF asShared'[self] THEN @ \cup run ELSE @ \ run]
                                                  /\ last' = [last EXCEPT ![store[self]][p] = (@ \ run) \cup (IF asShared'[self] THEN run ELSE {b + n - 1})]
                                                  /\ newest' = [newest EXCEPT ![store[self]][p] = Max({@, now})]
                                                  /\ IF Bug # "ClaimLeavesGroup"
                                                        THEN /\ newestIn' = [newestIn EXCEPT ![store[self]][p][GroupOf(b)] = now]
                                                        ELSE /\ TRUE
                                                             /\ UNCHANGED newestIn
                                                  /\ number' = [number EXCEPT ![store[self]][p] = [i \in Places |-> IF i \in run THEN carried[self][list[self][i - b + 1]] ELSE @[i]]]
                                                  /\ component' = [component EXCEPT ![store[self]][p] = [i \in Places |-> IF i \in run THEN <<self, list[self][i - b + 1]>> ELSE @[i]]]
                                                  /\ held' = [held EXCEPT ![store[self]][p] = [i \in Places |-> IF i \in run THEN Kind(<<self, list[self][i - b + 1]>>) ELSE @[i]]]
                                                  /\ wanted' = [wanted EXCEPT ![store[self]][p] = @ \cup {i \in run : registered /\ Kind(<<self, list[self][i - b + 1]>>) \in Wish}]
                                                  /\ masked' = [masked EXCEPT ![store[self]] = @ \/ (registered /\ \E i \in 1..n : Kind(<<self, list[self][i]>>) \in Wish)]
                                                  /\ parent' = [parent EXCEPT ![store[self]][p] = [i \in Places |-> IF i \in run /\ ~(asShared'[self] \/ Len(list[self]) > Group) THEN i - b ELSE @[i]]]
                                                  /\ where' =      [c \in Components |->
                                                              IF c[1] = self /\ \E i \in 1..n : list[self][i] = c[2]
                                                              THEN <<store[self], p, b - 1 + (CHOOSE i \in 1..n : list[self][i] = c[2])>> ELSE where[c]]
                                                  /\ list' = [list EXCEPT ![self] = SubSeq(list[self], n + 1, Len(list[self]))]
                                     /\ pc' = [pc EXCEPT ![self] = "Place"]
                                     /\ after' = after
                                ELSE /\ first' = [first EXCEPT ![store[self]][Min({Len(list[self]), Group})] = count[store[self]] + 1]
                                     /\ after' = [after EXCEPT ![self] = "Place"]
                                     /\ pc' = [pc EXCEPT ![self] = "Allocate"]
                                     /\ UNCHANGED << where, count, spare, live, 
                                                     shared, last, newest, 
                                                     newestIn, number, parent, 
                                                     component, held, wanted, 
                                                     masked, list, asShared >>
                          /\ UNCHANGED << carried, fresh >>
               /\ UNCHANGED << now, changed, registered, finished, todo, 
                               filling, atPage, upTo, store, members, target, 
                               read, gone, batch, bits, from >>

Allocate(self) == /\ pc[self] = "Allocate"
                  /\ IF spare[store[self]] = 0
                        THEN /\ spare' = [spare EXCEPT ![store[self]] = 1]
                        ELSE /\ TRUE
                             /\ spare' = spare
                  /\ IF after[self] = "MoveRun"
                        THEN /\ after' = [after EXCEPT ![self] = "Idle"]
                             /\ pc' = [pc EXCEPT ![self] = "MoveRun"]
                        ELSE /\ after' = [after EXCEPT ![self] = "Idle"]
                             /\ pc' = [pc EXCEPT ![self] = "Place"]
                  /\ UNCHANGED << now, changed, where, count, first, live, 
                                  shared, last, newest, newestIn, number, 
                                  parent, component, held, wanted, registered, 
                                  finished, masked, todo, filling, atPage, 
                                  upTo, store, members, target, read, list, 
                                  carried, gone, batch, bits, asShared, from, 
                                  fresh >>

Actor(self) == Idle(self) \/ Load(self) \/ Raise(self) \/ LoadGroup(self)
                  \/ RaiseGroup(self) \/ Store(self) \/ AddOne(self)
                  \/ MoveRun(self) \/ Clear(self) \/ Vacate(self)
                  \/ Repair(self) \/ Again(self) \/ Place(self)
                  \/ Allocate(self)

Advance == /\ pc[0] = "Advance"
           /\ \A a \in Actors : pc[a] = "Idle"
           /\ \/ /\ IF ~Late \/ finished
                       THEN /\ Assert(Visited = Expected, 
                                      "Failure of assertion at line 441, column 13.")
                       ELSE /\ TRUE
                 /\ now' = 1
                 /\ changed' = {}
                 /\ number' = [s \in Stores |-> [p \in Pages |-> [i \in Places |-> 0]]]
                 /\ newest' = [s \in Stores |-> [p \in Pages |-> 0]]
                 /\ newestIn' = [s \in Stores |-> [p \in Pages |-> [g \in 1..Groups |-> 0]]]
              \/ /\ now <= MaxLag
                 /\ now' = now + 1
                 /\ UNCHANGED <<changed, newest, newestIn, number>>
           /\ pc' = [pc EXCEPT ![0] = "Advance"]
           /\ UNCHANGED << where, count, spare, first, live, shared, last, 
                           parent, component, held, wanted, registered, 
                           finished, masked, todo, filling, atPage, upTo, 
                           store, members, target, read, list, carried, gone, 
                           batch, bits, after, asShared, from, fresh >>

Frame == Advance

Enter == /\ pc[9] = "Enter"
         /\ Late
         /\ registered' = TRUE
         /\ todo' = Stores
         /\ pc' = [pc EXCEPT ![9] = "PickStore"]
         /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                         shared, last, newest, newestIn, number, parent, 
                         component, held, wanted, finished, masked, filling, 
                         atPage, upTo, store, members, target, read, list, 
                         carried, gone, batch, bits, after, asShared, from, 
                         fresh >>

PickStore == /\ pc[9] = "PickStore"
             /\ IF todo = {}
                   THEN /\ finished' = TRUE
                        /\ filling' = "none"
                        /\ atPage' = 1
                        /\ upTo' = 0
                        /\ pc' = [pc EXCEPT ![9] = "Done"]
                        /\ UNCHANGED << wanted, masked, todo >>
                   ELSE /\ \E s \in todo:
                             /\ filling' = s
                             /\ todo' = todo \ {s}
                             /\ wanted' = [wanted EXCEPT ![s] = [p \in Pages |-> {}]]
                             /\ masked' = [masked EXCEPT ![s] = TRUE]
                             /\ upTo' = count[s]
                        /\ atPage' = 1
                        /\ pc' = [pc EXCEPT ![9] = "FillPage"]
                        /\ UNCHANGED finished
             /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                             shared, last, newest, newestIn, number, parent, 
                             component, held, registered, store, members, 
                             target, read, list, carried, gone, batch, bits, 
                             after, asShared, from, fresh >>

FillPage == /\ pc[9] = "FillPage"
            /\ IF atPage <= upTo
                  THEN /\ wanted' = [wanted EXCEPT ![filling][atPage] = @ \cup {i \in live[filling][atPage] : held[filling][atPage][i] \in Wish}]
                       /\ atPage' = atPage + 1
                       /\ pc' = [pc EXCEPT ![9] = "FillPage"]
                  ELSE /\ pc' = [pc EXCEPT ![9] = "PickStore"]
                       /\ UNCHANGED << wanted, atPage >>
            /\ UNCHANGED << now, changed, where, count, spare, first, live, 
                            shared, last, newest, newestIn, number, parent, 
                            component, held, registered, finished, masked, 
                            todo, filling, upTo, store, members, target, read, 
                            list, carried, gone, batch, bits, after, asShared, 
                            from, fresh >>

Register == Enter \/ PickStore \/ FillPage

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == Frame \/ Register
           \/ (\E self \in Actors: Actor(self))
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ \A self \in Actors : WF_vars(Actor(self))
        /\ WF_vars(Register)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION

Taken(s, p) == {i \in Places : component[s][p][i] # Nobody}
Quiet == \A a \in Actors : pc[a] = "Idle"

\* Component and place lead to each other, and a place in use is not free.
PlacesMatch ==
    /\ \A c \in Components : where[c] # Nowhere =>
        /\ component[where[c][1]][where[c][2]][where[c][3]] = c
        /\ where[c][3] \in live[where[c][1]][where[c][2]]
    /\ \A s \in Stores, p \in Pages : \A i \in Taken(s, p) : where[component[s][p][i]] = <<s, p, i>>

\* A reader may skip a page by its newest number.
NewestCovers == \A s \in Stores, p \in Pages : \A i \in live[s][p] :
    component[s][p][i] # Nobody => number[s][p][i] <= newest[s][p]

\* The same for a group.
GroupCovers == \A s \in Stores, p \in Pages : \A i \in live[s][p] :
    component[s][p][i] # Nobody => number[s][p][i] <= newestIn[s][p][GroupOf(i)]

\* A wanted bit is set exactly where a component of a wanted kind lives, once the reader is filled.
\* Every section under the lock is one step, so this is asked of every state.
WantedMatches ==
    /\ \A c \in Components : where[c] # Nowhere => held[where[c][1]][where[c][2]][where[c][3]] = Kind(c)
    /\ \A s \in Stores, p \in Pages :
        /\ Late => {i \in Places : held[s][p][i] # 0} = live[s][p]
        /\ finished => wanted[s][p] = {i \in Places : held[s][p][i] \in Wish}

\* Pages before the first free one have no room, or it would never be used.
RoomIsKnown == \A s \in Stores, n \in Lengths : \A p \in 1..count[s] : p < first[s][n] => Starts(s, p, n) = {}

\* A change spreads only inside its own actor and group.
RunsAreOwn == Quiet => \A s \in Stores, p \in Pages : \A i \in live[s][p] :
    i \notin last[s][p] => /\ i + 1 \in live[s][p]
                           /\ GroupOf(i + 1) = GroupOf(i)
                           /\ component[s][p][i + 1][1] = component[s][p][i][1]

\* Nothing leaks: with nobody at work every live place has a component.
NoLeak == Quiet => \A s \in Stores, p \in Pages : live[s][p] = Taken(s, p)

WorkEnds == \A a \in Actors : (pc[a] # "Idle") ~> (pc[a] = "Idle")
=============================================================================
