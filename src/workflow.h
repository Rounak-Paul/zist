#pragma once

#include <ca_array.h>
#include <stdint.h>

#define ZIST_NODE_KEY_SIZE 24

typedef struct {
    const char *name;
    uint32_t accent;
    const char *const *inputs;
    size_t input_count;
    const char *output;
} Zist_NodeType;

typedef struct {
    char key[ZIST_NODE_KEY_SIZE];
    const Zist_NodeType *type;
    char *title, *source_path;
    float x, y;
} Zist_WorkflowNode;

typedef struct {
    char from[ZIST_NODE_KEY_SIZE], to[ZIST_NODE_KEY_SIZE];
    int input;
} Zist_WorkflowLink;

typedef struct {
    Ca_DynArray nodes, links;
    uint64_t next_id;
} Zist_Workflow;

/** Initialize an empty, editable workflow. */
void zist_workflow_init(Zist_Workflow *workflow);

/** Release a workflow's node and link storage. */
void zist_workflow_destroy(Zist_Workflow *workflow);

/** Insert a node at x and y, copying its optional title and absolute document path. */
Zist_WorkflowNode *zist_workflow_add(Zist_Workflow *workflow, const Zist_NodeType *type, float x, float y,
                                    const char *title, const char *source_path);

/** Find an editable node by its stable key. */
Zist_WorkflowNode *zist_workflow_find(Zist_Workflow *workflow, const char *key);

/** Find a node's position in the model for graph algorithms, or SIZE_MAX. */
size_t zist_workflow_index(const Zist_Workflow *workflow, const char *key);

/** Remove a node and all links that touch it. */
void zist_workflow_remove(Zist_Workflow *workflow, const char *key);

/** Check whether an output on from can connect to the input on to. */
bool zist_workflow_can_link(const Zist_Workflow *workflow, const char *from, const char *to, int input);

/** Move or replace an input link. A null destination disconnects the old input. */
bool zist_workflow_rewire(Zist_Workflow *workflow, const char *from, const char *to, int input,
                          const char *detached, int detached_input);

/** Return the source feeding an input, or NULL when the input is empty. */
const Zist_WorkflowLink *zist_workflow_input(const Zist_Workflow *workflow, const char *key, int input);
