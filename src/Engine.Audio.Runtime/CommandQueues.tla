--------------------------- MODULE CommandQueues ---------------------------
(* Model of the command and return queues of src/Engine.Audio.Runtime:
   CommandBatch.ccm, Playback.cpp (play, stop, collect, send) and Mixer.cpp
   (render, apply). The caller and publisher processes are the producer side,
   the mixer process is the consumer (device thread). play and stop may run
   while publish runs, so they are their own process.
   Folded: each locked section of Playback::_mtx is one step, as are the two
   sections of play (the reservation is only a count); what a thread does to a
   batch or voice that only it can reach is merged with the ring operation
   that handed it over. Not modelled: parameter changes, block timings and
   latency, the voice limit and the mixer's slot count.
   Run: java -cp tla2tools.jar pcal.trans CommandQueues.tla
        java -cp tla2tools.jar tlc2.TLC -workers 4 CommandQueues.tla       *)
EXTENDS Naturals, Sequences, FiniteSets, TLC

CONSTANTS Batches, Instances
Batch == 1..Batches
Ids == 1..Instances
NoBatch == 0
Empty == [plays |-> {}, stops |-> {}, retired |-> {}]
Range(s) == {s[k] : k \in DOMAIN s}

(* --algorithm CommandQueues
variables
    lastId = 0,                         \* Playback::_lastId
    live = {},                          \* ids in Playback::_instances
    staged = {},                        \* instances that still hold their voice
    stops = {},                         \* Playback::_stops
    free = Batch,                       \* Playback::_free
    sending = NoBatch,                  \* the batch local to Playback::send
    bat = [b \in Batch |-> Empty],      \* voices in plays and Stop::retired, ids in stops
    commands = << >>,                   \* CommandQueues::commands
    returns = << >>,                    \* CommandQueues::returns
    held = << >>,                       \* Mixer::_batches
    slot = {},                          \* voices in Mixer::_slots
    ramp = [i \in Ids |-> NoBatch],     \* Slot::stop, as the batch it points into
    rendered = {},                      \* Voice::position > 0
    frees = [i \in Ids |-> 0],
    consumerFrees = {};

define
    Stopped(i) == i <= lastId /\ i \notin live
    Unsent == ({sending} \ {NoBatch}) \cup Range(commands)

    BatchOwned ==
        \A b \in Batch :
              Cardinality({x \in {"free"} : b \in free})
            + Cardinality({x \in {"sending"} : b = sending})
            + Cardinality({k \in DOMAIN commands : commands[k] = b})
            + Cardinality({k \in DOMAIN held : held[k] = b})
            + Cardinality({k \in DOMAIN returns : returns[k] = b}) = 1
    Owners(i) ==
          {<<"staged", NoBatch>> : x \in staged \cap {i}}
        \cup {<<"slot", NoBatch>> : x \in slot \cap {i}}
        \cup {<<"plays", b>> : b \in {c \in Batch : i \in bat[c].plays}}
        \cup {<<"retired", b>> : b \in {c \in Batch : i \in bat[c].retired}}
    VoiceOwned ==
        \A i \in Ids : Cardinality(Owners(i)) = IF i <= lastId /\ frees[i] = 0 THEN 1 ELSE 0
    FreedOnce == \A i \in Ids : frees[i] <= 1
    OnlyProducerFrees == consumerFrees = {}
    NoPlayLost ==
        \A i \in live :
            /\ frees[i] = 0
            /\ i \in staged \cup slot \/ \E b \in Unsent : i \in bat[b].plays
    NoStopLost ==
        \A i \in Ids : (Stopped(i) /\ frees[i] = 0) =>
            \/ i \in stops
            \/ \E b \in Unsent : i \in bat[b].stops
            \/ ramp[i] \in Range(held)
            \/ \E b \in Range(held) \cup Range(returns) : i \in bat[b].retired
    \* The mixer writes Stop::retired through Slot::stop only while it holds the batch
    RampHeld == \A i \in Ids : ramp[i] /= NoBatch => ramp[i] \in Range(held)

    StoppedIsFreed == \A i \in Ids : Stopped(i) ~> frees[i] = 1
end define;

process caller = "caller"
begin
Call:
    while TRUE do
        either                                  \* play()
            await lastId < Instances;
            lastId := lastId + 1;
            live := live \cup {lastId};
            staged := staged \cup {lastId};
        or                                      \* stop(); unknown ids change nothing
            with i \in live do
                live := live \ {i};
                if i \in staged then            \* never sent: freed with the record
                    staged := staged \ {i};
                    frees[i] := frees[i] + 1;
                else
                    stops := stops \cup {i};
                end if;
            end with;
        end either;
    end while;
end process;

fair process publisher = "publisher"
begin
Publish:
    while TRUE do
    Collect:                                    \* returns.try_pop, reset frees what is left in the batch
        if returns /= << >> then
            with b = Head(returns) do
                returns := Tail(returns);
                frees := [i \in Ids |-> IF i \in bat[b].plays \cup bat[b].retired THEN frees[i] + 1 ELSE frees[i]];
                bat[b] := Empty;
                free := free \cup {b};
            end with;
            goto Collect;
        end if;
    Stage:                                      \* send(): _mtx.locked(...)
        if free = {} then
        Defer:                                  \* everything stays staged
            skip;
        elsif free /= Batch /\ staged = {} /\ stops = {} /\ dirty = {} /\ update = NoUpds /\ ~formatStaged then
            skip;                       \* nothing staged and a batch in flight
        else
            with b \in free do
                free := free \ {b};
                sending := b;
                bat[b] := [plays |-> staged, stops |-> stops, retired |-> {}];
                staged := {};
                stops := {};
            end with;
        Push:                                   \* commands.try_push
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
    Take:                                       \* commands.try_pop + apply(): stops, then plays
        if commands /= << >> then
            with b = Head(commands) do
                commands := Tail(commands);
                assert \A i \in bat[b].stops : i \in slot /\ ramp[i] = NoBatch;
                ramp := [i \in Ids |-> IF i \in bat[b].stops \cap rendered THEN b ELSE ramp[i]];
                slot := (slot \ (bat[b].stops \ rendered)) \cup bat[b].plays;
                bat[b] := [bat[b] EXCEPT !.plays = {}, !.retired = bat[b].stops \ rendered];
                held := Append(held, b);
            end with;
            goto Take;
        end if;
    Render:                                     \* render all voices, retire the ramped ones
        bat := [b \in Batch |-> [bat[b] EXCEPT !.retired = @ \cup {i \in Ids : ramp[i] = b}]];
        slot := slot \ {i \in Ids : ramp[i] /= NoBatch};
        rendered := rendered \cup slot;
        ramp := [i \in Ids |-> NoBatch];
    Return:                                     \* returns.try_push, oldest first
        if held /= << >> then
            assert Len(returns) < Batches;
            returns := Append(returns, Head(held));
            held := Tail(held);
            goto Return;
        end if;
    end while;
end process;

end algorithm; *)
\* BEGIN TRANSLATION (chksum(pcal) = "c00603ab" /\ chksum(tla) = "6b3a42ff")
VARIABLES lastId, live, staged, stops, free, sending, bat, commands, returns, 
          held, slot, ramp, rendered, frees, consumerFrees, pc

(* define statement *)
Stopped(i) == i <= lastId /\ i \notin live
Unsent == ({sending} \ {NoBatch}) \cup Range(commands)

BatchOwned ==
    \A b \in Batch :
          Cardinality({x \in {"free"} : b \in free})
        + Cardinality({x \in {"sending"} : b = sending})
        + Cardinality({k \in DOMAIN commands : commands[k] = b})
        + Cardinality({k \in DOMAIN held : held[k] = b})
        + Cardinality({k \in DOMAIN returns : returns[k] = b}) = 1
Owners(i) ==
      {<<"staged", NoBatch>> : x \in staged \cap {i}}
    \cup {<<"slot", NoBatch>> : x \in slot \cap {i}}
    \cup {<<"plays", b>> : b \in {c \in Batch : i \in bat[c].plays}}
    \cup {<<"retired", b>> : b \in {c \in Batch : i \in bat[c].retired}}
VoiceOwned ==
    \A i \in Ids : Cardinality(Owners(i)) = IF i <= lastId /\ frees[i] = 0 THEN 1 ELSE 0
FreedOnce == \A i \in Ids : frees[i] <= 1
OnlyProducerFrees == consumerFrees = {}
NoPlayLost ==
    \A i \in live :
        /\ frees[i] = 0
        /\ i \in staged \cup slot \/ \E b \in Unsent : i \in bat[b].plays
NoStopLost ==
    \A i \in Ids : (Stopped(i) /\ frees[i] = 0) =>
        \/ i \in stops
        \/ \E b \in Unsent : i \in bat[b].stops
        \/ ramp[i] \in Range(held)
        \/ \E b \in Range(held) \cup Range(returns) : i \in bat[b].retired

RampHeld == \A i \in Ids : ramp[i] /= NoBatch => ramp[i] \in Range(held)

StoppedIsFreed == \A i \in Ids : Stopped(i) ~> frees[i] = 1


vars == << lastId, live, staged, stops, free, sending, bat, commands, returns, 
           held, slot, ramp, rendered, frees, consumerFrees, pc >>

ProcSet == {"caller"} \cup {"publisher"} \cup {"mixer"}

Init == (* Global variables *)
        /\ lastId = 0
        /\ live = {}
        /\ staged = {}
        /\ stops = {}
        /\ free = Batch
        /\ sending = NoBatch
        /\ bat = [b \in Batch |-> Empty]
        /\ commands = << >>
        /\ returns = << >>
        /\ held = << >>
        /\ slot = {}
        /\ ramp = [i \in Ids |-> NoBatch]
        /\ rendered = {}
        /\ frees = [i \in Ids |-> 0]
        /\ consumerFrees = {}
        /\ pc = [self \in ProcSet |-> CASE self = "caller" -> "Call"
                                        [] self = "publisher" -> "Publish"
                                        [] self = "mixer" -> "Block"]

Call == /\ pc["caller"] = "Call"
        /\ \/ /\ lastId < Instances
              /\ lastId' = lastId + 1
              /\ live' = (live \cup {lastId'})
              /\ staged' = (staged \cup {lastId'})
              /\ UNCHANGED <<stops, frees>>
           \/ /\ \E i \in live:
                   /\ live' = live \ {i}
                   /\ IF i \in staged
                         THEN /\ staged' = staged \ {i}
                              /\ frees' = [frees EXCEPT ![i] = frees[i] + 1]
                              /\ stops' = stops
                         ELSE /\ stops' = (stops \cup {i})
                              /\ UNCHANGED << staged, frees >>
              /\ UNCHANGED lastId
        /\ pc' = [pc EXCEPT !["caller"] = "Call"]
        /\ UNCHANGED << free, sending, bat, commands, returns, held, slot, 
                        ramp, rendered, consumerFrees >>

caller == Call

Publish == /\ pc["publisher"] = "Publish"
           /\ pc' = [pc EXCEPT !["publisher"] = "Collect"]
           /\ UNCHANGED << lastId, live, staged, stops, free, sending, bat, 
                           commands, returns, held, slot, ramp, rendered, 
                           frees, consumerFrees >>

Collect == /\ pc["publisher"] = "Collect"
           /\ IF returns /= << >>
                 THEN /\ LET b == Head(returns) IN
                           /\ returns' = Tail(returns)
                           /\ frees' = [i \in Ids |-> IF i \in bat[b].plays \cup bat[b].retired THEN frees[i] + 1 ELSE frees[i]]
                           /\ bat' = [bat EXCEPT ![b] = Empty]
                           /\ free' = (free \cup {b})
                      /\ pc' = [pc EXCEPT !["publisher"] = "Collect"]
                 ELSE /\ pc' = [pc EXCEPT !["publisher"] = "Stage"]
                      /\ UNCHANGED << free, bat, returns, frees >>
           /\ UNCHANGED << lastId, live, staged, stops, sending, commands, 
                           held, slot, ramp, rendered, consumerFrees >>

Stage == /\ pc["publisher"] = "Stage"
         /\ IF free = {}
               THEN /\ pc' = [pc EXCEPT !["publisher"] = "Defer"]
                    /\ UNCHANGED << staged, stops, free, sending, bat >>
               ELSE /\ \E b \in free:
                         /\ free' = free \ {b}
                         /\ sending' = b
                         /\ bat' = [bat EXCEPT ![b] = [plays |-> staged, stops |-> stops, retired |-> {}]]
                         /\ staged' = {}
                         /\ stops' = {}
                    /\ pc' = [pc EXCEPT !["publisher"] = "Push"]
         /\ UNCHANGED << lastId, live, commands, returns, held, slot, ramp, 
                         rendered, frees, consumerFrees >>

Defer == /\ pc["publisher"] = "Defer"
         /\ TRUE
         /\ pc' = [pc EXCEPT !["publisher"] = "Publish"]
         /\ UNCHANGED << lastId, live, staged, stops, free, sending, bat, 
                         commands, returns, held, slot, ramp, rendered, frees, 
                         consumerFrees >>

Push == /\ pc["publisher"] = "Push"
        /\ Assert(Len(commands) < Batches, 
                  "Failure of assertion at line 127, column 13.")
        /\ commands' = Append(commands, sending)
        /\ sending' = NoBatch
        /\ pc' = [pc EXCEPT !["publisher"] = "Publish"]
        /\ UNCHANGED << lastId, live, staged, stops, free, bat, returns, held, 
                        slot, ramp, rendered, frees, consumerFrees >>

publisher == Publish \/ Collect \/ Stage \/ Defer \/ Push

Block == /\ pc["mixer"] = "Block"
         /\ pc' = [pc EXCEPT !["mixer"] = "Take"]
         /\ UNCHANGED << lastId, live, staged, stops, free, sending, bat, 
                         commands, returns, held, slot, ramp, rendered, frees, 
                         consumerFrees >>

Take == /\ pc["mixer"] = "Take"
        /\ IF commands /= << >>
              THEN /\ LET b == Head(commands) IN
                        /\ commands' = Tail(commands)
                        /\ Assert(\A i \in bat[b].stops : i \in slot /\ ramp[i] = NoBatch, 
                                  "Failure of assertion at line 142, column 17.")
                        /\ ramp' = [i \in Ids |-> IF i \in bat[b].stops \cap rendered THEN b ELSE ramp[i]]
                        /\ slot' = ((slot \ (bat[b].stops \ rendered)) \cup bat[b].plays)
                        /\ bat' = [bat EXCEPT ![b] = [bat[b] EXCEPT !.plays = {}, !.retired = bat[b].stops \ rendered]]
                        /\ held' = Append(held, b)
                   /\ pc' = [pc EXCEPT !["mixer"] = "Take"]
              ELSE /\ pc' = [pc EXCEPT !["mixer"] = "Render"]
                   /\ UNCHANGED << bat, commands, held, slot, ramp >>
        /\ UNCHANGED << lastId, live, staged, stops, free, sending, returns, 
                        rendered, frees, consumerFrees >>

Render == /\ pc["mixer"] = "Render"
          /\ bat' = [b \in Batch |-> [bat[b] EXCEPT !.retired = @ \cup {i \in Ids : ramp[i] = b}]]
          /\ slot' = slot \ {i \in Ids : ramp[i] /= NoBatch}
          /\ rendered' = (rendered \cup slot')
          /\ ramp' = [i \in Ids |-> NoBatch]
          /\ pc' = [pc EXCEPT !["mixer"] = "Return"]
          /\ UNCHANGED << lastId, live, staged, stops, free, sending, commands, 
                          returns, held, frees, consumerFrees >>

Return == /\ pc["mixer"] = "Return"
          /\ IF held /= << >>
                THEN /\ Assert(Len(returns) < Batches, 
                               "Failure of assertion at line 157, column 13.")
                     /\ returns' = Append(returns, Head(held))
                     /\ held' = Tail(held)
                     /\ pc' = [pc EXCEPT !["mixer"] = "Return"]
                ELSE /\ pc' = [pc EXCEPT !["mixer"] = "Block"]
                     /\ UNCHANGED << returns, held >>
          /\ UNCHANGED << lastId, live, staged, stops, free, sending, bat, 
                          commands, slot, ramp, rendered, frees, consumerFrees >>

mixer == Block \/ Take \/ Render \/ Return

Next == caller \/ publisher \/ mixer

Spec == /\ Init /\ [][Next]_vars
        /\ WF_vars(publisher)
        /\ WF_vars(mixer)

\* END TRANSLATION 
=============================================================================
