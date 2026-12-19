#pragma once

#include "agent.h"

#include <ca_array.h>
#include <stdint.h>

#define ZIST_NODE_KEY_SIZE 24
#define ZIST_MODEL_SIZE 128
#define ZIST_PATTERN_SIZE 128
#define ZIST_LOOP_LIMIT 20

typedef enum {
    ZIST_NODE_CHAT,
    ZIST_NODE_DOCUMENT,
    ZIST_NODE_SKILL,
    ZIST_NODE_CONCAT,
    ZIST_NODE_AGENT,
    ZIST_NODE_DECISION,
    ZIST_NODE_LOOP,
    ZIST_NODE_MERGE,
    ZIST_NODE_KIND_COUNT
} Zist_NodeKind;

enum { ZIST_AGENT_PROMPT, ZIST_AGENT_INSTRUCTIONS, ZIST_AGENT_SKILLS };
enum { ZIST_DECISION_VALUE };
enum { ZIST_DECISION_PASS, ZIST_DECISION_FAIL };
enum { ZIST_LOOP_START, ZIST_LOOP_FEEDBACK };
enum { ZIST_NODE_INPUT_LIMIT = 3, ZIST_NODE_OUTPUT_LIMIT = 2 };

typedef struct {
    Zist_NodeKind kind;
    const char *id;
    const char *name;
    uint32_t accent;
    const char *const *inputs;
    size_t input_count;
    const char *const *outputs;
    size_t output_count;
} Zist_NodeType;

typedef struct {
    Zist_AgentProvider provider;
    Zist_AgentAccess access;
    bool auto_approve;  /* Allow the agent's edit and command requests without asking in the chat. */
    bool fallback;      /* Continue on another installed provider when this one's usage limit is reached. */
    bool share_history; /* Tell the agent what the user and the other agents said in earlier messages. */
    bool use_memory;    /* Give the agent the project's memory and let it add to it. */
    char model[ZIST_MODEL_SIZE];
} Zist_AgentConfig;

/** How a Decision node chooses between its Pass and Fail outputs. */
typedef enum {
    ZIST_DECISION_CONTAINS,    /* Pass when the value contains the pattern. */
    ZIST_DECISION_STARTS_WITH, /* Pass when a line of the value starts with the pattern, ignoring Markdown markers. */
    ZIST_DECISION_EQUALS,      /* Pass when the trimmed value equals the pattern. */
    ZIST_DECISION_ASK,         /* Pause the run and let the user choose, optionally with a note. */
    ZIST_DECISION_MODE_COUNT
} Zist_DecisionMode;

typedef struct {
    Zist_DecisionMode mode;
    bool case_sensitive;
    char pattern[ZIST_PATTERN_SIZE];
} Zist_DecisionConfig;

typedef struct {
    int max_iterations;  /* Passes through the loop body, counting the first; 1 to ZIST_LOOP_LIMIT. */
} Zist_LoopConfig;

/** Where a document node's source path is resolved. */
typedef enum { ZIST_SOURCE_FLOW, ZIST_SOURCE_PROJECT } Zist_SourceScope;

typedef struct {
    char key[ZIST_NODE_KEY_SIZE];
    const Zist_NodeType *type;
    char *title, *source_path;
    Zist_SourceScope scope;
    float x, y;
    Zist_AgentConfig agent;
    Zist_DecisionConfig decision;
    Zist_LoopConfig loop;
} Zist_WorkflowNode;

/** A wire from one of a node's outputs to another node's input. Each input accepts one link. */
typedef struct {
    char from[ZIST_NODE_KEY_SIZE], to[ZIST_NODE_KEY_SIZE];
    int output, input;
} Zist_WorkflowLink;

typedef struct {
    Ca_DynArray nodes, links;
    uint64_t next_id;
} Zist_Workflow;

/** Return the static definition of a node kind. */
const Zist_NodeType *zist_node_type(Zist_NodeKind kind);

/** Return the display name of a decision mode. */
const char *zist_decision_mode_name(Zist_DecisionMode mode);

/** Report whether a link is a Loop node's Feedback wire, the only kind of link allowed to close a cycle. */
bool zist_workflow_is_feedback(const Zist_Workflow *workflow, const Zist_WorkflowLink *link);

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

/**
 * Check whether output on from can feed input on to. Only a Loop's Feedback input may close a cycle; every other
 * link must keep the graph acyclic once Feedback wires are set aside.
 */
bool zist_workflow_can_link(const Zist_Workflow *workflow, const char *from, int output, const char *to, int input);

/** Move or replace an input link. A null destination disconnects the old input. */
bool zist_workflow_rewire(Zist_Workflow *workflow, const char *from, int output, const char *to, int input,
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
