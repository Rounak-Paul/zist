#pragma once

#include "attachment.h"
#include "workflow.h"

typedef struct Zist_Runner Zist_Runner;

typedef enum {
    ZIST_RUN_STARTED,        /* text: the user's message, attachments. */
    ZIST_RUN_STEP_STARTED,   /* node, title, provider. */
    ZIST_RUN_STEP_TEXT,      /* node, text: streamed reply delta. */
    ZIST_RUN_STEP_THINKING,  /* node, text: streamed reasoning delta. */
    ZIST_RUN_STEP_ACTIVITY,  /* node, id; started: text (tool), detail (input); success: finished, detail (output), error. */
    ZIST_RUN_STEP_APPROVAL,  /* node, id, text: tool, detail, success: allowed automatically. */
    ZIST_RUN_STEP_FINISHED,  /* node, success, text: failure reason, usage. */
    ZIST_RUN_NOTICE,         /* node, title, text: a step that was skipped or could not be prepared. */
    ZIST_RUN_FINISHED,       /* success, text: failure reason. */
    ZIST_RUN_STATES_CHANGED  /* Step states changed; graph views should redraw. */
} Zist_RunEventType;

typedef enum {
    ZIST_STEP_NONE,
    ZIST_STEP_PENDING,
    ZIST_STEP_RUNNING,
    ZIST_STEP_DONE,
    ZIST_STEP_FAILED,
    ZIST_STEP_SKIPPED
} Zist_StepState;

/** Run events. Strings are borrowed for the duration of the observer call. */
typedef struct {
    Zist_RunEventType type;
    const char *node, *title, *id, *text, *detail;
    Zist_AgentProvider provider;
    bool success, error;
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

/** Use a flow folder for flow-scoped documents. Stops any run and forgets the previous flow's sessions. */
bool zist_runner_set_flow(Zist_Runner *runner, const char *directory);

/** Follow the same flow to a new folder after a rename, keeping sessions and any running message. */
bool zist_runner_move_flow(Zist_Runner *runner, const char *directory);

/**
 * Send a chat message and its attachments through a snapshot of the workflow. Text attachments are inlined into the
 * Chat node's output; images are also sent natively to every agent whose Prompt carries the Chat message.
 * @param message     UTF-8 text; may be empty when there are attachments.
 * @param attachments Copied; at most ZIST_ATTACHMENT_COUNT_LIMIT.
 * @param error       Receives a static reason when the run cannot start.
 */
bool zist_runner_start(Zist_Runner *runner, const Zist_Workflow *workflow, const char *message,
                       const Zist_Attachment *attachments, size_t attachment_count, const char **error);

/** Interrupt running agents and skip steps that have not started. */
void zist_runner_stop(Zist_Runner *runner);

/** Allow every agent's edit and command requests without asking, whatever each node is set to. */
void zist_runner_set_auto_approve(Zist_Runner *runner, bool enabled);

/** Answer an agent's approval request. */
bool zist_runner_approve(Zist_Runner *runner, const char *node, const char *id, bool allow);

/** Close every agent session so the next message starts a new conversation. Ignored while running. */
bool zist_runner_reset(Zist_Runner *runner);

/** Report whether a message is being processed. */
bool zist_runner_busy(const Zist_Runner *runner);

/** Return a node's state in the current or most recent run. */
Zist_StepState zist_runner_step_state(const Zist_Runner *runner, const char *node);

/** Dispatch agent I/O and advance the run. Call every frame; returns true while work is pending. */
bool zist_runner_tick(Zist_Runner *runner);

/** Close all agents and release the runner. */
void zist_runner_destroy(Zist_Runner *runner);
