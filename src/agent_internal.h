#pragma once

#include "agent.h"
#include "cli_process.h"

#include <yyjson.h>

typedef struct Zist_Approval {
    struct Zist_Approval *next;
    char *id;
    yyjson_doc *request;
} Zist_Approval;

struct Zist_AgentDriver {
    bool (*start)(Zist_Agent *, const char *, const Zist_AgentOptions *);
    void (*receive)(Zist_Agent *, yyjson_val *);
    bool (*send)(Zist_Agent *, const Zist_AgentInput *);
    bool (*interrupt)(Zist_Agent *);
    bool (*approve)(Zist_Agent *, yyjson_val *, bool);
    bool (*refresh)(Zist_Agent *);
    void (*dispose)(Zist_Agent *);
};

struct Zist_Agent {
    const Zist_AgentDriver *driver;
    Zist_CliProcess *process;
    Zist_AgentObserver observe;
    void *context;
    void *driver_state;
    Zist_Approval *approvals;
    char *session;
    char *model;
    bool read_only, ready, busy, streamed, cancelled;
    bool limited;  /* The driver saw the provider refuse the active turn for a usage limit. */
};

extern const Zist_AgentDriver zist_codex_driver;
extern const Zist_AgentDriver zist_claude_driver;
extern const Zist_AgentDriver zist_cursor_driver;

/** Receive a CLI stdout record or process exit; passed to the shared transport. */
void zist_agent_receive_line(const char *line, void *context);
void zist_agent_process_ended(int status, void *context);

/** Deep-copy a user turn for a driver that must send it later, or NULL on allocation failure. */
Zist_AgentInput *zist_agent_input_copy(const Zist_AgentInput *input);

/** Release a copy made by zist_agent_input_copy; NULL is ignored. */
void zist_agent_input_free(Zist_AgentInput *input);

/** Queue a JSON request. Takes ownership of the document, including on failure. */
bool zist_agent_write(Zist_Agent *agent, yyjson_mut_doc *doc);

/** Notify the observer with a normalized event. */
void zist_agent_emit(Zist_Agent *agent, Zist_AgentEvent event);

/** Mark the provider ready and disarm the CLI handshake timeout. */
void zist_agent_ready(Zist_Agent *agent);

/** Set the session ID and publish it to the observer. */
bool zist_agent_set_session(Zist_Agent *agent, const char *id);

/** Save a permission request for a later answer and notify the observer. */
void zist_agent_request_approval(Zist_Agent *agent, yyjson_val *request, const char *id,
                                 const char *tool, const char *detail);

/** Finish the active turn and retire any unanswered approvals. */
void zist_agent_finish(Zist_Agent *agent, bool success, const char *message);

/** Return a UTF-8 copy of a nullable string. */
char *zist_agent_copy(const char *text);

/** Append text, or its first size bytes, to an owned growing buffer. On failure the buffer becomes and stays NULL. */
void zist_agent_append(char **buffer, size_t *length, const char *text);
void zist_agent_append_bytes(char **buffer, size_t *length, const char *text, size_t size);

/** Get the string or unsigned integer at an object key. */
const char *zist_json_str(yyjson_val *object, const char *key);
uint64_t zist_json_uint(yyjson_val *object, const char *key);
