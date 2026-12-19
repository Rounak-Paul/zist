#pragma once

#include "attachment.h"
#include "memory.h"
#include "workflow.h"

#include <yyjson.h>

typedef struct Zist_Runner Zist_Runner;

typedef enum {
    ZIST_RUN_STARTED,          /* text: the user's message, title: the flow it runs through, attachments. */
    ZIST_RUN_STEP_STARTED,     /* node, title, provider, iteration. */
    ZIST_RUN_STEP_TEXT,        /* node, text: streamed reply delta. */
    ZIST_RUN_STEP_THINKING,    /* node, text: streamed reasoning delta. */
    ZIST_RUN_STEP_ACTIVITY,    /* node, id; started: text (tool), detail (input); success: finished, detail (output), error. */
    ZIST_RUN_STEP_APPROVAL,    /* node, id, text: tool, detail, success: allowed automatically. */
    ZIST_RUN_STEP_FINISHED,    /* node, success, text: failure reason, usage. */
    ZIST_RUN_STEP_PAUSED,      /* node, text: why the step stopped; it runs again when the run resumes. */
    ZIST_RUN_NOTICE,           /* node, title, text: a step that was skipped, switched, or could not be prepared. */
    ZIST_RUN_DECISION,         /* node, title, success: Pass, text: the rule or the user's note. */
    ZIST_RUN_DECISION_REQUEST, /* node, title, text: the value to judge. Answer with zist_runner_decide. */
    ZIST_RUN_LOOP,             /* node, title, iteration: the pass that starts now, detail: the feedback. */
    ZIST_RUN_MEMORY,           /* node, title, text: a fact an agent added to the project's memory. */
    ZIST_RUN_PAUSED,           /* node: the step that stopped the run, if any, text: why. Resume or discard. */
    ZIST_RUN_RESUMED,          /* A paused or failed run continues. */
    ZIST_RUN_FINISHED,         /* success, text: failure reason. */
    ZIST_RUN_STATES_CHANGED,   /* Step states changed; graph views should redraw. */
    ZIST_RUN_CHECKPOINT,       /* The conversation changed in a way worth saving. */
    ZIST_RUN_CLEARING,         /* The conversation is about to be emptied or replaced; save it now. */
    ZIST_RUN_CLEARED           /* The conversation was emptied or replaced; transcripts should start over. */
} Zist_RunEventType;

typedef enum {
    ZIST_STEP_NONE,
    ZIST_STEP_PENDING,
    ZIST_STEP_RUNNING,
    ZIST_STEP_WAITING,   /* A Decision waiting for the user. */
    ZIST_STEP_BLOCKED,   /* Stopped by the user or a usage limit; runs again on resume. */
    ZIST_STEP_DONE,
    ZIST_STEP_FAILED,
    ZIST_STEP_SKIPPED,
    ZIST_STEP_BYPASSED   /* On a Decision branch that was not taken. */
} Zist_StepState;

/** Whether a message is being processed, is paused, or the runner is free for a new one. */
typedef enum { ZIST_RUN_IDLE, ZIST_RUN_ACTIVE, ZIST_RUN_HALTED } Zist_RunPhase;

/**
 * Run events. Strings are borrowed for the duration of the observer call. replay is set while
 * zist_runner_load publishes a restored conversation, so observers can redraw without treating it as new work.
 */
typedef struct {
    Zist_RunEventType type;
    const char *node, *title, *id, *text, *detail;
    Zist_AgentProvider provider;
    bool success, error, replay;
    int iteration;
    Zist_AgentUsage usage;
    const Zist_Attachment *attachments;
    size_t attachment_count;
} Zist_RunEvent;

/** Receive a run event on the UI thread. Observers must not destroy the runner from the callback. */
typedef void (*Zist_RunObserver)(const Zist_RunEvent *event, void *context);

/** Create a runner with no project; agent sessions open in the project set later. */
Zist_Runner *zist_runner_create(void);

/** Register an observer. Returns false when it cannot be stored. */
bool zist_runner_observe(Zist_Runner *runner, Zist_RunObserver observer, void *context);

/** Use root as the agents' working directory, ending the conversation and any active run. */
bool zist_runner_set_project(Zist_Runner *runner, const char *root);

/**
 * Send the next messages through another flow; the folder's name is the flow's name. The conversation continues: the
 * new flow's agents are told what was said before. A running message is paused and resumes only in its own flow.
 */
bool zist_runner_set_flow(Zist_Runner *runner, const char *directory);

/** Rename a flow throughout the conversation: in its messages, its agents' sessions, and the paused run. */
void zist_runner_rename_flow(Zist_Runner *runner, const char *previous, const char *current);

/** Follow the active flow to a new folder after a rename, renaming it throughout the conversation. */
bool zist_runner_move_flow(Zist_Runner *runner, const char *directory);

/** Give agents the project's memory and store the facts they add. The memory is borrowed; NULL turns it off. */
void zist_runner_set_memory(Zist_Runner *runner, Zist_Memory *memory);

/**
 * Send a chat message and its attachments through a snapshot of the workflow. A paused run is discarded first.
 * Text attachments are inlined into the Chat node's output; images are also sent natively to every agent whose
 * Prompt carries the Chat message.
 * @param message     UTF-8 text; may be empty when there are attachments.
 * @param attachments Copied; at most ZIST_ATTACHMENT_COUNT_LIMIT.
 * @param error       Receives a static reason when the run cannot start.
 */
bool zist_runner_start(Zist_Runner *runner, const Zist_Workflow *workflow, const char *message,
                       const Zist_Attachment *attachments, size_t attachment_count, const char **error);

/** Pause the active run: interrupt running agents and keep every unfinished step for zist_runner_resume. */
void zist_runner_stop(Zist_Runner *runner);

/**
 * Continue a paused run, or retry the failed steps of the last finished one. Agent steps that have not finished
 * take their provider, model, access, and switches from the workflow's node with the same key, so an agent whose
 * usage ran out can be switched to another provider first. A provider that is new to the node is told the
 * conversation so far.
 * @param error Receives a static reason when there is nothing to resume.
 */
bool zist_runner_resume(Zist_Runner *runner, const Zist_Workflow *workflow, const char **error);

/** End a paused run without running the rest of it. */
void zist_runner_discard(Zist_Runner *runner);

/** Report whether zist_runner_resume would continue a paused run or retry failed steps. */
bool zist_runner_can_resume(const Zist_Runner *runner);

/**
 * Answer a Decision waiting for the user. While the run is paused the answer is kept and takes effect on resume.
 * @param note Optional text appended to the value as "Reviewer note", for the branch that follows.
 */
bool zist_runner_decide(Zist_Runner *runner, const char *node, bool pass, const char *note);

/** Allow every agent's edit and command requests without asking, whatever each node is set to. */
void zist_runner_set_auto_approve(Zist_Runner *runner, bool enabled);

/**
 * Set how many tokens an agent's conversation may grow to before its CLI compacts it. Sessions pick the new limit up
 * when they next take a prompt.
 * @param tokens The limit, or 0 to leave each CLI's own.
 */
void zist_runner_set_context_limit(Zist_Runner *runner, uint32_t tokens);

/** Answer an agent's approval request. */
bool zist_runner_approve(Zist_Runner *runner, const char *node, const char *id, bool allow);

/** Close every agent session and forget the conversation so the next message starts a new one. Ignored while active. */
bool zist_runner_reset(Zist_Runner *runner);

/** Report whether a message is being processed. A paused run is not busy. */
bool zist_runner_busy(const Zist_Runner *runner);

/** Report whether the runner is idle, processing a message, or paused. */
Zist_RunPhase zist_runner_phase(const Zist_Runner *runner);

/**
 * Read one message of the conversation, oldest first.
 * @param message Receives the message text, borrowed until the conversation changes.
 * @param flow    Receives the name of the flow the message ran through.
 * @return false when index is past the last message.
 */
bool zist_runner_turn(const Zist_Runner *runner, size_t index, const char **message, const char **flow);

/** Return the flow the current or last run went through, or NULL when there is no run. Resume needs that flow active. */
const char *zist_runner_run_flow(const Zist_Runner *runner);

/** Return the number of messages in the conversation. */
size_t zist_runner_turn_count(const Zist_Runner *runner);

/** Return the first message of the conversation, or NULL when there is none. */
const char *zist_runner_first_message(const Zist_Runner *runner);

/** Return a node's state in the current or most recent run. */
Zist_StepState zist_runner_step_state(const Zist_Runner *runner, const char *node);

/**
 * Write the conversation into object: every message with each agent's reply, each agent's CLI session, and a paused
 * or failed run's steps so it can be resumed after a restart.
 */
bool zist_runner_save(const Zist_Runner *runner, yyjson_mut_doc *doc, yyjson_mut_val *object);

/**
 * Replace the conversation with one written by zist_runner_save, then publish it to observers as replayed events.
 * Only allowed while the runner is not active. A saved paused run comes back paused.
 * @param error Receives a static reason when the conversation cannot be restored; the runner is then unchanged.
 */
bool zist_runner_load(Zist_Runner *runner, yyjson_val *object, const char **error);

/** Dispatch agent I/O and advance the run. Call every frame; returns true while work is pending. */
bool zist_runner_tick(Zist_Runner *runner);

/** Close all agents and release the runner. */
void zist_runner_destroy(Zist_Runner *runner);
