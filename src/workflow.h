#pragma once

#include "agent.h"

#include <ca_array.h>
#include <stdint.h>

#define ZIST_NODE_KEY_SIZE 24
#define ZIST_MODEL_SIZE 64

typedef enum {
    ZIST_NODE_CHAT,
    ZIST_NODE_DOCUMENT,
    ZIST_NODE_SKILL,
    ZIST_NODE_CONCAT,
    ZIST_NODE_AGENT,
    ZIST_NODE_KIND_COUNT
} Zist_NodeKind;

enum { ZIST_AGENT_PROMPT, ZIST_AGENT_INSTRUCTIONS, ZIST_AGENT_SKILLS };

typedef struct {
    Zist_NodeKind kind;
    const char *id;
    const char *name;
    uint32_t accent;
    const char *const *inputs;
    size_t input_count;
    const char *output;
} Zist_NodeType;

typedef struct {
    Zist_AgentProvider provider;
    Zist_AgentAccess access;
    bool auto_approve;  /* Allow the agent's edit and command requests without asking in the chat. */
    char model[ZIST_MODEL_SIZE];
} Zist_AgentConfig;

/** Where a document node's source path is resolved. */
typedef enum { ZIST_SOURCE_FLOW, ZIST_SOURCE_PROJECT } Zist_SourceScope;

typedef struct {
    char key[ZIST_NODE_KEY_SIZE];
    const Zist_NodeType *type;
    char *title, *source_path;
    Zist_SourceScope scope;
    float x, y;
    Zist_AgentConfig agent;
} Zist_WorkflowNode;

typedef struct {
    char from[ZIST_NODE_KEY_SIZE], to[ZIST_NODE_KEY_SIZE];
    int input;
} Zist_WorkflowLink;

typedef struct {
    Ca_DynArray nodes, links;
    uint64_t next_id;
} Zist_Workflow;

/** Return the static definition of a node kind. */
const Zist_NodeType *zist_node_type(Zist_NodeKind kind);

/** Initialize an empty, editable workflow. */
void zist_workflow_init(Zist_Workflow *workflow);

/** Release a workflow's node and link storage. */
void zist_workflow_destroy(Zist_Workflow *workflow);

/** Remove every node and link, keeping the workflow usable. */
void zist_workflow_clear(Zist_Workflow *workflow);

/**
 * Insert a node at x and y. Only one Chat node may exist.
 * @param title       Optional display title; copied.
 * @param source_path Optional document path relative to the flow folder; copied. Set scope for project files.
 * @return The new node, or NULL when it cannot be added.
 */
Zist_WorkflowNode *zist_workflow_add(Zist_Workflow *workflow, Zist_NodeKind kind, float x, float y,
                                    const char *title, const char *source_path);

/** Replace a node's display title; NULL or empty restores the type name. */
bool zist_workflow_set_title(Zist_WorkflowNode *node, const char *title);

/** Return a node's display title. */
const char *zist_workflow_title(const Zist_WorkflowNode *node);

/** Find an editable node by its stable key. */
Zist_WorkflowNode *zist_workflow_find(Zist_Workflow *workflow, const char *key);

/** Find the workflow's Chat entry node, or NULL. */
const Zist_WorkflowNode *zist_workflow_chat(const Zist_Workflow *workflow);

/** Find a node's position in the model for graph algorithms, or SIZE_MAX. */
size_t zist_workflow_index(const Zist_Workflow *workflow, const char *key);

/** Remove a node and all links that touch it. */
void zist_workflow_remove(Zist_Workflow *workflow, const char *key);

/** Check whether an output on from can connect to the input on to without creating a cycle. */
bool zist_workflow_can_link(const Zist_Workflow *workflow, const char *from, const char *to, int input);

/** Move or replace an input link. A null destination disconnects the old input. */
bool zist_workflow_rewire(Zist_Workflow *workflow, const char *from, const char *to, int input,
                          const char *detached, int detached_input);

/** Return the source feeding an input, or NULL when the input is empty. */
const Zist_WorkflowLink *zist_workflow_input(const Zist_Workflow *workflow, const char *key, int input);

/** Replace the workflow with a Chat node wired to one agent's Prompt, like a single CLI session. */
bool zist_workflow_default(Zist_Workflow *workflow, Zist_AgentProvider provider);

/**
 * Describe the agents left to right as "Title · Provider → …", omitting a provider that equals the title.
 * @return The number of agents; out is empty when there are none.
 */
size_t zist_workflow_describe(const Zist_Workflow *workflow, char *out, size_t size);

/** Serialize the workflow as an owned JSON document, or NULL on allocation failure. */
char *zist_workflow_serialize(const Zist_Workflow *workflow);

/**
 * Replace the workflow with a serialized one. Unknown nodes and invalid links are skipped.
 * @return false when json is not a workflow document; the workflow is then unchanged.
 */
bool zist_workflow_parse(Zist_Workflow *workflow, const char *json);
