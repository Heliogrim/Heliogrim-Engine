---------------------------- MODULE OutputDriver ----------------------------
(* Model of the output driver in src/Engine.Audio.Runtime: OutputDriver.cpp
   (step, render, applyFormat, open, lose, closePreferred, renderOnPreferred,
   renderOnFallback), with Playback.cpp (requestRate, beginRebuild, attach,
   send) and Mixer.cpp (render holds back a batch with a format, applyPending)
   as far as they carry a sample rate.
   The command queue is a FIFO of the formats of the batches that have one.
   That batches arrive in order and exactly once is proven in
   CommandQueues.tla and not repeated here.

   Folded, and why that is allowed. The device thread shares two things with
   the producer: the pop of the command queue and the store of the wished rate.
   A step is cut into labels so that each holds at most one of them:
     first    renderOnFallback and the first open (one store)
     render   wait, acquire, fill (at most one pop), release, lose
     apply    applyPending and the format rule (at most one open, one store)
     changes  default change or reopen (at most one open, one store)
   Everything else in a label is state of the device thread only. A default
   change between takeDefaultChanged and the open inside `open` is the same as
   one right after it. rebuildForDevice reads the wish once and nothing on the
   device sees it before publish, so beginRebuild, build and attach are one
   step. rebuildForDevice and publish are two processes without local state,
   which allows every order the one producer thread can take.

   Not modelled: a null preferred device, channel counts, BlockAdapter,
   `state` and logging, leaveThread and wake, `_played`, `_openedAt` and the
   clock (the interval "has passed" or not, freely), batches without a format,
   the way back of a batch (it is free once applied), memory orders.

   Fairness (LiveSpec). Weak on the device thread, rebuildForDevice and
   publish: the device wait returns every period, also without the preferred
   device, and the producer runs every frame. Strong on the pop of a fill:
   a fill may render no block, but a running device needs one within finitely
   many fills. Strong on a successful reopen: the interval passes, and the
   environment can fail only boundedly often. The environment has no fairness.

   Bounds checked (OutputDriver.cfg, safety and liveness): 2 rates, 3 batches,
   3 losses, 2 failed opens, 1 unsupported format, 3 default changes, 3 rate
   changes of the device.
   Run: java -cp tla2tools.jar pcal.trans -nocfg OutputDriver.tla
        java -cp tla2tools.jar tlc2.TLC -workers 4 OutputDriver.tla *)
EXTENDS Naturals, Sequences

CONSTANTS Cap, Losses, FailedOpens, Unsupported, DefaultChanges, RateChanges

Rate == {0, 1}                  \* 0 is the mixer's rate at the start
None == 2

(* The device thread and the environment, as one record x. The operators are
   the functions of OutputDriver.cpp. *)

Fallback(x) == [x EXCEPT !.null = TRUE, !.nullRate = x.mix]

Close(x) ==
    LET y == [x EXCEPT !.open = FALSE, !.pref = "closed"]
    IN IF x.pref = "playing" THEN Fallback(y) ELSE y

Lose(x) == Close([x EXCEPT !.losses = @ - 1, !.calm = FALSE])

\* renderOnPreferred; ok is the result of `start`
Start(x, ok) ==
    LET y == [x EXCEPT !.null = FALSE, !.pref = "playing"]
    IN IF ok THEN y ELSE Lose(y)

Starts(x) == {TRUE} \cup (IF x.losses > 0 THEN {FALSE} ELSE {})

Outcomes(x) ==
    {"ok"} \cup (IF x.fails > 0 THEN {"failed"} ELSE {})
           \cup (IF x.unsupported > 0 THEN {"unsupported"} ELSE {})
           \cup (IF x.losses > 0 /\ x.devRate = x.mix THEN {"startLost"} ELSE {})

Open(x, o) ==
    LET y == [x EXCEPT !.changed = FALSE, !.twice = @ \/ x.open]
    IN CASE o = "failed" -> [y EXCEPT !.fails = @ - 1]
         [] o = "unsupported" -> [y EXCEPT !.unsupported = @ - 1]
         [] OTHER ->
              LET z == [y EXCEPT !.open = TRUE, !.pref = "waiting", !.rate = y.devRate,
                                 !.wish = y.devRate]          \* requestRate
              IN IF z.rate = z.mix THEN Start(z, o = "ok") ELSE z

\* applyFormat: applyPending and the rule for the preferred device
Applied(x) ==
    [x EXCEPT !.mix = x.pending, !.pending = None,
              !.flips = IF x.pending # x.mix /\ @ < 2 THEN @ + 1 ELSE @]

(* --algorithm OutputDriver
variables
    d \in {[mix |-> 0,              \* Mixer::_format
            pending |-> None,       \* Mixer::_pending
            wish |-> 0,             \* Playback::_wishedRate
            pref |-> "closed",      \* _preferredState
            open |-> FALSE,         \* the preferred device itself
            rate |-> 0,             \* _format of the preferred device
            null |-> FALSE,         \* the null device runs
            nullRate |-> 0,
            devRate |-> r,          \* what the next open returns
            changed |-> FALSE,      \* what takeDefaultChanged returns
            losses |-> Losses, fails |-> FailedOpens, unsupported |-> Unsupported,
            defaults |-> DefaultChanges, rates |-> RateChanges,
            twice |-> FALSE,        \* opened while open
            calm |-> FALSE,         \* see SettledStays
            flips |-> 0] : r \in Rate},     \* rate changes of the mixer, up to 2
    queue = << >>,                  \* CommandQueues::commands
    efmt = 0,                       \* Playback::_format
    staged = FALSE;                 \* Playback::_formatStaged

define
    Free == Cap - Len(queue) - (IF d.pending = None THEN 0 ELSE 1)
    Settled == d.pref = "playing" /\ queue = << >> /\ d.pending = None /\ ~staged
end define;

fair process device = "device"
begin
first:
    with o \in Outcomes(Fallback(d)) do
        d := Open(Fallback(d), o);
    end with;
render:     \* also the point between two steps
    with pop \in {FALSE} \cup (IF queue # << >> /\ d.pending = None THEN {TRUE} ELSE {}),
         lost \in {"no"} \cup (IF d.pref = "playing" /\ d.losses > 0
                               THEN {"beforeFill", "atRelease"} ELSE {}) do
        if lost = "beforeFill" then      \* wait or acquire
            d := Lose(d);
        else
            with x = IF pop THEN [d EXCEPT !.pending = Head(queue)] ELSE d do
                d := IF lost = "atRelease" THEN Lose(x) ELSE x;
            end with;
            if pop then
                queue := Tail(queue);
            end if;
        end if;
    end with;
apply:
    if d.pending # None then
        if d.pref = "playing" /\ d.pending = d.rate then
            d := Applied(d);
        elsif d.pref = "playing" then
            with x = Close(Applied(d)), o \in Outcomes(x) do
                d := Open(x, o);
            end with;
        elsif d.pref = "waiting" /\ d.pending = d.rate then
            with ok \in Starts(d) do
                d := Start(Applied(d), ok);
            end with;
        else
            d := Fallback(Applied(d));
        end if;
    end if;
changes:
    either
        if d.changed then
            with x = Close([d EXCEPT !.calm = FALSE]), o \in Outcomes(x) do
                d := Open(x, o);
            end with;
        else
            d := [d EXCEPT !.calm = @ \/ Settled];
        end if;
    or  \* the reopen interval has passed
        await ~d.changed /\ d.pref = "closed";
        with o \in Outcomes(d) do
            d := Open(d, o);
        end with;
    end either;
    goto render;
end process;

fair process rebuild = "rebuild"
begin
rebuilding:
    await d.wish # efmt;
    efmt := d.wish;
    staged := TRUE;
    goto rebuilding;
end process;

fair process publish = "publish"
begin
publishing:
    await staged /\ Free > 0;
    queue := Append(queue, efmt);
    staged := FALSE;
    goto publishing;
end process;

process environment = "environment"
begin
event:
    either      \* the default device changes, to either rate
        await d.defaults > 0;
        with r \in {d.devRate} \cup (IF d.rates > 0 THEN Rate ELSE {}) do
            d := [d EXCEPT !.defaults = @ - 1, !.changed = TRUE, !.devRate = r,
                           !.rates = IF r = d.devRate THEN @ ELSE @ - 1];
        end with;
    or          \* the device changes its rate, unreported
        await d.rates > 0;
        d := [d EXCEPT !.rates = @ - 1, !.devRate = 1 - @];
    end either;
    goto event;
end process;
end algorithm; *)

\* BEGIN TRANSLATION
VARIABLES d, queue, efmt, staged, pc

(* define statement *)
Free == Cap - Len(queue) - (IF d.pending = None THEN 0 ELSE 1)
Settled == d.pref = "playing" /\ queue = << >> /\ d.pending = None /\ ~staged


vars == << d, queue, efmt, staged, pc >>

ProcSet == {"device"} \cup {"rebuild"} \cup {"publish"} \cup {"environment"}

Init == (* Global variables *)
        /\ d \in {[mix |-> 0,
                   pending |-> None,
                   wish |-> 0,
                   pref |-> "closed",
                   open |-> FALSE,
                   rate |-> 0,
                   null |-> FALSE,
                   nullRate |-> 0,
                   devRate |-> r,
                   changed |-> FALSE,
                   losses |-> Losses, fails |-> FailedOpens, unsupported |-> Unsupported,
                   defaults |-> DefaultChanges, rates |-> RateChanges,
                   twice |-> FALSE,
                   calm |-> FALSE,
                   flips |-> 0] : r \in Rate}
        /\ queue = << >>
        /\ efmt = 0
        /\ staged = FALSE
        /\ pc = [self \in ProcSet |-> CASE self = "device" -> "first"
                                        [] self = "rebuild" -> "rebuilding"
                                        [] self = "publish" -> "publishing"
                                        [] self = "environment" -> "event"]

first == /\ pc["device"] = "first"
         /\ \E o \in Outcomes(Fallback(d)):
              d' = Open(Fallback(d), o)
         /\ pc' = [pc EXCEPT !["device"] = "render"]
         /\ UNCHANGED << queue, efmt, staged >>

render == /\ pc["device"] = "render"
          /\ \E pop \in {FALSE} \cup (IF queue # << >> /\ d.pending = None THEN {TRUE} ELSE {}):
               \E lost \in {"no"} \cup (IF d.pref = "playing" /\ d.losses > 0
                                        THEN {"beforeFill", "atRelease"} ELSE {}):
                 IF lost = "beforeFill"
                    THEN /\ d' = Lose(d)
                         /\ queue' = queue
                    ELSE /\ LET x == IF pop THEN [d EXCEPT !.pending = Head(queue)] ELSE d IN
                              d' = (IF lost = "atRelease" THEN Lose(x) ELSE x)
                         /\ IF pop
                               THEN /\ queue' = Tail(queue)
                               ELSE /\ TRUE
                                    /\ queue' = queue
          /\ pc' = [pc EXCEPT !["device"] = "apply"]
          /\ UNCHANGED << efmt, staged >>

apply == /\ pc["device"] = "apply"
         /\ IF d.pending # None
               THEN /\ IF d.pref = "playing" /\ d.pending = d.rate
                          THEN /\ d' = Applied(d)
                          ELSE /\ IF d.pref = "playing"
                                     THEN /\ LET x == Close(Applied(d)) IN
                                               \E o \in Outcomes(x):
                                                 d' = Open(x, o)
                                     ELSE /\ IF d.pref = "waiting" /\ d.pending = d.rate
                                                THEN /\ \E ok \in Starts(d):
                                                          d' = Start(Applied(d), ok)
                                                ELSE /\ d' = Fallback(Applied(d))
               ELSE /\ TRUE
                    /\ d' = d
         /\ pc' = [pc EXCEPT !["device"] = "changes"]
         /\ UNCHANGED << queue, efmt, staged >>

changes == /\ pc["device"] = "changes"
           /\ \/ /\ IF d.changed
                       THEN /\ LET x == Close([d EXCEPT !.calm = FALSE]) IN
                                 \E o \in Outcomes(x):
                                   d' = Open(x, o)
                       ELSE /\ d' = [d EXCEPT !.calm = @ \/ Settled]
              \/ /\ ~d.changed /\ d.pref = "closed"
                 /\ \E o \in Outcomes(d):
                      d' = Open(d, o)
           /\ pc' = [pc EXCEPT !["device"] = "render"]
           /\ UNCHANGED << queue, efmt, staged >>

device == first \/ render \/ apply \/ changes

rebuilding == /\ pc["rebuild"] = "rebuilding"
              /\ d.wish # efmt
              /\ efmt' = d.wish
              /\ staged' = TRUE
              /\ pc' = [pc EXCEPT !["rebuild"] = "rebuilding"]
              /\ UNCHANGED << d, queue >>

rebuild == rebuilding

publishing == /\ pc["publish"] = "publishing"
              /\ staged /\ Free > 0
              /\ queue' = Append(queue, efmt)
              /\ staged' = FALSE
              /\ pc' = [pc EXCEPT !["publish"] = "publishing"]
              /\ UNCHANGED << d, efmt >>

publish == publishing

event == /\ pc["environment"] = "event"
         /\ \/ /\ d.defaults > 0
               /\ \E r \in {d.devRate} \cup (IF d.rates > 0 THEN Rate ELSE {}):
                    d' = [d EXCEPT !.defaults = @ - 1, !.changed = TRUE, !.devRate = r,
                                   !.rates = IF r = d.devRate THEN @ ELSE @ - 1]
            \/ /\ d.rates > 0
               /\ d' = [d EXCEPT !.rates = @ - 1, !.devRate = 1 - @]
         /\ pc' = [pc EXCEPT !["environment"] = "event"]
         /\ UNCHANGED << queue, efmt, staged >>

environment == event

(* Allow infinite stuttering to prevent deadlock on termination. *)
Terminating == /\ \A self \in ProcSet: pc[self] = "Done"
               /\ UNCHANGED vars

Next == device \/ rebuild \/ publish \/ environment
           \/ Terminating

Spec == /\ Init /\ [][Next]_vars
        /\ WF_vars(device)
        /\ WF_vars(rebuild)
        /\ WF_vars(publish)

Termination == <>(\A self \in ProcSet: pc[self] = "Done")

\* END TRANSLATION

BetweenSteps == pc["device"] = "render"

PlaysAtMixerRate == d.pref = "playing" => d.rate = d.mix
NeverOpenedTwice == ~d.twice
OneDeviceRenders == BetweenSteps => (d.null # (d.pref = "playing"))
NullAtMixerRate == BetweenSteps /\ d.null => d.nullRate = d.mix
StateMatchesDevice == BetweenSteps => (d.open <=> d.pref # "closed")
NoPendingSurvives == BetweenSteps => d.pending = None

(* Once the preferred device plays with no format on its way, only a loss or a
   default change takes it off: no older wish comes true later. *)
SettledStays == d.calm => d.pref = "playing"

PopFill == render /\ queue' # queue
Reopen == changes /\ d.pref = "closed" /\ d'.pref # "closed"
LiveSpec == Spec /\ SF_vars(PopFill) /\ SF_vars(Reopen)

PlaysInTheEnd == <>[](d.pref = "playing")

(* Non-emptiness: each of these is expected to be violated. *)
NotBackAndForth == ~(d.flips = 2 /\ d.pref = "playing")          \* A, B, A
NotDeferred == ~(staged /\ Free = 0)
NotStaleWhileWaiting == ~(d.pref = "waiting" /\ d.pending # None /\ d.pending # d.rate)
NoLossAfterPop ==
    [][~(d.pref = "playing" /\ d'.pref = "closed" /\ d.pending = None /\ d'.pending # None)]_vars
=============================================================================
