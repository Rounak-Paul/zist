#pragma once

#include "runner.h"

#include <ca_array.h>

/* Shared state of the runner's translation units: runner.c runs messages, runner_prompt.c writes what agents are
   told, and runner_store.c saves and restores conversations. Nothing here is part of the public API. */

enum {
    RUNNER_AGENT_TURN_LIMIT = 100,  /* Agent turns one message may take, loops included, before the run pauses. */
    RUNNER_HISTORY_LIMIT = 48 * 1024,  /* Bytes of earlier conversation given to an agent at once. */
    RUNNER_ITEM_LIMIT = 6 * 1024,      /* Bytes of one earlier reply within that history. */
    RUNNER_TURN_LIMIT = 500,           /* Messages kept in a conversation; the oldest are forgotten. */
    RUNNER_FLOW_SIZE = 72,             /* A flow name with its terminator; flow names are at most 64 bytes. */
    RUNNER_LIMIT_NOTICE_SIZE = 600,    /* A reply this short that reports a usage limit is the CLI's notice, not an answer. */
};

typedef struct Step Step;

typedef struct {
    char *data;
    size_t length, capacity;
} RunnerText;

/** What one provider's CLI knows of a node's conversation. A node keeps one lane per provider it has used. */
typedef struct {
    char *resume;           /* The CLI's session ID, or NULL before its first turn. */
    size_t seen;            /* Messages of the conversation this CLI session has been told about. */
    uint64_t context_hash;  /* Instructions and skills last sent; 0 when none were. */
    uint64_t memory_hash;   /* Project memory last sent; 0 when none was. */
} SessionLane;

/**
 * One agent node's CLI sessions, retained across messages so the conversation continues. A node is identified by its
 * flow and its key, because keys repeat across flows.
 */
typedef struct Session {
    Zist_Runner *runner;
    char flow[RUNNER_FLOW_SIZE];
    char key[ZIST_NODE_KEY_SIZE];
    Zist_Agent *agent;
    Zist_AgentConfig config;  /* Configuration of the open agent. */
    uint32_t context_limit;   /* Compaction limit the open agent was started with. */
    SessionLane lanes[ZIST_PROVIDER_COUNT];
    bool connected, ended, limited;
    Step *step;
} Session;

/** Where an input's value comes from: a step index and one of its outputs. */
typedef struct {
    size_t step;  /* SIZE_MAX when the input is not connected. */
    int port;
} StepInput;

/** A node of the workflow snapshot taken for one message. */
struct Step {
    char key[ZIST_NODE_KEY_SIZE];
    char *title, *source;
    Zist_SourceScope scope;
    Zist_NodeKind kind;
    Zist_AgentConfig config;
    Zist_DecisionConfig decision;
    Zist_LoopConfig loop;
    StepInput inputs[ZIST_NODE_INPUT_LIMIT];
    Zist_StepState state;
    char *value;           /* Output text once DONE. A Decision's value leaves through the chosen branch. */
    char *prompt;          /* Prepared agent prompt that has not been accepted by the CLI yet. */
    char *reason;          /* Why a BLOCKED step stopped. */
    SessionLane pending;   /* Lane state the prompt brings the session up to once it is accepted. */
    bool sees_message;     /* The Prompt carries the user's message, so images go along. */
    bool interrupted;      /* The previous attempt was stopped part way; the agent is told on the next one. */
    bool upstream_failed;  /* Skipped because an input failed; retried with the failed step. */
    bool switched;         /* The automatic provider fallback already happened during this message. */
    bool retried_fresh;    /* A stored CLI session could not be resumed, so the step already started a new one. */
    int branch;            /* Decision: ZIST_DECISION_PASS or ZIST_DECISION_FAIL once decided, else -1. */
    int iteration;         /* Loop: passes started, from 1. Agent: the enclosing pass shown in the chat. */
    uint64_t generation;   /* Bumped every time the step finishes, so a Loop sees each new feedback once. */
    uint64_t consumed;     /* Loop: the feedback generation already handled. */
    RunnerText reply;
    Zist_AgentUsage usage;
    Session *session;
};

typedef enum { HISTORY_AGENT, HISTORY_NOTICE, HISTORY_DECISION, HISTORY_LOOP, HISTORY_MEMORY } HistoryKind;

/** One recorded outcome within a message: an agent's reply or failure, a notice, a decision, a loop pass, or a fact. */
typedef struct {
    HistoryKind kind;
    char key[ZIST_NODE_KEY_SIZE];
    char *title;
    char *text;   /* Reply, notice, decision note, loop feedback, or fact. */
    char *error;  /* Agent failure reason. */
    Zist_AgentProvider provider;
    Zist_StepState state;
    bool success;  /* Decision: Pass. */
    int iteration;
    Zist_AgentUsage usage;
} HistoryItem;

typedef enum { TURN_RUNNING, TURN_DONE, TURN_FAILED, TURN_PAUSED, TURN_CANCELLED } TurnOutcome;

/** One message of the conversation, the flow it ran through, and what that flow made of it. */
typedef struct {
    char flow[RUNNER_FLOW_SIZE];
    char *message;
    Ca_DynArray attachments;  /* Zist_Attachment, as sent. */
    Ca_DynArray items;        /* HistoryItem. */
    TurnOutcome outcome;
} RunnerTurn;

typedef struct {
    Zist_RunObserver observe;
    void *context;
} RunnerObserver;

struct Zist_Runner {
    char *root, *flow;              /* Project root and the active flow's folder. */
    char flow_name[RUNNER_FLOW_SIZE];  /* The active flow. */
    char run_flow[RUNNER_FLOW_SIZE];   /* The flow the current or last run went through. */
    Ca_DynArray observers;
    Ca_DynArray sessions;  /* Session *. */
    Ca_DynArray turns;     /* RunnerTurn *; the last one belongs to the current or last run. */
    Zist_Memory *memory;
    Step *steps;
    size_t step_count;
    Zist_RunPhase phase;
    char *pause_reason;
    char pause_node[ZIST_NODE_KEY_SIZE];
    unsigned agent_turns;
    uint32_t context_limit;  /* Tokens before an agent's CLI compacts its conversation; 0 leaves the CLI's own. */
    bool pausing, advance, auto_approve, loop_exhausted;
};

/** Copy a nullable string. */
char *runner_copy(const char *text);

/** Copy at most limit bytes of text, cut on a UTF-8 boundary. */
char *runner_copy_prefix(const char *text, size_t limit);

/** Append bytes to a growable buffer. */
bool runner_text_append(RunnerText *text, const char *bytes);

/** Return the 64-bit FNV-1a hash of a string; 0 is reserved for "nothing", so a hash is never 0. */
uint64_t runner_hash(const char *text);

/** Deliver an event to every registered observer. */
void runner_emit(Zist_Runner *runner, Zist_RunEvent event);

/** Return the conversation's newest message, or NULL. */
RunnerTurn *runner_current_turn(const Zist_Runner *runner);

/** Append an outcome to the newest message, taking copies of its strings. Returns NULL on allocation failure. */
HistoryItem *runner_record(Zist_Runner *runner, HistoryKind kind, const Step *step, const char *text);

/** Find a node's session, creating it when create is set. */
Session *runner_session(Zist_Runner *runner, const char *key, bool create);

/** Release the steps of the current or last run. */
void runner_clear_steps(Zist_Runner *runner);

/** Close and forget every session. */
void runner_clear_sessions(Zist_Runner *runner);

/** Forget every message of the conversation. */
void runner_clear_turns(Zist_Runner *runner);

/** Release one message and what it owns. */
void runner_free_turn(RunnerTurn *turn);

/** Return a settled input's value through the given port, or NULL when absent, empty, or on a branch not taken. */
const char *runner_input_value(const Zist_Runner *runner, const Step *step, int input);

/**
 * Prepare an agent step's full prompt: instructions and skills, project memory, and the earlier conversation the
 * session has not seen, each only when its CLI session needs it, followed by the step's Prompt input.
 * Fills step->prompt and step->pending. Returns false on allocation failure.
 */
bool runner_compose_prompt(Zist_Runner *runner, Step *step, const char *prompt);

/** Decide a Decision step by its rule. Never called for ZIST_DECISION_ASK. */
bool runner_decision_passes(const Zist_DecisionConfig *decision, const char *value);

/** Report whether an agent's failure text describes a usage or rate limit. */
bool runner_usage_limited(const char *text);

/** Report whether an agent's failure text says the session it was asked to resume does not exist. */
bool runner_missing_session(const char *text);
