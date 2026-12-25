------------------------------- MODULE Halts -------------------------------
(***************************************************************************)
(* One level of halts, as `design/dispenser.md` specifies them ("The root  *)
(* actor, halts and shutdown"), for v0.2.23 (versions.md, a2): System, the *)
(* root actor, halting one leaf source (the terrain's GoalSource) for      *)
(* pause or shutdown, with a continuation that is the wait.                *)
(*                                                                         *)
(* - The Dispenser owns the source's halt flag; a halted source is never   *)
(*   pulled. Its subtree in-flight count is incremented when a batch is    *)
(*   dispatched and decremented when it completes.                         *)
(* - "Quiet" is halted with nothing in flight. A halt names its            *)
(*   continuation in the same call; the continuation becomes runnable the  *)
(*   moment the source is quiet (at the halt itself if nothing is in       *)
(*   flight, else at the completion that empties the count), runs as a     *)
(*   turn of System, never beside another, exactly once.                   *)
(* - Outside the Dispenser the only way in is an intention to System       *)
(*   (pause, resume, shutdown), handled in System's turns; System's state  *)
(*   is published and polled.                                              *)
(* - Resume consumes the halt token, which the continuation has: a resume  *)
(*   intention before the pause's continuation has run waits (it stays     *)
(*   pending; v0.2.23's choice, recorded in HALTS-RESULTS.md).             *)
(* - Shutdown halts the source (or finds it paused, already quiet); its    *)
(*   continuation deregisters it and System is shut down; then destroy()   *)
(*   hands the workers their exit items.                                   *)
(*                                                                         *)
(* Workers are N (one in v0.2.23's lockstep; more from v0.2.31), so the     *)
(* model doesn't depend on lockstep. The source always may have work: its   *)
(* work is abstracted to "it would hand out a batch if pulled".            *)
(*                                                                         *)
(* Variants that should fail (each a constant): IgnoreHalt (a pull ignores *)
(* the halt flag), EarlyContinuation (the continuation runnable at the halt *)
(* whatever is in flight), OnlyAtCompletion (the continuation made runnable *)
(* only by a completion, never at the halt itself), EarlyResume (a resume  *)
(* taken before the continuation has run).                                 *)
(***************************************************************************)
EXTENDS Naturals, FiniteSets

CONSTANTS
    NWorkers,          \* workers
    MaxIntentions,     \* intentions the outside sends, at most (keeps the model finite)
    IgnoreHalt,        \* variant: a pull doesn't read the halt flag
    EarlyContinuation, \* variant: the continuation runnable at once
    OnlyAtCompletion,  \* variant: runnable only at a completion
    EarlyResume        \* variant: a resume before the continuation ran

Workers == 1..NWorkers
Intents == {"pause", "resume", "shutdown"}

VARIABLES
    halted,     \* the source's halt flag (the Dispenser's)
    inflight,   \* the source's subtree in-flight count
    worker,     \* [Workers -> {"idle", "running", "exited"}]
    registered, \* the source registered (false once shut down)
    token,      \* System's halt token: "none" | "held"
    cont,       \* the continuation: "none" | "waiting" | "runnable" | "ran"
    contFor,    \* what it completes: "none" | "pause" | "shutdown"
    pending,    \* intentions sent, not yet handled (a set: a repeat adds nothing)
    sent,       \* intentions sent so far (the bound)
    state,      \* System's published state: "running" | "paused" | "shutdown"
    contRuns,   \* ghost: continuations run for the current halt
    destroyed   \* destroy() called: the workers have their exit items

vars == <<halted, inflight, worker, registered, token, cont, contFor, pending, sent, state, contRuns, destroyed>>

Quiet == halted /\ inflight = 0

Init ==
    /\ halted = FALSE /\ inflight = 0 /\ worker = [w \in Workers |-> "idle"]
    /\ registered = TRUE /\ token = "none" /\ cont = "none" /\ contFor = "none"
    /\ pending = {} /\ sent = 0 /\ state = "running"
    /\ contRuns = 0 /\ destroyed = FALSE

(* --- the outside: intentions to System ------------------------------------ *)
Send(i) ==
    /\ sent < MaxIntentions /\ state # "shutdown" /\ i \notin pending
    /\ pending' = pending \cup {i} /\ sent' = sent + 1
    /\ UNCHANGED <<halted, inflight, worker, registered, token, cont, contFor, state, contRuns, destroyed>>

(* --- workers -------------------------------------------------------------- *)
(* A pull: the Dispenser never calls pullBatch on a halted source.            *)
Dispatch(w) ==
    /\ worker[w] = "idle" /\ registered /\ ~destroyed
    /\ (IgnoreHalt \/ ~halted)
    /\ worker' = [worker EXCEPT ![w] = "running"] /\ inflight' = inflight + 1
    /\ UNCHANGED <<halted, registered, token, cont, contFor, pending, sent, state, contRuns, destroyed>>

(* A batch completes; the completion that makes the source quiet makes the  *)
(* waiting continuation runnable.                                           *)
Finish(w) ==
    /\ worker[w] = "running"
    /\ worker' = [worker EXCEPT ![w] = "idle"] /\ inflight' = inflight - 1
    /\ cont' = IF cont = "waiting" /\ halted /\ inflight - 1 = 0 THEN "runnable" ELSE cont
    /\ UNCHANGED <<halted, registered, token, contFor, pending, sent, state, contRuns, destroyed>>

Exit(w) ==
    /\ destroyed /\ worker[w] = "idle"
    /\ worker' = [worker EXCEPT ![w] = "exited"]
    /\ UNCHANGED <<halted, inflight, registered, token, cont, contFor, pending, sent, state, contRuns, destroyed>>

(* --- System's turns: an intention handled -------------------------------- *)
(* halt(source, continuation): one request; runnable at once if quiet.      *)
HaltFor(why) ==
    /\ halted' = TRUE /\ token' = "held" /\ contFor' = why /\ contRuns' = 0
    /\ cont' = IF EarlyContinuation \/ (inflight = 0 /\ ~OnlyAtCompletion) THEN "runnable" ELSE "waiting"

(* An intention that must wait: one behind a halt whose continuation hasn't  *)
(* run (a resume, or a shutdown, during a pause still completing).           *)
Waits(i) == i \in {"resume", "shutdown"} /\ token = "held" /\ cont # "ran" /\ ~(EarlyResume /\ i = "resume")

Handle(i) ==
    /\ i \in pending /\ state # "shutdown" /\ ~Waits(i)
    /\ pending' = pending \ {i}
    /\ CASE i = "pause" /\ state = "running" /\ token = "none" ->
                HaltFor("pause") /\ UNCHANGED <<inflight, worker, registered, sent, state, destroyed>>
         [] i = "resume" /\ state = "paused" /\ token = "held" /\ cont = "ran" ->
                (* Resume consumes the token; pulling resumes. *)
                /\ halted' = FALSE /\ token' = "none" /\ cont' = "none" /\ contFor' = "none" /\ state' = "running"
                /\ UNCHANGED <<inflight, worker, registered, sent, contRuns, destroyed>>
         [] i = "resume" /\ EarlyResume /\ token = "held" /\ cont # "ran" ->
                (* Variant: taken before the pause has completed. *)
                /\ halted' = FALSE /\ token' = "none" /\ state' = "running"
                /\ UNCHANGED <<inflight, worker, registered, cont, contFor, sent, contRuns, destroyed>>
         [] i = "shutdown" /\ token = "none" ->
                HaltFor("shutdown") /\ UNCHANGED <<inflight, worker, registered, sent, state, destroyed>>
         [] i = "shutdown" /\ state = "paused" /\ cont = "ran" ->
                (* Paused: already quiet; the shutdown's continuation at once. *)
                /\ contFor' = "shutdown" /\ cont' = "runnable" /\ contRuns' = 0
                /\ UNCHANGED <<halted, inflight, worker, registered, token, sent, state, destroyed>>
         [] OTHER ->
                (* Nothing to do: a resume while running, a pause while paused. *)
                UNCHANGED <<halted, inflight, worker, registered, token, cont, contFor, sent, state, contRuns, destroyed>>

(* The continuation: a turn of System (System's turns are atomic steps     *)
(* here, so never beside another), exactly once.                            *)
RunContinuation ==
    /\ cont = "runnable"
    /\ cont' = "ran" /\ contRuns' = contRuns + 1
    /\ IF contFor = "pause"
       THEN state' = "paused" /\ UNCHANGED <<registered, destroyed>>
       ELSE /\ registered' = FALSE /\ state' = "shutdown"
            /\ UNCHANGED destroyed
    /\ UNCHANGED <<halted, inflight, worker, token, contFor, pending, sent>>

(* destroy(): the main thread, once System's state reads shut down.         *)
Destroy ==
    /\ state = "shutdown" /\ ~destroyed
    /\ destroyed' = TRUE
    /\ UNCHANGED <<halted, inflight, worker, registered, token, cont, contFor, pending, sent, state, contRuns>>

Next ==
    \/ \E i \in Intents : Send(i) \/ Handle(i)
    \/ \E w \in Workers : Dispatch(w) \/ Finish(w) \/ Exit(w)
    \/ RunContinuation \/ Destroy

(* Fairness: a running batch finishes; System handles what is pending and   *)
(* runs a runnable continuation; the main thread destroys once shut down;   *)
(* workers pull while there is work and exit when told.                      *)
Fairness ==
    /\ \A w \in Workers : WF_vars(Finish(w)) /\ WF_vars(Exit(w)) /\ WF_vars(Dispatch(w))
    /\ \A i \in Intents : WF_vars(Handle(i))
    /\ WF_vars(RunContinuation) /\ WF_vars(Destroy)

Spec == Init /\ [][Next]_vars /\ Fairness

(* --- properties ----------------------------------------------------------- *)
TypeOK ==
    /\ halted \in BOOLEAN /\ inflight \in 0..NWorkers
    /\ worker \in [Workers -> {"idle", "running", "exited"}]
    /\ token \in {"none", "held"} /\ cont \in {"none", "waiting", "runnable", "ran"}
    /\ state \in {"running", "paused", "shutdown"}

(* The count is the running workers. *)
CountIsRunning == inflight = Cardinality({w \in Workers : worker[w] = "running"})

(* Nothing is dispatched from a halted source (an action property). *)
NoDispatchUnderHalt == [][\A w \in Workers : (worker[w] = "idle" /\ worker'[w] = "running") => ~halted]_vars

(* A continuation runnable or run only on a quiet source. *)
ContinuationWhenQuiet == cont \in {"runnable", "ran"} /\ contFor # "none" /\ token = "held" => Quiet

(* Quiet is stable while the token is held. *)
QuietStable == [][Quiet /\ token = "held" => (inflight' = 0 \/ token' = "none")]_vars

(* Exactly once per halt. *)
ContinuationOnce == contRuns <= 1

(* Paused means quiet; shut down means nothing registered or running. *)
PausedIsQuiet == state = "paused" => Quiet
ShutDownIsEmpty == state = "shutdown" => ~registered /\ inflight = 0

(* Liveness: every halt's continuation runs; every shutdown ends with the   *)
(* workers exited; a resume restores pulling (a worker runs again).         *)
HaltCompletes == (token = "held" /\ cont \in {"waiting", "runnable"}) ~> (cont = "ran")
ShutdownEnds == ("shutdown" \in pending) ~> (\A w \in Workers : worker[w] = "exited")
ResumeRestores == (state = "paused" /\ "resume" \in pending) ~> (state # "paused")
Pulls == (state = "running" /\ ~halted /\ registered) ~> ((\E w \in Workers : worker[w] = "running") \/ halted)
(* --- probes: each should be violated, showing the state is reachable ------ *)
ProbeHaltWhileRunning == ~(halted /\ inflight > 0)          \* a halt with a batch in flight
ProbePaused == state # "paused"                              \* a pause completes
ProbeResumeWaits == ~("resume" \in pending /\ token = "held" /\ cont # "ran")  \* a resume waits for the pause
ProbeResumed == ~(state = "running" /\ sent >= 2 /\ "resume" \notin pending /\ token = "none" /\ contFor = "none" /\ "pause" \notin pending /\ sent > 1 /\ contRuns = 1)
ProbeShutdownFromPause == ~(state = "shutdown" /\ halted /\ contRuns = 1 /\ "pause" \notin pending /\ sent >= 2)
ProbeAllExited == ~(\A w \in Workers : worker[w] = "exited")  \* the workers exit
=============================================================================
