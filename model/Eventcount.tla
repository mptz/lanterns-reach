------------------------------ MODULE Eventcount ------------------------------
(***************************************************************************)
(* The Dispenser's waking, as `design/dispenser.md` specifies it ("Waking: *)
(* an eventcount, wake exactly one, chain wake") and v0.2.30's review left *)
(* it for v0.2.31: an epoch E, C++20 `atomic::wait`/`notify_one` on it, no *)
(* hand-rolled sleeper count.                                               *)
(*                                                                         *)
(* - A worker reads E, scans the sources, and takes work if any is ready;  *)
(*   if none, it waits while E is still what it read (`atomic::wait`: it   *)
(*   checks the value before blocking, and after each wake, and returns    *)
(*   only once E has changed). Woken, it starts over.                      *)
(* - A source advertises (its ready work appears), bumps E, then           *)
(*   `notify_one`: one blocked worker, if any, wakes. Advertising is       *)
(*   level-triggered, so one advertisement may bring several items with    *)
(*   one notify.                                                           *)
(* - Chain wake: a worker that takes work and still sees ready work wakes  *)
(*   one more, so k items bring up about k workers.                        *)
(* - destroy() sets the exit flag, bumps E and wakes every sleeper; a      *)
(*   worker scanning sees the flag and exits.                              *)
(*                                                                         *)
(* Ready work is abstracted to a count W across all sources (which source  *)
(* a worker takes from doesn't matter to waking). A taken item keeps its   *)
(* worker busy until it finishes (`run`), then the worker scans again      *)
(* without sleeping. Spurious wakes are allowed and harmless.              *)
(*                                                                         *)
(* Variants that should fail (each a constant):                            *)
(*   NoEpochCheck   a worker blocks without comparing E (a plain wait);    *)
(*   ScanBeforeRead a worker scans, then reads E (so a change between the  *)
(*                  scan and the read is missed);                          *)
(*   BumpFirst      a source bumps E and notifies before its work appears; *)
(*   NoChainWake    a worker that takes work never wakes another.          *)
(***************************************************************************)
EXTENDS Naturals, FiniteSets

CONSTANTS
    NWorkers,       \* workers
    MaxItems,       \* items the sources make in all (keeps the model finite)
    MaxBatch,       \* items one advertisement may bring
    NoEpochCheck, ScanBeforeRead, BumpFirst, NoChainWake  \* variants

Workers == 1..NWorkers
Min(a, b) == IF a < b THEN a ELSE b

VARIABLES
    W,         \* ready work, across the sources
    E,         \* the epoch
    pc,        \* each worker's step
    seen,      \* the epoch each worker last read
    prod,      \* the sources' step: "idle", or partway through an advertisement
    produced,  \* items made so far
    exiting    \* destroy() has run

vars == <<W, E, pc, seen, prod, produced, exiting>>

Steps == {"read", "scan", "chain", "run", "check", "blocked", "exit"}
Start == IF ScanBeforeRead THEN "scan" ELSE "read"   \* where a worker begins a round

TypeOK ==
    /\ W \in 0..MaxItems
    /\ E \in 0..(MaxItems + 2)
    /\ pc \in [Workers -> Steps]
    /\ seen \in [Workers -> 0..(MaxItems + 2)]
    /\ prod \in {"idle", "advertised", "bumped", "notified"}
    /\ produced \in 0..MaxItems
    /\ exiting \in BOOLEAN

Init ==
    /\ W = 0 /\ E = 0
    /\ pc = [w \in Workers |-> Start]
    /\ seen = [w \in Workers |-> 0]
    /\ prod = "idle" /\ produced = 0 /\ exiting = FALSE

Blocked == {w \in Workers : pc[w] = "blocked"}

\* notify_one: one blocked worker, if any, goes back to its check.
WakeOne(p) ==
    \/ /\ Blocked = {}
       /\ pc' = p
    \/ \E v \in Blocked : pc' = [p EXCEPT ![v] = "check"]

(* ---- Workers ---- *)
Read(w) ==
    /\ pc[w] = "read"
    /\ seen' = [seen EXCEPT ![w] = E]
    /\ pc' = [pc EXCEPT ![w] = IF ScanBeforeRead THEN "check" ELSE "scan"]
    /\ UNCHANGED <<W, E, prod, produced, exiting>>

Scan(w) ==
    /\ pc[w] = "scan"
    /\ IF exiting THEN /\ pc' = [pc EXCEPT ![w] = "exit"] /\ UNCHANGED W
       ELSE IF W > 0 THEN /\ W' = W - 1 /\ pc' = [pc EXCEPT ![w] = "chain"]
       ELSE /\ pc' = [pc EXCEPT ![w] = IF ScanBeforeRead THEN "read" ELSE "check"]
            /\ UNCHANGED W
    /\ UNCHANGED <<E, seen, prod, produced, exiting>>

Chain(w) ==
    /\ pc[w] = "chain"
    /\ LET p == [pc EXCEPT ![w] = "run"] IN
         IF ~NoChainWake /\ W > 0 THEN WakeOne(p) ELSE pc' = p
    /\ UNCHANGED <<W, E, seen, prod, produced, exiting>>

Finish(w) ==
    /\ pc[w] = "run"
    /\ pc' = [pc EXCEPT ![w] = Start]
    /\ UNCHANGED <<W, E, seen, prod, produced, exiting>>

\* atomic::wait(seen): returns at once if E has changed, else blocks.
Check(w) ==
    /\ pc[w] = "check"
    /\ pc' = [pc EXCEPT ![w] = IF ~NoEpochCheck /\ E # seen[w] THEN Start ELSE "blocked"]
    /\ UNCHANGED <<W, E, seen, prod, produced, exiting>>

Spurious(w) ==
    /\ pc[w] = "blocked"
    /\ pc' = [pc EXCEPT ![w] = "check"]
    /\ UNCHANGED <<W, E, seen, prod, produced, exiting>>

(* ---- Sources: advertise, bump, notify (BumpFirst: bump, notify, advertise) ---- *)
Appear ==
    /\ \E k \in 1..Min(MaxBatch, MaxItems - produced) :
          /\ W' = W + k
          /\ produced' = produced + k

Advertise ==
    /\ ~exiting
    /\ IF BumpFirst THEN prod = "notified" ELSE (prod = "idle" /\ produced < MaxItems)
    /\ Appear
    /\ prod' = IF BumpFirst THEN "idle" ELSE "advertised"
    /\ UNCHANGED <<E, pc, seen, exiting>>

Bump ==
    /\ IF BumpFirst THEN (prod = "idle" /\ produced < MaxItems /\ ~exiting) ELSE prod = "advertised"
    /\ E' = E + 1
    /\ prod' = "bumped"
    /\ UNCHANGED <<W, pc, seen, produced, exiting>>

Notify ==
    /\ prod = "bumped"
    /\ WakeOne(pc)
    /\ prod' = IF BumpFirst THEN "notified" ELSE "idle"
    /\ UNCHANGED <<W, E, seen, produced, exiting>>

\* destroy(): once every item is made and no advertisement is under way.
Destroy ==
    /\ prod = "idle" /\ produced = MaxItems /\ ~exiting
    /\ exiting' = TRUE
    /\ E' = E + 1
    /\ pc' = [w \in Workers |-> IF pc[w] = "blocked" THEN "check" ELSE pc[w]]
    /\ UNCHANGED <<W, seen, prod, produced>>

Worker(w) == Read(w) \/ Scan(w) \/ Chain(w) \/ Finish(w) \/ Check(w)
Next ==
    \/ \E w \in Workers : Worker(w) \/ Spurious(w)
    \/ Advertise \/ Bump \/ Notify \/ Destroy

Fairness ==
    /\ \A w \in Workers : WF_vars(Worker(w))
    /\ WF_vars(Bump) /\ WF_vars(Notify) /\ WF_vars(Destroy)
    /\ (BumpFirst => WF_vars(Advertise))  \* a started advertisement finishes

Spec == Init /\ [][Next]_vars /\ Fairness

(* ---- Properties ---- *)
\* No lost wakeup: never is work ready (or destroy pending) with every
\* worker asleep or exited, some asleep, and no wake on its way.
NoLostWakeup ==
    ~( /\ (W > 0 \/ exiting)
       /\ prod = "idle"
       /\ Blocked # {}
       /\ \A w \in Workers : pc[w] \in {"blocked", "exit"} )

\* Wake-one with chain wake: never does work wait while a worker sleeps and
\* every awake worker is busy running (none will scan or wake another).
NoIdleWhileWork ==
    ~( /\ W > 0
       /\ prod = "idle"
       /\ Blocked # {}
       /\ \A w \in Workers : pc[w] \in {"blocked", "exit", "run"} )

\* Ready work is taken, and destroy() brings every worker to its exit.
Drained == (W > 0) ~> (W = 0 \/ exiting)
AllExit == exiting ~> (\A w \in Workers : pc[w] = "exit")
=============================================================================
