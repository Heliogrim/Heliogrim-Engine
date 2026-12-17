---------------------------- MODULE CompositePipelineWindow ----------------------------
(* Models src/Engine.Scheduler/Pipeline/CompositePipeline.cpp: frame loop (startFrame, complete),
stop(), runBetweenFrames() and a final stop(). Written directly as a TLA+ Next relation
(not PlusCal). One label per atomic operation on the real path, except: startFrame()'s stores
and root dispatch are one step (no node is in flight there), and the successor loop of complete()
is one step. Parallel (maxInFlight > 1) mode only; node 1 is the root, node 2 its successor.
Memory orders not modelled (sequential consistency).
Run: java -cp tla2tools.jar tlc2.TLC -config CompositePipelineWindow.cfg CompositePipelineWindow.tla *)
EXTENDS Naturals, FiniteSets, TLC
CONSTANTS Workers, Windows
Nodes == {1, 2}
Preds == [n \in Nodes |-> IF n = 1 THEN 0 ELSE 1]
Succs == [n \in Nodes |-> IF n = 1 THEN {2} ELSE {}]

VARIABLES
  queue,     \* dispatched nodes not yet claimed by a worker
  pending,   \* _pending[n]
  remaining, \* _remaining
  act,       \* _activeCalls & ~stoppedBit
  sbit,      \* _activeCalls & stoppedBit
  stopping,  \* _stopping
  running,   \* _running
  stopped,   \* _stopped Signal
  wpc, wnode,
  mpc,       \* main thread (caller of start / runBetweenFrames / stop)
  windows    \* runBetweenFrames calls completed
vars == <<queue, pending, remaining, act, sbit, stopping, running, stopped, wpc, wnode, mpc, windows>>

Init == /\ queue = {} /\ pending = Preds /\ remaining = 0 /\ act = 0 /\ sbit = FALSE
        /\ stopping = FALSE /\ running = FALSE /\ stopped = FALSE
        /\ wpc = [w \in Workers |-> "idle"] /\ wnode = [w \in Workers |-> 0]
        /\ mpc = "start" /\ windows = 0

\* startFrame(): reset pending, remaining, dispatch roots
StartFrame == /\ running' = TRUE /\ pending' = Preds /\ remaining' = Cardinality(Nodes)
              /\ queue' = {n \in Nodes : Preds[n] = 0}

Main ==
  \/ /\ mpc = "start" /\ StartFrame /\ mpc' = "entry"
     /\ UNCHANGED <<act, sbit, stopping, stopped, wpc, wnode, windows>>
  \* runBetweenFrames entry: asserts _running and not _stopping
  \/ /\ mpc = "entry" /\ windows < Windows /\ mpc' = "rbf_stop"
     /\ UNCHANGED <<queue, pending, remaining, act, sbit, stopping, running, stopped, wpc, wnode, windows>>
  \/ /\ mpc = "entry" /\ windows = Windows /\ mpc' = "final_stop"
     /\ UNCHANGED <<queue, pending, remaining, act, sbit, stopping, running, stopped, wpc, wnode, windows>>
  \* stop(): _stopping.test_and_set()
  \/ /\ mpc \in {"rbf_stop", "final_stop"} /\ stopping' = TRUE
     /\ mpc' = IF mpc = "rbf_stop" THEN "rbf_wait" ELSE "final_wait"
     /\ UNCHANGED <<queue, pending, remaining, act, sbit, running, stopped, wpc, wnode, windows>>
  \* _stopped.wait()
  \/ /\ mpc \in {"rbf_wait", "final_wait"} /\ stopped
     /\ mpc' = IF mpc = "rbf_wait" THEN "rbf_reset" ELSE "final_reset"
     /\ UNCHANGED <<queue, pending, remaining, act, sbit, stopping, running, stopped, wpc, wnode, windows>>
  \* _activeCalls.store(0); _stopped.reset()
  \/ /\ mpc \in {"rbf_reset", "final_reset"} /\ act' = 0 /\ sbit' = FALSE /\ stopped' = FALSE
     /\ mpc' = IF mpc = "rbf_reset" THEN "fn" ELSE "done"
     /\ UNCHANGED <<queue, pending, remaining, stopping, running, wpc, wnode, windows>>
  \* fn_() runs
  \/ /\ mpc = "fn" /\ mpc' = "resume" /\ UNCHANGED <<queue, pending, remaining, act, sbit, stopping, running, stopped, wpc, wnode, windows>>
  \* startFrame()
  \/ /\ mpc = "resume" /\ StartFrame /\ mpc' = "entry" /\ windows' = windows + 1
     /\ UNCHANGED <<act, sbit, stopping, stopped, wpc, wnode>>

Claim(w) == /\ wpc[w] = "idle" /\ \E n \in queue : /\ queue' = queue \ {n} /\ wnode' = [wnode EXCEPT ![w] = n]
            /\ wpc' = [wpc EXCEPT ![w] = "exec"]
            /\ UNCHANGED <<pending, remaining, act, sbit, stopping, running, stopped, mpc, windows>>

Step(w, from, to) == /\ wpc[w] = from /\ wpc' = [wpc EXCEPT ![w] = to]

Worker(w) ==
  \/ Claim(w)
  \/ /\ Step(w, "exec", "add") /\ UNCHANGED <<queue, pending, remaining, act, sbit, stopping, running, stopped, wnode, mpc, windows>>
  \* _activeCalls.fetch_add(1)
  \/ /\ Step(w, "add", "succ") /\ act' = act + 1
     /\ UNCHANGED <<queue, pending, remaining, sbit, stopping, running, stopped, wnode, mpc, windows>>
  \* successors: fetch_sub pending, dispatch at zero
  \/ /\ Step(w, "succ", "rem")
     /\ pending' = [n \in Nodes |-> IF n \in Succs[wnode[w]] THEN pending[n] - 1 ELSE pending[n]]
     /\ queue' = queue \cup {n \in Succs[wnode[w]] : pending[n] = 1}
     /\ UNCHANGED <<remaining, act, sbit, stopping, running, stopped, wnode, mpc, windows>>
  \* _remaining.fetch_sub(1)
  \/ /\ Step(w, "rem", IF remaining = 1 THEN "end" ELSE "sub") /\ remaining' = remaining - 1
     /\ UNCHANGED <<queue, pending, act, sbit, stopping, running, stopped, wnode, mpc, windows>>
  \* frame end: stop (clear running and stopping, set stoppedBit) or startFrame()
  \/ /\ Step(w, "end", "sub")
     /\ IF stopping
        THEN /\ running' = FALSE /\ stopping' = FALSE /\ sbit' = TRUE
             /\ UNCHANGED <<queue, pending, remaining>>
        ELSE /\ StartFrame /\ UNCHANGED <<stopping, sbit>>
     /\ UNCHANGED <<act, stopped, wnode, mpc, windows>>
  \* _activeCalls.fetch_sub(1); last call to leave after stoppedBit sets _stopped
  \/ /\ Step(w, "sub", "idle") /\ act' = act - 1 /\ stopped' = (stopped \/ (sbit /\ act = 1))
     /\ UNCHANGED <<queue, pending, remaining, sbit, stopping, running, wnode, mpc, windows>>

Done == mpc = "done" /\ UNCHANGED vars

Next == Main \/ (\E w \in Workers : Worker(w)) \/ Done
Spec == Init /\ [][Next]_vars /\ WF_vars(Main) /\ \A w \in Workers : WF_vars(Worker(w))

TypeOK == /\ act \in 0..Cardinality(Workers) /\ remaining \in 0..2
\* no node executes (or is queued to) while fn_ runs
NoStageInWindow == mpc = "fn" => /\ queue = {} /\ \A w \in Workers : wpc[w] # "exec"
\* once the final stop returned no frame is running or can start
NoFrameAfterStop == mpc = "done" => /\ running = FALSE /\ queue = {} /\ remaining = 0
                                    /\ \A w \in Workers : wpc[w] = "idle"
\* runBetweenFrames / stop assert: running (and not already stopping)
RunningPrecondition == mpc \in {"entry", "rbf_stop", "final_stop"} => (running /\ ~stopping)
\* stop() returns only when no complete() call still touches the pipeline (safe to destroy / reset)
NoCallAfterStopReturns == mpc \in {"rbf_reset", "final_reset", "fn", "done"} => \A w \in Workers : wpc[w] = "idle"
\* stop() on a running pipeline returns
StopTerminates == (mpc \in {"rbf_wait", "final_wait"}) ~> (mpc \notin {"rbf_wait", "final_wait"})
=============================================================================
