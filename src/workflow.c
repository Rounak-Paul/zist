#include "workflow.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Copy an optional document field into workflow-owned storage. */
static char *copy_field(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Release an individual node's owned document fields. */
static void free_fields(Zist_WorkflowNode *node)
{
    free(node->title);
    free(node->source_path);
}

void zist_workflow_init(Zist_Workflow *workflow)
{
    *workflow = (Zist_Workflow){
        .nodes = CA_DYN_ARRAY_INIT(Zist_WorkflowNode),
        .links = CA_DYN_ARRAY_INIT(Zist_WorkflowLink),
        .next_id = 1,
    };
}

void zist_workflow_destroy(Zist_Workflow *workflow)
{
    Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) free_fields(&nodes[i]);
    ca_dyn_array_destroy(&workflow->links);
    ca_dyn_array_destroy(&workflow->nodes);
}

Zist_WorkflowNode *zist_workflow_add(Zist_Workflow *workflow, const Zist_NodeType *type, float x, float y,
                                    const char *title, const char *source_path)
{
    if (!type || !workflow->next_id) return NULL;
    Zist_WorkflowNode node = {.type = type, .x = x, .y = y,
                              .title = copy_field(title), .source_path = copy_field(source_path)};
    snprintf(node.key, sizeof(node.key), "n%" PRIu64, workflow->next_id);
    if ((title && !node.title) || (source_path && !node.source_path) ||
        !ca_dyn_array_push(&workflow->nodes, &node)) {
        free_fields(&node);
        return NULL;
    }
    ++workflow->next_id;
    return ca_dyn_array_at(&workflow->nodes, workflow->nodes.count - 1);
}

size_t zist_workflow_index(const Zist_Workflow *workflow, const char *key)
{
    if (!key) return SIZE_MAX;
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        if (!strcmp(nodes[i].key, key)) return i;
    }
    return SIZE_MAX;
}

Zist_WorkflowNode *zist_workflow_find(Zist_Workflow *workflow, const char *key)
{
    return ca_dyn_array_at(&workflow->nodes, zist_workflow_index(workflow, key));
}

void zist_workflow_remove(Zist_Workflow *workflow, const char *key)
{
    size_t node = zist_workflow_index(workflow, key);
    if (node == SIZE_MAX) return;
    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = workflow->links.count; i > 0; --i) {
        if (!strcmp(links[i - 1].from, key) || !strcmp(links[i - 1].to, key)) {
            ca_dyn_array_erase_unordered(&workflow->links, i - 1);
        }
    }
    free_fields(ca_dyn_array_at(&workflow->nodes, node));
    ca_dyn_array_erase(&workflow->nodes, node, 1);
}

/** Return the index of an incoming link, or SIZE_MAX for a disconnected input. */
static size_t input_index(const Zist_Workflow *workflow, const char *key, int input)
{
    if (!key) return SIZE_MAX;
    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        if (links[i].input == input && !strcmp(links[i].to, key)) return i;
    }
    return SIZE_MAX;
}

const Zist_WorkflowLink *zist_workflow_input(const Zist_Workflow *workflow, const char *key, int input)
{
    return ca_dyn_array_at_const(&workflow->links, input_index(workflow, key, input));
}

bool zist_workflow_can_link(const Zist_Workflow *workflow, const char *from, const char *to, int input)
{
    size_t src = zist_workflow_index(workflow, from);
    size_t dst = zist_workflow_index(workflow, to);
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    return src != SIZE_MAX && dst != SIZE_MAX && src != dst && nodes[src].type->output &&
           input >= 0 && (size_t)input < nodes[dst].type->input_count;
}

bool zist_workflow_rewire(Zist_Workflow *workflow, const char *from, const char *to, int input,
                          const char *detached, int detached_input)
{
    size_t old = input_index(workflow, detached, detached_input);
    if (!to) return old != SIZE_MAX && ca_dyn_array_erase_unordered(&workflow->links, old);
    if (!zist_workflow_can_link(workflow, from, to, input)) return false;

    Zist_WorkflowLink value = {.input = input};
    snprintf(value.from, sizeof(value.from), "%s", from);
    snprintf(value.to, sizeof(value.to), "%s", to);
    size_t target = input_index(workflow, to, input);
    if (target != SIZE_MAX) {
        *(Zist_WorkflowLink *)ca_dyn_array_at(&workflow->links, target) = value;
    } else if (old != SIZE_MAX) {
        *(Zist_WorkflowLink *)ca_dyn_array_at(&workflow->links, old) = value;
        return true;
    } else {
        return ca_dyn_array_push(&workflow->links, &value);
    }
    if (old != SIZE_MAX && old != target) ca_dyn_array_erase_unordered(&workflow->links, old);
    return true;
}
