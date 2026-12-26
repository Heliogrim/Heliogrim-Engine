--------------------------- MODULE CommandQueues ---------------------------
(* Model of the command and return queues and of one format change in
   src/Engine.Audio.Runtime: CommandBatch.ccm, Playback.cpp (play, stop, the
   setters, beginRebuild, build, attach, collect, send) and Mixer.cpp (render,
   applyPending, apply).
   The producer is one thread (rebuildForDevice, then publish). play, stop and
   the setters run on other threads at any time: player, stopper, editor. The
   mixer and the host, which calls applyPending between two blocks, are the
   device thread.
   Folded: each locked section of Playback::_mtx is one step; the reservation
   of play is only a count; what a thread does to a batch or voice that only it
   can reach is merged with the step that handed it over. A voice is <<id,
   format>>, an edit is the number of the call that made it. Voices of a
   rebuild or a play exist from the step that stages them; before that only
   their thread can reach them.
   Not modelled: a second format change, two threads editing, block
   timings and latency, the voice limit and the mixer's slot count, one
   instance with several parameters or curve nodes.
   Bounds checked, one format change and 2 batches in all of them:
   CommandQueues.cfg           safety, 2 instances, 2 edits
   CommandQueuesLiveness.cfg   safety and liveness, 3 instances, no edit
   CommandQueuesEdits.cfg      safety and liveness, 1 instance, 1 edit
   The edit run checks that an edit gets sent when nothing else waits;
   liveness with edits takes too long with the larger bounds.
   Run: java -cp tla2tools.jar pcal.trans -nocfg CommandQueues.tla
        java -cp tla2tools.jar tlc2.TLC -workers 4 CommandQueues.tla
        java -cp tla2tools.jar tlc2.TLC -workers 4 -config CommandQueuesLiveness.cfg CommandQueues.tla
        the same with CommandQueuesEdits.cfg *)
EXTENDS Naturals, Sequences, FiniteSets, TLC

CONSTANTS Batches, Instances, MaxEdits, MaxFlips
Batch == 1..Batches
Ids == 1..Instances
Voices == Ids \X {0, 1}                 \* <<instance, format>>
NoBatch == 0
NoFmt == 2
NoUpd == <<0, 0>>                       \* <<edit, format>> of a NodeUpdate
Zero == [i \in Ids |-> 0]
NoUpds == [i \in Ids |-> NoUpd]
Empty == [plays |-> {}, replaces |-> {}, stops |-> {}, retired |-> {},
          changes |-> Zero, curves |-> NoUpds, format |-> FALSE]
Range(s) == {s[k] : k \in DOMAIN s}
IdsOf(vs) == {v[1] : v \in vs}
Of(vs, i) == {v \in vs : v[1] = i}

(* --algorithm CommandQueues
variables
    lastId = 0,                         \* Playback::_lastId
    live = {},                          \* ids in Playback::_instances
    staged = {},                        \* Instance::staged, of all records
    sent = {},                          \* Instance::sent
    value = Zero,                       \* Instance::values
    dirty = {},                         \* Value::dirty
    curve = Zero,                       \* Curve::values
    update = NoUpds,                    \* Curve::update
    graph = [i \in Ids |-> NoFmt],      \* format of Instance::graph
    stops = {},                         \* Playback::_stops
    fmt = 0,                            \* Playback::_format
    formatStaged = FALSE,               \* Playback::_formatStaged
    rebuild = {},                       \* ids in the Rebuild
    copied = Zero,                      \* Rebuild::Entry::curves
    free = Batch,                       \* Playback::_free
    sending = NoBatch,                  \* the batch local to Playback::send
    bat = [b \in Batch |-> Empty],
    commands = << >>,                   \* CommandQueues::commands
    returns = << >>,                    \* CommandQueues::returns
    held = << >>,                       \* Mixer::_batches
    pending = NoBatch,                  \* Mixer::_pending
    mfmt = 0,                           \* Mixer::_format
    slot = {},                          \* voices in Mixer::_slots
    ramp = [i \in Ids |-> NoBatch],     \* Slot::stop, as the batch it points into
    rendered = {},                      \* Voice::position > 0
    vvalue = [v \in Voices |-> 0],      \* parameter in the voice state
    vcurve = [v \in Voices |-> 0],      \* curve in the voice state
    born = {},
    frees = [v \in Voices |-> 0],
    consumerFrees = {},
    edits = 0;

define
    Stopped(i) == i <= lastId /\ i \notin live
    Unapplied ==                        \* sealed batches the mixer has not applied, oldest first
        (IF pending = NoBatch THEN << >> ELSE <<pending>>) \o commands
            \o (IF sending = NoBatch THEN << >> ELSE <<sending>>)

    \* apply(), stops then replaces then plays
    Gone(b) == {v \in slot : v[1] \in bat[b].stops /\ (bat[b].format \/ v \notin rendered)}
    Swapped(b) == {v \in bat[b].replaces : Of(slot \ Gone(b), v[1]) /= {}}
    Old(b) == {v \in slot \ Gone(b) : v[1] \in IdsOf(Swapped(b))}
    Now(b) == (slot \ (Gone(b) \cup Old(b))) \cup Swapped(b) \cup bat[b].plays

    BatchOwned ==
        \A b \in Batch :
              Cardinality({x \in {"free"} : b \in free})
            + Cardinality({x \in {"sending"} : b = sending})
            + Cardinality({x \in {"pending"} : b = pending})
            + Cardinality({k \in DOMAIN commands : commands[k] = b})
            + Cardinality({k \in DOMAIN held : held[k] = b})
            + Cardinality({k \in DOMAIN returns : returns[k] = b}) = 1
    Owners(v) ==
          {<<"staged", NoBatch>> : x \in staged \cap {v}}
        \cup {<<"slot", NoBatch>> : x \in slot \cap {v}}
        \cup {<<"plays", b>> : b \in {c \in Batch : v \in bat[c].plays}}
        \cup {<<"replaces", b>> : b \in {c \in Batch : v \in bat[c].replaces}}
        \cup {<<"retired", b>> : b \in {c \in Batch : v \in bat[c].retired}}
    VoiceOwned ==
        \A v \in Voices : Cardinality(Owners(v)) = IF v \in born /\ frees[v] = 0 THEN 1 ELSE 0
    FreedOnce == \A v \in Voices : frees[v] <= 1
    OnlyProducerFrees == consumerFrees = {}
    OnePlaying == \A i \in Ids : Cardinality(Of(slot, i)) <= 1
    FormatsMatch ==                     \* updates are checked where they reach a graph
        /\ \A v \in slot : v[2] = mfmt
        /\ \A v \in staged : v[2] = fmt
    NoPlayLost ==
        \A i \in live :
            IF i \in sent
            THEN i \in IdsOf(slot) \/ \E b \in Range(Unapplied) : i \in IdsOf(bat[b].plays)
            ELSE i \in IdsOf(staged) \/ i \in rebuild
    NoStopLost ==
        \A v \in born : (Stopped(v[1]) /\ frees[v] = 0) =>
            \/ v[1] \in stops
            \/ \E b \in Range(Unapplied) : v[1] \in bat[b].stops
            \/ ramp[v[1]] \in Range(held)
            \/ \E b \in Range(held) \cup Range(returns) : v \in bat[b].retired \cup bat[b].replaces
    \* The mixer writes Stop::retired through Slot::stop only while it holds the batch
    RampHeld == \A i \in Ids : ramp[i] /= NoBatch => ramp[i] \in Range(held)

    \* What the voice of a living instance ends up with once everything staged and queued arrived
    RECURSIVE CurveAfter(_, _, _)
    CurveAfter(i, q, x) ==
        IF q = << >> THEN x
        ELSE LET b == bat[Head(q)]
                 vs == Of(b.plays \cup b.replaces, i)
                 y == IF vs = {} THEN x ELSE vcurve[CHOOSE v \in vs : TRUE]
             IN CurveAfter(i, Tail(q), IF b.curves[i] = NoUpd THEN y ELSE b.curves[i][1])
    RECURSIVE ValueAfter(_, _, _)
    ValueAfter(i, q, x) ==
        IF q = << >> THEN x
        ELSE LET b == bat[Head(q)]
                 vs == Of(b.plays \cup b.replaces, i)
                 y == IF vs = {} THEN x ELSE vvalue[CHOOSE v \in vs : TRUE]
             IN ValueAfter(i, Tail(q), IF b.changes[i] = 0 THEN y ELSE b.changes[i])
    EventualCurve(i) ==
        IF update[i] /= NoUpd THEN update[i][1]
        ELSE IF i \in rebuild THEN copied[i]
        ELSE IF Of(staged, i) /= {} THEN vcurve[CHOOSE v \in Of(staged, i) : TRUE]
        ELSE CurveAfter(i, Unapplied, IF Of(slot, i) = {} THEN 0 ELSE vcurve[CHOOSE v \in Of(slot, i) : TRUE])
    EventualValue(i) ==
        IF i \in dirty \cup rebuild THEN value[i]
        ELSE IF Of(staged, i) /= {} THEN vvalue[CHOOSE v \in Of(staged, i) : TRUE]
        ELSE ValueAfter(i, Unapplied, IF Of(slot, i) = {} THEN 0 ELSE vvalue[CHOOSE v \in Of(slot, i) : TRUE])
    NoEditLost == \A i \in live : EventualCurve(i) = curve[i] /\ EventualValue(i) = value[i]

    StoppedIsFreed == \A i \in Ids : Stopped(i) ~> (\A v \in Of(Voices, i) : v \in born => frees[v] = 1)
    ValueIsSent == \A i \in Ids : (i \in dirty) ~> (i \notin dirty)
    CurveIsSent == \A i \in Ids : (update[i] /= NoUpd) ~> (update[i] = NoUpd)
end define;

macro apply(b)
begin
    \* slotOf() and the format of a graph an update reaches
    assert \A i \in bat[b].stops : Of(slot, i) /= {} /\ ramp[i] = NoBatch;
    assert \A i \in Ids : bat[b].changes[i] /= 0 => Of(Now(b), i) /= {};
    assert \A i \in Ids : bat[b].curves[i] /= NoUpd =>
        Of(Now(b), i) /= {} /\ \A v \in Of(Now(b), i) : v[2] = bat[b].curves[i][2];
    ramp := [i \in Ids |-> IF Of(slot \ Gone(b), i) /= {} /\ i \in bat[b].stops THEN b ELSE ramp[i]];
    rendered := (rendered \cap Now(b)) \cup {v \in Swapped(b) : Of(Old(b), v[1]) \cap rendered /= {}};
    vvalue := [v \in Voices |-> IF v \in Gone(b) \cup Old(b) THEN 0
        ELSE IF v \in Now(b) /\ bat[b].changes[v[1]] /= 0 THEN bat[b].changes[v[1]] ELSE vvalue[v]];
    vcurve := [v \in Voices |-> IF v \in Gone(b) \cup Old(b) THEN 0
        ELSE IF v \in Now(b) /\ bat[b].curves[v[1]] /= NoUpd THEN bat[b].curves[v[1]][1] ELSE vcurve[v]];
    slot := Now(b);
    bat[b] := [Empty EXCEPT !.replaces = (bat[b].replaces \ Swapped(b)) \cup Old(b), !.retired = Gone(b)];
end macro;

process player = "player"
variables pf = 0;                       \* format the voice was built for
begin
Play:
    while TRUE do
        await lastId < Instances;
        pf := fmt;                      \* play(): read the format, then build without the lock
    StagePlay:
        if pf /= fmt then
            goto Play;
        else
            lastId := lastId + 1;
            live := live \cup {lastId};
            staged := staged \cup {<<lastId, pf>>};
            born := born \cup {<<lastId, pf>>};
            graph[lastId] := pf;
            pf := 0;
        end if;
    end while;
end process;

process stopper = "stopper"
begin
Stop:
    while TRUE do
        with i \in live do              \* unknown ids change nothing
            live := live \ {i};
            \* a staged voice, play or replace, is freed with the record
            frees := [v \in Voices |-> IF v \in Of(staged, i) THEN frees[v] + 1 ELSE frees[v]];
            vvalue := [v \in Voices |-> IF v \in Of(staged, i) THEN 0 ELSE vvalue[v]];
            vcurve := [v \in Voices |-> IF v \in Of(staged, i) THEN 0 ELSE vcurve[v]];
            staged := staged \ Of(staged, i);
            stops := IF i \in sent THEN stops \cup {i} ELSE stops;
            sent := sent \ {i};
            value[i] := 0;
            dirty := dirty \ {i};
            curve[i] := 0;
            update[i] := NoUpd;
            graph[i] := NoFmt;
        end with;
    end while;
end process;

process editor = "editor"
variables ei = 0, ef = 0;               \* instance and format of the update being prepared
begin
Edit:
    while TRUE do
        await edits < MaxEdits /\ live /= {};
        with i \in live do
            either                      \* setParameter()
                edits := edits + 1;
                value[i] := edits;
                vvalue := [v \in Voices |-> IF v \in Of(staged, i) THEN edits ELSE vvalue[v]];
                dirty := IF Of(staged, i) = {} THEN dirty \cup {i} ELSE dirty \ {i};
                goto Edit;
            or                          \* setParameters(): copy the graph, then prepare without the lock
                ei := i;
                ef := IF graph[i] = NoFmt THEN fmt ELSE graph[i];
            end either;
        end with;
    Commit:
        if ei \in live /\ ef /= fmt then
        Again:                          \* start over
            if ei \in live then
                ef := IF graph[ei] = NoFmt THEN fmt ELSE graph[ei];
                goto Commit;
            end if;
        elsif ei \in live then
            edits := edits + 1;
            curve[ei] := edits;
            if Of(staged, ei) /= {} then
                assert \A v \in Of(staged, ei) : v[2] = ef;
                vcurve := [v \in Voices |-> IF v \in Of(staged, ei) THEN edits ELSE vcurve[v]];
            else
                update[ei] := <<edits, ef>>;
            end if;
        end if;
    Reset:
        ei := 0;
        ef := 0;
    end while;
end process;

fair process publisher = "publisher"
begin
Publish:
    while TRUE do
        if fmt < MaxFlips then
            either
            Flip:                       \* beginRebuild(): a new rate is wished
                fmt := fmt + 1;
                rebuild := live;
                copied := curve;
                frees := [v \in Voices |-> IF v \in staged THEN frees[v] + 1 ELSE frees[v]];
                vvalue := [v \in Voices |-> IF v \in staged THEN 0 ELSE vvalue[v]];
                vcurve := [v \in Voices |-> IF v \in staged THEN 0 ELSE vcurve[v]];
                staged := {};
                update := NoUpds;
                graph := [i \in Ids |-> NoFmt];
                formatStaged := TRUE;
            Attach:                     \* build() touches the Rebuild only; then attach()
                with keep = rebuild \cap live, new = {<<i, fmt>> : i \in rebuild \cap live} do
                    assert \A i \in keep : Of(staged, i) = {};
                    assert \A i \in keep : update[i] /= NoUpd => update[i][2] = fmt;
                    vvalue := [v \in Voices |-> IF v \in new THEN value[v[1]] ELSE vvalue[v]];
                    vcurve := [v \in Voices |->
                        IF v \notin new THEN vcurve[v]
                        ELSE IF update[v[1]] = NoUpd THEN copied[v[1]] ELSE update[v[1]][1]];
                    staged := staged \cup new;
                    born := born \cup new;
                    dirty := dirty \ keep;
                    update := [i \in Ids |-> IF i \in keep THEN NoUpd ELSE update[i]];
                    graph := [i \in Ids |-> IF i \in keep THEN fmt ELSE graph[i]];
                end with;
                rebuild := {};
                copied := Zero;
            or
                skip;
            end either;
        end if;
    Collect:                            \* returns.try_pop, reset frees what is left in the batch
        if returns /= << >> then
            with b = Head(returns), left = bat[b].plays \cup bat[b].replaces \cup bat[b].retired do
                returns := Tail(returns);
                frees := [v \in Voices |-> IF v \in left THEN frees[v] + 1 ELSE frees[v]];
                vvalue := [v \in Voices |-> IF v \in left THEN 0 ELSE vvalue[v]];
                vcurve := [v \in Voices |-> IF v \in left THEN 0 ELSE vcurve[v]];
                bat[b] := Empty;
                free := free \cup {b};
            end with;
            goto Collect;
        end if;
    Stage:                              \* send(): withLock(_mtx, ...)
        if free = {} then
        Defer:                          \* everything stays staged
            skip;
        elsif free /= Batch /\ staged = {} /\ stops = {} /\ dirty = {} /\ update = NoUpds /\ ~formatStaged then
            skip;                       \* nothing staged and a batch in flight
        else
            assert \A i \in live : graph[i] /= NoFmt;
            \* free batches are all empty, which one is taken does not matter
            with b = CHOOSE c \in free : TRUE do
                free := free \ {b};
                sending := b;
                bat[b] := [plays |-> {v \in staged : v[1] \notin sent},
                           replaces |-> {v \in staged : v[1] \in sent},
                           stops |-> stops,
                           retired |-> {},
                           changes |-> [i \in Ids |-> IF i \in dirty THEN value[i] ELSE 0],
                           curves |-> update,
                           format |-> formatStaged];
                sent := sent \cup IdsOf(staged);
                staged := {};
                stops := {};
                dirty := {};
                update := NoUpds;
                formatStaged := FALSE;
            end with;
        Push:                           \* commands.try_push
            assert Len(commands) < Batches;
            commands := Append(commands, sending);
            sending := NoBatch;
        end if;
    end while;
end process;

fair process mixer = "mixer"
begin
Block:
    while TRUE do
    Take:                               \* commands.try_pop until a batch carries a format
        if pending = NoBatch /\ commands /= << >> then
            with b = Head(commands) do
                commands := Tail(commands);
                if bat[b].format then
                    pending := b;
                else
                    apply(b);
                    held := Append(held, b);
                end if;
            end with;
            goto Take;
        end if;
    Render:                             \* render all voices, retire the ramped ones
        bat := [b \in Batch |-> [bat[b] EXCEPT !.retired = @ \cup {v \in slot : ramp[v[1]] = b}]];
        vvalue := [v \in Voices |-> IF v \in slot /\ ramp[v[1]] /= NoBatch THEN 0 ELSE vvalue[v]];
        vcurve := [v \in Voices |-> IF v \in slot /\ ramp[v[1]] /= NoBatch THEN 0 ELSE vcurve[v]];
        slot := {v \in slot : ramp[v[1]] = NoBatch};
        rendered := {v \in slot : ramp[v[1]] = NoBatch};
        ramp := [i \in Ids |-> NoBatch];
    Return:                             \* returns.try_push, oldest first
        if held /= << >> then
            assert Len(returns) < Batches;
            returns := Append(returns, Head(held));
            held := Tail(held);
            goto Return;
        end if;
    end while;
end process;

\* Strongly fair: the host does not render for ever with a format pending
fair+ process host = "host"
begin
ApplyPending:                           \* applyPending(), between two blocks
    while TRUE do
        await pending /= NoBatch /\ pc["mixer"] = "Block";
        mfmt := mfmt + 1;
        apply(pending);
        held := Append(held, pending);
        pending := NoBatch;
    end while;
end process;

end algorithm; *)
\* BEGIN TRANSLATION
VARIABLES lastId, live, staged, sent, value, dirty, curve, update, graph, 
          stops, fmt, formatStaged, rebuild, copied, free, sending, bat, 
          commands, returns, held, pending, mfmt, slot, ramp, rendered, 
          vvalue, vcurve, born, frees, consumerFrees, edits, pc

(* define statement *)
Stopped(i) == i <= lastId /\ i \notin live
Unapplied ==
    (IF pending = NoBatch THEN << >> ELSE <<pending>>) \o commands
        \o (IF sending = NoBatch THEN << >> ELSE <<sending>>)


Gone(b) == {v \in slot : v[1] \in bat[b].stops /\ (bat[b].format \/ v \notin rendered)}
Swapped(b) == {v \in bat[b].replaces : Of(slot \ Gone(b), v[1]) /= {}}
Old(b) == {v \in slot \ Gone(b) : v[1] \in IdsOf(Swapped(b))}
Now(b) == (slot \ (Gone(b) \cup Old(b))) \cup Swapped(b) \cup bat[b].plays

BatchOwned ==
    \A b \in Batch :
          Cardinality({x \in {"free"} : b \in free})
        + Cardinality({x \in {"sending"} : b = sending})
        + Cardinality({x \in {"pending"} : b = pending})
        + Cardinality({k \in DOMAIN commands : commands[k] = b})
        + Cardinality({k \in DOMAIN held : held[k] = b})
        + Cardinality({k \in DOMAIN returns : returns[k] = b}) = 1
Owners(v) ==
      {<<"staged", NoBatch>> : x \in staged \cap {v}}
    \cup {<<"slot", NoBatch>> : x \in slot \cap {v}}
    \cup {<<"plays", b>> : b \in {c \in Batch : v \in bat[c].plays}}
    \cup {<<"replaces", b>> : b \in {c \in Batch : v \in bat[c].replaces}}
    \cup {<<"retired", b>> : b \in {c \in Batch : v \in bat[c].retired}}
VoiceOwned ==
    \A v \in Voices : Cardinality(Owners(v)) = IF v \in born /\ frees[v] = 0 THEN 1 ELSE 0
FreedOnce == \A v \in Voices : frees[v] <= 1
OnlyProducerFrees == consumerFrees = {}
OnePlaying == \A i \in Ids : Cardinality(Of(slot, i)) <= 1
FormatsMatch ==
    /\ \A v \in slot : v[2] = mfmt
    /\ \A v \in staged : v[2] = fmt
NoPlayLost ==
    \A i \in live :
        IF i \in sent
        THEN i \in IdsOf(slot) \/ \E b \in Range(Unapplied) : i \in IdsOf(bat[b].plays)
        ELSE i \in IdsOf(staged) \/ i \in rebuild
NoStopLost ==
    \A v \in born : (Stopped(v[1]) /\ frees[v] = 0) =>
        \/ v[1] \in stops
        \/ \E b \in Range(Unapplied) : v[1] \in bat[b].stops
        \/ ramp[v[1]] \in Range(held)
        \/ \E b \in Range(held) \cup Range(returns) : v \in bat[b].retired \cup bat[b].replaces

RampHeld == \A i \in Ids : ramp[i] /= NoBatch => ramp[i] \in Range(held)


RECURSIVE CurveAfter(_, _, _)
CurveAfter(i, q, x) ==
    IF q = << >> THEN x
    ELSE LET b == bat[Head(q)]
             vs == Of(b.plays \cup b.replaces, i)
             y == IF vs = {} THEN x ELSE vcurve[CHOOSE v \in vs : TRUE]
         IN CurveAfter(i, Tail(q), IF b.curves[i] = NoUpd THEN y ELSE b.curves[i][1])
RECURSIVE ValueAfter(_, _, _)
ValueAfter(i, q, x) ==
    IF q = << >> THEN x
    ELSE LET b == bat[Head(q)]
             vs == Of(b.plays \cup b.replaces, i)
             y == IF vs = {} THEN x ELSE vvalue[CHOOSE v \in vs : TRUE]
         IN ValueAfter(i, Tail(q), IF b.changes[i] = 0 THEN y ELSE b.changes[i])
EventualCurve(i) ==
    IF update[i] /= NoUpd THEN update[i][1]
    ELSE IF i \in rebuild THEN copied[i]
    ELSE IF Of(staged, i) /= {} THEN vcurve[CHOOSE v \in Of(staged, i) : TRUE]
    ELSE CurveAfter(i, Unapplied, IF Of(slot, i) = {} THEN 0 ELSE vcurve[CHOOSE v \in Of(slot, i) : TRUE])
EventualValue(i) ==
    IF i \in dirty \cup rebuild THEN value[i]
    ELSE IF Of(staged, i) /= {} THEN vvalue[CHOOSE v \in Of(staged, i) : TRUE]
    ELSE ValueAfter(i, Unapplied, IF Of(slot, i) = {} THEN 0 ELSE vvalue[CHOOSE v \in Of(slot, i) : TRUE])
NoEditLost == \A i \in live : EventualCurve(i) = curve[i] /\ EventualValue(i) = value[i]

StoppedIsFreed == \A i \in Ids : Stopped(i) ~> (\A v \in Of(Voices, i) : v \in born => frees[v] = 1)
ValueIsSent == \A i \in Ids : (i \in dirty) ~> (i \notin dirty)
CurveIsSent == \A i \in Ids : (update[i] /= NoUpd) ~> (update[i] = NoUpd)

VARIABLES pf, ei, ef

vars == << lastId, live, staged, sent, value, dirty, curve, update, graph, 
           stops, fmt, formatStaged, rebuild, copied, free, sending, bat, 
           commands, returns, held, pending, mfmt, slot, ramp, rendered, 
           vvalue, vcurve, born, frees, consumerFrees, edits, pc, pf, ei, ef
        >>

ProcSet == {"player"} \cup {"stopper"} \cup {"editor"} \cup {"publisher"} \cup {"mixer"} \cup {"host"}

Init == (* Global variables *)
        /\ lastId = 0
        /\ live = {}
        /\ staged = {}
        /\ sent = {}
        /\ value = Zero
        /\ dirty = {}
        /\ curve = Zero
        /\ update = NoUpds
        /\ graph = [i \in Ids |-> NoFmt]
        /\ stops = {}
        /\ fmt = 0
        /\ formatStaged = FALSE
        /\ rebuild = {}
        /\ copied = Zero
        /\ free = Batch
        /\ sending = NoBatch
        /\ bat = [b \in Batch |-> Empty]
        /\ commands = << >>
        /\ returns = << >>
        /\ held = << >>
        /\ pending = NoBatch
        /\ mfmt = 0
        /\ slot = {}
        /\ ramp = [i \in Ids |-> NoBatch]
        /\ rendered = {}
        /\ vvalue = [v \in Voices |-> 0]
        /\ vcurve = [v \in Voices |-> 0]
        /\ born = {}
        /\ frees = [v \in Voices |-> 0]
        /\ consumerFrees = {}
        /\ edits = 0
        (* Process player *)
        /\ pf = 0
        (* Process editor *)
        /\ ei = 0
        /\ ef = 0
        /\ pc = [self \in ProcSet |-> CASE self = "player" -> "Play"
                                        [] self = "stopper" -> "Stop"
                                        [] self = "editor" -> "Edit"
                                        [] self = "publisher" -> "Publish"
                                        [] self = "mixer" -> "Block"
                                        [] self = "host" -> "ApplyPending"]

Play == /\ pc["player"] = "Play"
        /\ lastId < Instances
        /\ pf' = fmt
        /\ pc' = [pc EXCEPT !["player"] = "StagePlay"]
        /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                        update, graph, stops, fmt, formatStaged, rebuild, 
                        copied, free, sending, bat, commands, returns, held, 
                        pending, mfmt, slot, ramp, rendered, vvalue, vcurve, 
                        born, frees, consumerFrees, edits, ei, ef >>

StagePlay == /\ pc["player"] = "StagePlay"
             /\ IF pf /= fmt
                   THEN /\ pc' = [pc EXCEPT !["player"] = "Play"]
                        /\ UNCHANGED << lastId, live, staged, graph, born, pf >>
                   ELSE /\ lastId' = lastId + 1
                        /\ live' = (live \cup {lastId'})
                        /\ staged' = (staged \cup {<<lastId', pf>>})
                        /\ born' = (born \cup {<<lastId', pf>>})
                        /\ graph' = [graph EXCEPT ![lastId'] = pf]
                        /\ pf' = 0
                        /\ pc' = [pc EXCEPT !["player"] = "Play"]
             /\ UNCHANGED << sent, value, dirty, curve, update, stops, fmt, 
                             formatStaged, rebuild, copied, free, sending, bat, 
                             commands, returns, held, pending, mfmt, slot, 
                             ramp, rendered, vvalue, vcurve, frees, 
                             consumerFrees, edits, ei, ef >>

player == Play \/ StagePlay

Stop == /\ pc["stopper"] = "Stop"
        /\ \E i \in live:
             /\ live' = live \ {i}
             /\ frees' = [v \in Voices |-> IF v \in Of(staged, i) THEN frees[v] + 1 ELSE frees[v]]
             /\ vvalue' = [v \in Voices |-> IF v \in Of(staged, i) THEN 0 ELSE vvalue[v]]
             /\ vcurve' = [v \in Voices |-> IF v \in Of(staged, i) THEN 0 ELSE vcurve[v]]
             /\ staged' = staged \ Of(staged, i)
             /\ stops' = (IF i \in sent THEN stops \cup {i} ELSE stops)
             /\ sent' = sent \ {i}
             /\ value' = [value EXCEPT ![i] = 0]
             /\ dirty' = dirty \ {i}
             /\ curve' = [curve EXCEPT ![i] = 0]
             /\ update' = [update EXCEPT ![i] = NoUpd]
             /\ graph' = [graph EXCEPT ![i] = NoFmt]
        /\ pc' = [pc EXCEPT !["stopper"] = "Stop"]
        /\ UNCHANGED << lastId, fmt, formatStaged, rebuild, copied, free, 
                        sending, bat, commands, returns, held, pending, mfmt, 
                        slot, ramp, rendered, born, consumerFrees, edits, pf, 
                        ei, ef >>

stopper == Stop

Edit == /\ pc["editor"] = "Edit"
        /\ edits < MaxEdits /\ live /= {}
        /\ \E i \in live:
             \/ /\ edits' = edits + 1
                /\ value' = [value EXCEPT ![i] = edits']
                /\ vvalue' = [v \in Voices |-> IF v \in Of(staged, i) THEN edits' ELSE vvalue[v]]
                /\ dirty' = (IF Of(staged, i) = {} THEN dirty \cup {i} ELSE dirty \ {i})
                /\ pc' = [pc EXCEPT !["editor"] = "Edit"]
                /\ UNCHANGED <<ei, ef>>
             \/ /\ ei' = i
                /\ ef' = (IF graph[i] = NoFmt THEN fmt ELSE graph[i])
                /\ pc' = [pc EXCEPT !["editor"] = "Commit"]
                /\ UNCHANGED <<value, dirty, vvalue, edits>>
        /\ UNCHANGED << lastId, live, staged, sent, curve, update, graph, 
                        stops, fmt, formatStaged, rebuild, copied, free, 
                        sending, bat, commands, returns, held, pending, mfmt, 
                        slot, ramp, rendered, vcurve, born, frees, 
                        consumerFrees, pf >>

Commit == /\ pc["editor"] = "Commit"
          /\ IF ei \in live /\ ef /= fmt
                THEN /\ pc' = [pc EXCEPT !["editor"] = "Again"]
                     /\ UNCHANGED << curve, update, vcurve, edits >>
                ELSE /\ IF ei \in live
                           THEN /\ edits' = edits + 1
                                /\ curve' = [curve EXCEPT ![ei] = edits']
                                /\ IF Of(staged, ei) /= {}
                                      THEN /\ Assert(\A v \in Of(staged, ei) : v[2] = ef, 
                                                     "Failure of assertion at line 248, column 17.")
                                           /\ vcurve' = [v \in Voices |-> IF v \in Of(staged, ei) THEN edits' ELSE vcurve[v]]
                                           /\ UNCHANGED update
                                      ELSE /\ update' = [update EXCEPT ![ei] = <<edits', ef>>]
                                           /\ UNCHANGED vcurve
                           ELSE /\ TRUE
                                /\ UNCHANGED << curve, update, vcurve, edits >>
                     /\ pc' = [pc EXCEPT !["editor"] = "Reset"]
          /\ UNCHANGED << lastId, live, staged, sent, value, dirty, graph, 
                          stops, fmt, formatStaged, rebuild, copied, free, 
                          sending, bat, commands, returns, held, pending, mfmt, 
                          slot, ramp, rendered, vvalue, born, frees, 
                          consumerFrees, pf, ei, ef >>

Again == /\ pc["editor"] = "Again"
         /\ IF ei \in live
               THEN /\ ef' = (IF graph[ei] = NoFmt THEN fmt ELSE graph[ei])
                    /\ pc' = [pc EXCEPT !["editor"] = "Commit"]
               ELSE /\ pc' = [pc EXCEPT !["editor"] = "Reset"]
                    /\ ef' = ef
         /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                         update, graph, stops, fmt, formatStaged, rebuild, 
                         copied, free, sending, bat, commands, returns, held, 
                         pending, mfmt, slot, ramp, rendered, vvalue, vcurve, 
                         born, frees, consumerFrees, edits, pf, ei >>

Reset == /\ pc["editor"] = "Reset"
         /\ ei' = 0
         /\ ef' = 0
         /\ pc' = [pc EXCEPT !["editor"] = "Edit"]
         /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                         update, graph, stops, fmt, formatStaged, rebuild, 
                         copied, free, sending, bat, commands, returns, held, 
                         pending, mfmt, slot, ramp, rendered, vvalue, vcurve, 
                         born, frees, consumerFrees, edits, pf >>

editor == Edit \/ Commit \/ Again \/ Reset

Publish == /\ pc["publisher"] = "Publish"
           /\ IF fmt < MaxFlips
                 THEN /\ \/ /\ pc' = [pc EXCEPT !["publisher"] = "Flip"]
                         \/ /\ TRUE
                            /\ pc' = [pc EXCEPT !["publisher"] = "Collect"]
                 ELSE /\ pc' = [pc EXCEPT !["publisher"] = "Collect"]
           /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                           update, graph, stops, fmt, formatStaged, rebuild, 
                           copied, free, sending, bat, commands, returns, held, 
                           pending, mfmt, slot, ramp, rendered, vvalue, vcurve, 
                           born, frees, consumerFrees, edits, pf, ei, ef >>

Collect == /\ pc["publisher"] = "Collect"
           /\ IF returns /= << >>
                 THEN /\ LET b == Head(returns) IN
                           LET left == bat[b].plays \cup bat[b].replaces \cup bat[b].retired IN
                             /\ returns' = Tail(returns)
                             /\ frees' = [v \in Voices |-> IF v \in left THEN frees[v] + 1 ELSE frees[v]]
                             /\ vvalue' = [v \in Voices |-> IF v \in left THEN 0 ELSE vvalue[v]]
                             /\ vcurve' = [v \in Voices |-> IF v \in left THEN 0 ELSE vcurve[v]]
                             /\ bat' = [bat EXCEPT ![b] = Empty]
                             /\ free' = (free \cup {b})
                      /\ pc' = [pc EXCEPT !["publisher"] = "Collect"]
                 ELSE /\ pc' = [pc EXCEPT !["publisher"] = "Stage"]
                      /\ UNCHANGED << free, bat, returns, vvalue, vcurve, 
                                      frees >>
           /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                           update, graph, stops, fmt, formatStaged, rebuild, 
                           copied, sending, commands, held, pending, mfmt, 
                           slot, ramp, rendered, born, consumerFrees, edits, 
                           pf, ei, ef >>

Stage == /\ pc["publisher"] = "Stage"
         /\ IF free = {}
               THEN /\ pc' = [pc EXCEPT !["publisher"] = "Defer"]
                    /\ UNCHANGED << staged, sent, dirty, update, stops, 
                                    formatStaged, free, sending, bat >>
               ELSE /\ IF free /= Batch /\ staged = {} /\ stops = {} /\ dirty = {} /\ update = NoUpds /\ ~formatStaged
                          THEN /\ TRUE
                               /\ pc' = [pc EXCEPT !["publisher"] = "Publish"]
                               /\ UNCHANGED << staged, sent, dirty, update, 
                                               stops, formatStaged, free, 
                                               sending, bat >>
                          ELSE /\ Assert(\A i \in live : graph[i] /= NoFmt, 
                                         "Failure of assertion at line 316, column 13.")
                               /\ LET b == CHOOSE c \in free : TRUE IN
                                    /\ free' = free \ {b}
                                    /\ sending' = b
                                    /\ bat' = [bat EXCEPT ![b] = [plays |-> {v \in staged : v[1] \notin sent},
                                                                  replaces |-> {v \in staged : v[1] \in sent},
                                                                  stops |-> stops,
                                                                  retired |-> {},
                                                                  changes |-> [i \in Ids |-> IF i \in dirty THEN value[i] ELSE 0],
                                                                  curves |-> update,
                                                                  format |-> formatStaged]]
                                    /\ sent' = (sent \cup IdsOf(staged))
                                    /\ staged' = {}
                                    /\ stops' = {}
                                    /\ dirty' = {}
                                    /\ update' = NoUpds
                                    /\ formatStaged' = FALSE
                               /\ pc' = [pc EXCEPT !["publisher"] = "Push"]
         /\ UNCHANGED << lastId, live, value, curve, graph, fmt, rebuild, 
                         copied, commands, returns, held, pending, mfmt, slot, 
                         ramp, rendered, vvalue, vcurve, born, frees, 
                         consumerFrees, edits, pf, ei, ef >>

Defer == /\ pc["publisher"] = "Defer"
         /\ TRUE
         /\ pc' = [pc EXCEPT !["publisher"] = "Publish"]
         /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                         update, graph, stops, fmt, formatStaged, rebuild, 
                         copied, free, sending, bat, commands, returns, held, 
                         pending, mfmt, slot, ramp, rendered, vvalue, vcurve, 
                         born, frees, consumerFrees, edits, pf, ei, ef >>

Push == /\ pc["publisher"] = "Push"
        /\ Assert(Len(commands) < Batches, 
                  "Failure of assertion at line 336, column 13.")
        /\ commands' = Append(commands, sending)
        /\ sending' = NoBatch
        /\ pc' = [pc EXCEPT !["publisher"] = "Publish"]
        /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                        update, graph, stops, fmt, formatStaged, rebuild, 
                        copied, free, bat, returns, held, pending, mfmt, slot, 
                        ramp, rendered, vvalue, vcurve, born, frees, 
                        consumerFrees, edits, pf, ei, ef >>

Flip == /\ pc["publisher"] = "Flip"
        /\ fmt' = fmt + 1
        /\ rebuild' = live
        /\ copied' = curve
        /\ frees' = [v \in Voices |-> IF v \in staged THEN frees[v] + 1 ELSE frees[v]]
        /\ vvalue' = [v \in Voices |-> IF v \in staged THEN 0 ELSE vvalue[v]]
        /\ vcurve' = [v \in Voices |-> IF v \in staged THEN 0 ELSE vcurve[v]]
        /\ staged' = {}
        /\ update' = NoUpds
        /\ graph' = [i \in Ids |-> NoFmt]
        /\ formatStaged' = TRUE
        /\ pc' = [pc EXCEPT !["publisher"] = "Attach"]
        /\ UNCHANGED << lastId, live, sent, value, dirty, curve, stops, free, 
                        sending, bat, commands, returns, held, pending, mfmt, 
                        slot, ramp, rendered, born, consumerFrees, edits, pf, 
                        ei, ef >>

Attach == /\ pc["publisher"] = "Attach"
          /\ LET keep == rebuild \cap live IN
               LET new == {<<i, fmt>> : i \in rebuild \cap live} IN
                 /\ Assert(\A i \in keep : Of(staged, i) = {}, 
                           "Failure of assertion at line 279, column 21.")
                 /\ Assert(\A i \in keep : update[i] /= NoUpd => update[i][2] = fmt, 
                           "Failure of assertion at line 280, column 21.")
                 /\ vvalue' = [v \in Voices |-> IF v \in new THEN value[v[1]] ELSE vvalue[v]]
                 /\ vcurve' =       [v \in Voices |->
                              IF v \notin new THEN vcurve[v]
                              ELSE IF update[v[1]] = NoUpd THEN copied[v[1]] ELSE update[v[1]][1]]
                 /\ staged' = (staged \cup new)
                 /\ born' = (born \cup new)
                 /\ dirty' = dirty \ keep
                 /\ update' = [i \in Ids |-> IF i \in keep THEN NoUpd ELSE update[i]]
                 /\ graph' = [i \in Ids |-> IF i \in keep THEN fmt ELSE graph[i]]
          /\ rebuild' = {}
          /\ copied' = Zero
          /\ pc' = [pc EXCEPT !["publisher"] = "Collect"]
          /\ UNCHANGED << lastId, live, sent, value, curve, stops, fmt, 
                          formatStaged, free, sending, bat, commands, returns, 
                          held, pending, mfmt, slot, ramp, rendered, frees, 
                          consumerFrees, edits, pf, ei, ef >>

publisher == Publish \/ Collect \/ Stage \/ Defer \/ Push \/ Flip \/ Attach

Block == /\ pc["mixer"] = "Block"
         /\ pc' = [pc EXCEPT !["mixer"] = "Take"]
         /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                         update, graph, stops, fmt, formatStaged, rebuild, 
                         copied, free, sending, bat, commands, returns, held, 
                         pending, mfmt, slot, ramp, rendered, vvalue, vcurve, 
                         born, frees, consumerFrees, edits, pf, ei, ef >>

Take == /\ pc["mixer"] = "Take"
        /\ IF pending = NoBatch /\ commands /= << >>
              THEN /\ LET b == Head(commands) IN
                        /\ commands' = Tail(commands)
                        /\ IF bat[b].format
                              THEN /\ pending' = b
                                   /\ UNCHANGED << bat, held, slot, ramp, 
                                                   rendered, vvalue, vcurve >>
                              ELSE /\ Assert(\A i \in bat[b].stops : Of(slot, i) /= {} /\ ramp[i] = NoBatch, 
                                             "Failure of assertion at line 162, column 5 of macro called at line 354, column 21.")
                                   /\ Assert(\A i \in Ids : bat[b].changes[i] /= 0 => Of(Now(b), i) /= {}, 
                                             "Failure of assertion at line 163, column 5 of macro called at line 354, column 21.")
                                   /\ Assert(   \A i \in Ids : bat[b].curves[i] /= NoUpd =>
                                             Of(Now(b), i) /= {} /\ \A v \in Of(Now(b), i) : v[2] = bat[b].curves[i][2], 
                                             "Failure of assertion at line 164, column 5 of macro called at line 354, column 21.")
                                   /\ ramp' = [i \in Ids |-> IF Of(slot \ Gone(b), i) /= {} /\ i \in bat[b].stops THEN b ELSE ramp[i]]
                                   /\ rendered' = ((rendered \cap Now(b)) \cup {v \in Swapped(b) : Of(Old(b), v[1]) \cap rendered /= {}})
                                   /\ vvalue' =       [v \in Voices |-> IF v \in Gone(b) \cup Old(b) THEN 0
                                                ELSE IF v \in Now(b) /\ bat[b].changes[v[1]] /= 0 THEN bat[b].changes[v[1]] ELSE vvalue[v]]
                                   /\ vcurve' =       [v \in Voices |-> IF v \in Gone(b) \cup Old(b) THEN 0
                                                ELSE IF v \in Now(b) /\ bat[b].curves[v[1]] /= NoUpd THEN bat[b].curves[v[1]][1] ELSE vcurve[v]]
                                   /\ slot' = Now(b)
                                   /\ bat' = [bat EXCEPT ![b] = [Empty EXCEPT !.replaces = (bat[b].replaces \ Swapped(b)) \cup Old(b), !.retired = Gone(b)]]
                                   /\ held' = Append(held, b)
                                   /\ UNCHANGED pending
                   /\ pc' = [pc EXCEPT !["mixer"] = "Take"]
              ELSE /\ pc' = [pc EXCEPT !["mixer"] = "Render"]
                   /\ UNCHANGED << bat, commands, held, pending, slot, ramp, 
                                   rendered, vvalue, vcurve >>
        /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                        update, graph, stops, fmt, formatStaged, rebuild, 
                        copied, free, sending, returns, mfmt, born, frees, 
                        consumerFrees, edits, pf, ei, ef >>

Render == /\ pc["mixer"] = "Render"
          /\ bat' = [b \in Batch |-> [bat[b] EXCEPT !.retired = @ \cup {v \in slot : ramp[v[1]] = b}]]
          /\ vvalue' = [v \in Voices |-> IF v \in slot /\ ramp[v[1]] /= NoBatch THEN 0 ELSE vvalue[v]]
          /\ vcurve' = [v \in Voices |-> IF v \in slot /\ ramp[v[1]] /= NoBatch THEN 0 ELSE vcurve[v]]
          /\ slot' = {v \in slot : ramp[v[1]] = NoBatch}
          /\ rendered' = {v \in slot' : ramp[v[1]] = NoBatch}
          /\ ramp' = [i \in Ids |-> NoBatch]
          /\ pc' = [pc EXCEPT !["mixer"] = "Return"]
          /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                          update, graph, stops, fmt, formatStaged, rebuild, 
                          copied, free, sending, commands, returns, held, 
                          pending, mfmt, born, frees, consumerFrees, edits, pf, 
                          ei, ef >>

Return == /\ pc["mixer"] = "Return"
          /\ IF held /= << >>
                THEN /\ Assert(Len(returns) < Batches, 
                               "Failure of assertion at line 369, column 13.")
                     /\ returns' = Append(returns, Head(held))
                     /\ held' = Tail(held)
                     /\ pc' = [pc EXCEPT !["mixer"] = "Return"]
                ELSE /\ pc' = [pc EXCEPT !["mixer"] = "Block"]
                     /\ UNCHANGED << returns, held >>
          /\ UNCHANGED << lastId, live, staged, sent, value, dirty, curve, 
                          update, graph, stops, fmt, formatStaged, rebuild, 
                          copied, free, sending, bat, commands, pending, mfmt, 
                          slot, ramp, rendered, vvalue, vcurve, born, frees, 
                          consumerFrees, edits, pf, ei, ef >>

mixer == Block \/ Take \/ Render \/ Return

ApplyPending == /\ pc["host"] = "ApplyPending"
                /\ pending /= NoBatch /\ pc["mixer"] = "Block"
                /\ mfmt' = mfmt + 1
                /\ Assert(\A i \in bat[pending].stops : Of(slot, i) /= {} /\ ramp[i] = NoBatch, 
                          "Failure of assertion at line 162, column 5 of macro called at line 384, column 9.")
                /\ Assert(\A i \in Ids : bat[pending].changes[i] /= 0 => Of(Now(pending), i) /= {}, 
                          "Failure of assertion at line 163, column 5 of macro called at line 384, column 9.")
                /\ Assert(   \A i \in Ids : bat[pending].curves[i] /= NoUpd =>
                          Of(Now(pending), i) /= {} /\ \A v \in Of(Now(pending), i) : v[2] = bat[pending].curves[i][2], 
                          "Failure of assertion at line 164, column 5 of macro called at line 384, column 9.")
                /\ ramp' = [i \in Ids |-> IF Of(slot \ Gone(pending), i) /= {} /\ i \in bat[pending].stops THEN pending ELSE ramp[i]]
                /\ rendered' = ((rendered \cap Now(pending)) \cup {v \in Swapped(pending) : Of(Old(pending), v[1]) \cap rendered /= {}})
                /\ vvalue' =       [v \in Voices |-> IF v \in Gone(pending) \cup Old(pending) THEN 0
                             ELSE IF v \in Now(pending) /\ bat[pending].changes[v[1]] /= 0 THEN bat[pending].changes[v[1]] ELSE vvalue[v]]
                /\ vcurve' =       [v \in Voices |-> IF v \in Gone(pending) \cup Old(pending) THEN 0
                             ELSE IF v \in Now(pending) /\ bat[pending].curves[v[1]] /= NoUpd THEN bat[pending].curves[v[1]][1] ELSE vcurve[v]]
                /\ slot' = Now(pending)
                /\ bat' = [bat EXCEPT ![pending] = [Empty EXCEPT !.replaces = (bat[pending].replaces \ Swapped(pending)) \cup Old(pending), !.retired = Gone(pending)]]
                /\ held' = Append(held, pending)
                /\ pending' = NoBatch
                /\ pc' = [pc EXCEPT !["host"] = "ApplyPending"]
                /\ UNCHANGED << lastId, live, staged, sent, value, dirty, 
                                curve, update, graph, stops, fmt, formatStaged, 
                                rebuild, copied, free, sending, commands, 
                                returns, born, frees, consumerFrees, edits, pf, 
                                ei, ef >>

host == ApplyPending

Next == player \/ stopper \/ editor \/ publisher \/ mixer \/ host

Spec == /\ Init /\ [][Next]_vars
        /\ WF_vars(publisher)
        /\ WF_vars(mixer)
        /\ SF_vars(host)

\* END TRANSLATION
=============================================================================
