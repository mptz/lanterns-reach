---- MODULE Halts_TTrace_1798206396 ----
EXTENDS Sequences, TLCExt, Halts, Toolbox, Naturals, TLC

_expression ==
    LET Halts_TEExpression == INSTANCE Halts_TEExpression
    IN Halts_TEExpression!expression
----

_trace ==
    LET Halts_TETrace == INSTANCE Halts_TETrace
    IN Halts_TETrace!trace
----

_prop ==
    ~<>[](
        halted = (TRUE)
        /\
        contFor = ("shutdown")
        /\
        destroyed = (FALSE)
        /\
        pending = ({})
        /\
        registered = (TRUE)
        /\
        state = ("running")
        /\
        contRuns = (0)
        /\
        cont = ("waiting")
        /\
        worker = (<<"idle", "idle">>)
        /\
        sent = (4)
        /\
        inflight = (0)
        /\
        token = ("held")
    )
----

_init ==
    /\ pending = _TETrace[1].pending
    /\ state = _TETrace[1].state
    /\ inflight = _TETrace[1].inflight
    /\ contRuns = _TETrace[1].contRuns
    /\ token = _TETrace[1].token
    /\ cont = _TETrace[1].cont
    /\ sent = _TETrace[1].sent
    /\ destroyed = _TETrace[1].destroyed
    /\ worker = _TETrace[1].worker
    /\ halted = _TETrace[1].halted
    /\ registered = _TETrace[1].registered
    /\ contFor = _TETrace[1].contFor
----

_next ==
    /\ \E i,j \in DOMAIN _TETrace:
        /\ \/ /\ j = i + 1
              /\ i = TLCGet("level")
        /\ pending  = _TETrace[i].pending
        /\ pending' = _TETrace[j].pending
        /\ state  = _TETrace[i].state
        /\ state' = _TETrace[j].state
        /\ inflight  = _TETrace[i].inflight
        /\ inflight' = _TETrace[j].inflight
        /\ contRuns  = _TETrace[i].contRuns
        /\ contRuns' = _TETrace[j].contRuns
        /\ token  = _TETrace[i].token
        /\ token' = _TETrace[j].token
        /\ cont  = _TETrace[i].cont
        /\ cont' = _TETrace[j].cont
        /\ sent  = _TETrace[i].sent
        /\ sent' = _TETrace[j].sent
        /\ destroyed  = _TETrace[i].destroyed
        /\ destroyed' = _TETrace[j].destroyed
        /\ worker  = _TETrace[i].worker
        /\ worker' = _TETrace[j].worker
        /\ halted  = _TETrace[i].halted
        /\ halted' = _TETrace[j].halted
        /\ registered  = _TETrace[i].registered
        /\ registered' = _TETrace[j].registered
        /\ contFor  = _TETrace[i].contFor
        /\ contFor' = _TETrace[j].contFor

\* Uncomment the ASSUME below to write the states of the error trace
\* to the given file in Json format. Note that you can pass any tuple
\* to `JsonSerialize`. For example, a sub-sequence of _TETrace.
    \* ASSUME
    \*     LET J == INSTANCE Json
    \*         IN J!JsonSerialize("Halts_TTrace_1798206396.json", _TETrace)

=============================================================================

 Note that you can extract this module `Halts_TEExpression`
  to a dedicated file to reuse `expression` (the module in the 
  dedicated `Halts_TEExpression.tla` file takes precedence 
  over the module `Halts_TEExpression` below).

---- MODULE Halts_TEExpression ----
EXTENDS Sequences, TLCExt, Halts, Toolbox, Naturals, TLC

expression == 
    [
        \* To hide variables of the `Halts` spec from the error trace,
        \* remove the variables below.  The trace will be written in the order
        \* of the fields of this record.
        pending |-> pending
        ,state |-> state
        ,inflight |-> inflight
        ,contRuns |-> contRuns
        ,token |-> token
        ,cont |-> cont
        ,sent |-> sent
        ,destroyed |-> destroyed
        ,worker |-> worker
        ,halted |-> halted
        ,registered |-> registered
        ,contFor |-> contFor
        
        \* Put additional constant-, state-, and action-level expressions here:
        \* ,_stateNumber |-> _TEPosition
        \* ,_pendingUnchanged |-> pending = pending'
        
        \* Format the `pending` variable as Json value.
        \* ,_pendingJson |->
        \*     LET J == INSTANCE Json
        \*     IN J!ToJson(pending)
        
        \* Lastly, you may build expressions over arbitrary sets of states by
        \* leveraging the _TETrace operator.  For example, this is how to
        \* count the number of times a spec variable changed up to the current
        \* state in the trace.
        \* ,_pendingModCount |->
        \*     LET F[s \in DOMAIN _TETrace] ==
        \*         IF s = 1 THEN 0
        \*         ELSE IF _TETrace[s].pending # _TETrace[s-1].pending
        \*             THEN 1 + F[s-1] ELSE F[s-1]
        \*     IN F[_TEPosition - 1]
    ]

=============================================================================



Parsing and semantic processing can take forever if the trace below is long.
 In this case, it is advised to uncomment the module below to deserialize the
 trace from a generated binary file.

\*
\*---- MODULE Halts_TETrace ----
\*EXTENDS IOUtils, Halts, TLC
\*
\*trace == IODeserialize("Halts_TTrace_1798206396.bin", TRUE)
\*
\*=============================================================================
\*

---- MODULE Halts_TETrace ----
EXTENDS Halts, TLC

trace == 
    <<
    ([halted |-> FALSE,contFor |-> "none",destroyed |-> FALSE,pending |-> {},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "none",worker |-> <<"idle", "idle">>,sent |-> 0,inflight |-> 0,token |-> "none"]),
    ([halted |-> FALSE,contFor |-> "none",destroyed |-> FALSE,pending |-> {"shutdown"},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "none",worker |-> <<"idle", "idle">>,sent |-> 1,inflight |-> 0,token |-> "none"]),
    ([halted |-> FALSE,contFor |-> "none",destroyed |-> FALSE,pending |-> {"pause", "shutdown"},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "none",worker |-> <<"idle", "idle">>,sent |-> 2,inflight |-> 0,token |-> "none"]),
    ([halted |-> TRUE,contFor |-> "shutdown",destroyed |-> FALSE,pending |-> {"pause"},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "waiting",worker |-> <<"idle", "idle">>,sent |-> 2,inflight |-> 0,token |-> "held"]),
    ([halted |-> TRUE,contFor |-> "shutdown",destroyed |-> FALSE,pending |-> {},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "waiting",worker |-> <<"idle", "idle">>,sent |-> 2,inflight |-> 0,token |-> "held"]),
    ([halted |-> TRUE,contFor |-> "shutdown",destroyed |-> FALSE,pending |-> {"pause"},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "waiting",worker |-> <<"idle", "idle">>,sent |-> 3,inflight |-> 0,token |-> "held"]),
    ([halted |-> TRUE,contFor |-> "shutdown",destroyed |-> FALSE,pending |-> {},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "waiting",worker |-> <<"idle", "idle">>,sent |-> 3,inflight |-> 0,token |-> "held"]),
    ([halted |-> TRUE,contFor |-> "shutdown",destroyed |-> FALSE,pending |-> {"pause"},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "waiting",worker |-> <<"idle", "idle">>,sent |-> 4,inflight |-> 0,token |-> "held"]),
    ([halted |-> TRUE,contFor |-> "shutdown",destroyed |-> FALSE,pending |-> {},registered |-> TRUE,state |-> "running",contRuns |-> 0,cont |-> "waiting",worker |-> <<"idle", "idle">>,sent |-> 4,inflight |-> 0,token |-> "held"])
    >>
----


=============================================================================

---- CONFIG Halts_TTrace_1798206396 ----
CONSTANTS
    NWorkers = 2
    MaxIntentions = 4
    IgnoreHalt = FALSE
    EarlyContinuation = FALSE
    OnlyAtCompletion = TRUE
    EarlyResume = FALSE

PROPERTY
    _prop

CHECK_DEADLOCK
    \* CHECK_DEADLOCK off because of PROPERTY or INVARIANT above.
    FALSE

INIT
    _init

NEXT
    _next

CONSTANT
    _TETrace <- _trace

ALIAS
    _expression
=============================================================================
\* Generated on Fri Dec 25 08:46:37 EST 2026