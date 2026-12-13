#include "workflow.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

static const char *const agent_inputs[] = {"Prompt", "Instructions", "Skills"};
static const char *const concat_inputs[] = {"Text A", "Text B"};

static const Zist_NodeType node_types[ZIST_NODE_KIND_COUNT] = {
    [ZIST_NODE_CHAT] = {.kind = ZIST_NODE_CHAT, .id = "chat", .name = "Chat", .accent = 0x1F3A44FF,
                        .output = "Message"},
    [ZIST_NODE_DOCUMENT] = {.kind = ZIST_NODE_DOCUMENT, .id = "document", .name = "Document",
                            .accent = 0x223D35FF, .output = "Text"},
    [ZIST_NODE_SKILL] = {.kind = ZIST_NODE_SKILL, .id = "skill", .name = "Skill", .accent = 0x372E4CFF,
                         .output = "Skill"},
    [ZIST_NODE_CONCAT] = {.kind = ZIST_NODE_CONCAT, .id = "concat", .name = "Concat", .accent = 0x24364AFF,
                          .inputs = concat_inputs, .input_count = 2, .output = "Text"},
    [ZIST_NODE_AGENT] = {.kind = ZIST_NODE_AGENT, .id = "agent", .name = "Agent", .accent = 0x3F3426FF,
                         .inputs = agent_inputs, .input_count = 3, .output = "Reply"},
};

static const char *const provider_ids[ZIST_PROVIDER_COUNT] = {"claude", "codex"};
static const char *const access_ids[ZIST_ACCESS_COUNT] = {"none", "read", "ask", "edit"};

const Zist_NodeType *zist_node_type(Zist_NodeKind kind)
{
    return kind < ZIST_NODE_KIND_COUNT ? &node_types[kind] : NULL;
}

/** Copy an optional text field into workflow-owned storage. */
static char *copy_field(const char *text)
{
    if (!text || !*text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Release an individual node's owned fields. */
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

void zist_workflow_clear(Zist_Workflow *workflow)
{
    Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) free_fields(&nodes[i]);
    ca_dyn_array_clear(&workflow->nodes);
    ca_dyn_array_clear(&workflow->links);
    workflow->next_id = 1;
}

void zist_workflow_destroy(Zist_Workflow *workflow)
{
    zist_workflow_clear(workflow);
    ca_dyn_array_destroy(&workflow->links);
    ca_dyn_array_destroy(&workflow->nodes);
}

const Zist_WorkflowNode *zist_workflow_chat(const Zist_Workflow *workflow)
{
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        if (nodes[i].type->kind == ZIST_NODE_CHAT) return &nodes[i];
    }
    return NULL;
}

/** Insert a node with an explicit key, used by both creation and loading. */
static Zist_WorkflowNode *insert(Zist_Workflow *workflow, const Zist_NodeType *type, const char *key,
                                 float x, float y, const char *title, const char *source_path)
{
    if (!type || (type->kind == ZIST_NODE_CHAT && zist_workflow_chat(workflow))) return NULL;
    Zist_WorkflowNode node = {.type = type, .x = x, .y = y,
                              .title = copy_field(title), .source_path = copy_field(source_path),
                              .agent = {.provider = ZIST_PROVIDER_CLAUDE, .access = ZIST_ACCESS_ASK}};
    snprintf(node.key, sizeof(node.key), "%s", key);
    if ((title && *title && !node.title) || (source_path && *source_path && !node.source_path) ||
        !ca_dyn_array_push(&workflow->nodes, &node)) {
        free_fields(&node);
        return NULL;
    }
    return ca_dyn_array_at(&workflow->nodes, workflow->nodes.count - 1);
}

Zist_WorkflowNode *zist_workflow_add(Zist_Workflow *workflow, Zist_NodeKind kind, float x, float y,
                                    const char *title, const char *source_path)
{
    if (!workflow->next_id) return NULL;
    char key[ZIST_NODE_KEY_SIZE];
    snprintf(key, sizeof(key), "n%" PRIu64, workflow->next_id);
    Zist_WorkflowNode *node = insert(workflow, zist_node_type(kind), key, x, y, title, source_path);
    if (node) ++workflow->next_id;
    return node;
}

bool zist_workflow_set_title(Zist_WorkflowNode *node, const char *title)
{
    char *copy = copy_field(title);
    if (title && *title && !copy) return false;
    free(node->title);
    node->title = copy;
    return true;
}

const char *zist_workflow_title(const Zist_WorkflowNode *node)
{
    return node->title ? node->title : node->type->name;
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

/** Report whether target can be reached from start by following links downstream. */
static bool reaches(const Zist_Workflow *workflow, size_t start, size_t target)
{
    size_t count = workflow->nodes.count;
    size_t *stack = malloc(count * sizeof(*stack));
    bool *seen = calloc(count, sizeof(*seen));
    bool found = !stack || !seen;
    size_t depth = 0;
    if (!found) {
        stack[depth++] = start;
        seen[start] = true;
    }
    const Zist_WorkflowLink *links = workflow->links.data;
    while (!found && depth) {
        size_t node = stack[--depth];
        if (node == target) {
            found = true;
            break;
        }
        const char *key = ((const Zist_WorkflowNode *)workflow->nodes.data)[node].key;
        for (size_t i = 0; i < workflow->links.count; ++i) {
            if (strcmp(links[i].from, key)) continue;
            size_t next = zist_workflow_index(workflow, links[i].to);
            if (next != SIZE_MAX && !seen[next]) {
                seen[next] = true;
                stack[depth++] = next;
            }
        }
    }
    free(stack);
    free(seen);
    return found;
}

bool zist_workflow_can_link(const Zist_Workflow *workflow, const char *from, const char *to, int input)
{
    size_t src = zist_workflow_index(workflow, from);
    size_t dst = zist_workflow_index(workflow, to);
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    return src != SIZE_MAX && dst != SIZE_MAX && src != dst && nodes[src].type->output &&
           input >= 0 && (size_t)input < nodes[dst].type->input_count && !reaches(workflow, dst, src);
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

/** Find the index of id in a table of persisted identifiers, or count when absent. */
static size_t lookup(const char *const *ids, size_t count, const char *id)
{
    size_t i = 0;
    while (i < count && (!id || strcmp(ids[i], id))) ++i;
    return i;
}

char *zist_workflow_serialize(const Zist_Workflow *workflow)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    if (!root) {
        yyjson_mut_doc_free(doc);
        return NULL;
    }
    yyjson_mut_doc_set_root(doc, root);
    bool ok = yyjson_mut_obj_add_uint(doc, root, "version", 1);
    yyjson_mut_val *nodes = yyjson_mut_obj_add_arr(doc, root, "nodes");
    yyjson_mut_val *links = yyjson_mut_obj_add_arr(doc, root, "links");
    ok = ok && nodes && links;

    const Zist_WorkflowNode *node = workflow->nodes.data;
    for (size_t i = 0; ok && i < workflow->nodes.count; ++i, ++node) {
        yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, nodes);
        ok = item && yyjson_mut_obj_add_str(doc, item, "key", node->key) &&
             yyjson_mut_obj_add_str(doc, item, "type", node->type->id) &&
             yyjson_mut_obj_add_real(doc, item, "x", node->x) &&
             yyjson_mut_obj_add_real(doc, item, "y", node->y) &&
             (!node->title || yyjson_mut_obj_add_str(doc, item, "title", node->title)) &&
             (!node->source_path || yyjson_mut_obj_add_str(doc, item, "source", node->source_path)) &&
             (!node->source_path || node->scope != ZIST_SOURCE_PROJECT ||
              yyjson_mut_obj_add_str(doc, item, "scope", "project"));
        if (ok && node->type->kind == ZIST_NODE_AGENT) {
            ok = yyjson_mut_obj_add_str(doc, item, "provider", provider_ids[node->agent.provider]) &&
                 yyjson_mut_obj_add_str(doc, item, "access", access_ids[node->agent.access]) &&
                 (!node->agent.model[0] || yyjson_mut_obj_add_str(doc, item, "model", node->agent.model)) &&
                 (!node->agent.auto_approve || yyjson_mut_obj_add_bool(doc, item, "auto_approve", true));
        }
    }
    const Zist_WorkflowLink *link = workflow->links.data;
    for (size_t i = 0; ok && i < workflow->links.count; ++i, ++link) {
        yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, links);
        ok = item && yyjson_mut_obj_add_str(doc, item, "from", link->from) &&
             yyjson_mut_obj_add_str(doc, item, "to", link->to) &&
             yyjson_mut_obj_add_int(doc, item, "input", link->input);
    }
    char *json = ok ? yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, NULL) : NULL;
    yyjson_mut_doc_free(doc);
    return json;
}

bool zist_workflow_default(Zist_Workflow *workflow, Zist_AgentProvider provider)
{
    zist_workflow_clear(workflow);
    Zist_WorkflowNode *chat = zist_workflow_add(workflow, ZIST_NODE_CHAT, 40, 80, NULL, NULL);
    if (!chat) return false;
    char chat_key[ZIST_NODE_KEY_SIZE];
    snprintf(chat_key, sizeof(chat_key), "%s", chat->key);
    Zist_WorkflowNode *agent = zist_workflow_add(workflow, ZIST_NODE_AGENT, 300, 60,
                                                 zist_agent_provider_name(provider), NULL);
    if (!agent) return false;
    agent->agent.provider = provider;
    return zist_workflow_rewire(workflow, chat_key, agent->key, ZIST_AGENT_PROMPT, NULL, 0);
}

size_t zist_workflow_describe(const Zist_Workflow *workflow, char *out, size_t size)
{
    enum { DESCRIBED_LIMIT = 64 };
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    const Zist_WorkflowNode *ordered[DESCRIBED_LIMIT];
    size_t agents = 0, shown = 0;
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        if (nodes[i].type->kind != ZIST_NODE_AGENT) continue;
        ++agents;
        if (shown == DESCRIBED_LIMIT) continue;
        size_t at = shown++;
        while (at > 0 && ordered[at - 1]->x > nodes[i].x) {
            ordered[at] = ordered[at - 1];
            --at;
        }
        ordered[at] = &nodes[i];
    }
    if (!size) return agents;
    out[0] = '\0';
    size_t length = 0;
    for (size_t i = 0; i < shown && length + 1 < size; ++i) {
        const char *title = zist_workflow_title(ordered[i]);
        const char *provider = zist_agent_provider_name(ordered[i]->agent.provider);
        const char *separator = i ? "  →  " : "";
        int written = strcmp(title, provider) ?
            snprintf(out + length, size - length, "%s%s · %s", separator, title, provider) :
            snprintf(out + length, size - length, "%s%s", separator, title);
        if (written < 0) break;
        length += (size_t)written;
    }
    return agents;
}

/** Return a numeric JSON value as a float, or zero when absent. */
static float json_float(yyjson_val *object, const char *key)
{
    yyjson_val *value = yyjson_obj_get(object, key);
    return yyjson_is_num(value) ? (float)yyjson_get_num(value) : 0.0f;
}

bool zist_workflow_parse(Zist_Workflow *workflow, const char *json)
{
    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_val *nodes = yyjson_obj_get(root, "nodes");
    yyjson_val *links = yyjson_obj_get(root, "links");
    if (!yyjson_is_arr(nodes) || !yyjson_is_arr(links)) {
        yyjson_doc_free(doc);
        return false;
    }

    zist_workflow_clear(workflow);
    uint64_t next_id = 1;
    size_t index, count;
    yyjson_val *item;
    yyjson_arr_foreach(nodes, index, count, item) {
        const char *key = yyjson_get_str(yyjson_obj_get(item, "key"));
        size_t kind = 0;
        const char *type = yyjson_get_str(yyjson_obj_get(item, "type"));
        while (kind < ZIST_NODE_KIND_COUNT && (!type || strcmp(node_types[kind].id, type))) ++kind;
        if (!key || !*key || strlen(key) >= ZIST_NODE_KEY_SIZE || kind == ZIST_NODE_KIND_COUNT ||
            zist_workflow_index(workflow, key) != SIZE_MAX) continue;
        Zist_WorkflowNode *node = insert(workflow, &node_types[kind], key, json_float(item, "x"),
                                         json_float(item, "y"), yyjson_get_str(yyjson_obj_get(item, "title")),
                                         yyjson_get_str(yyjson_obj_get(item, "source")));
        if (!node) continue;
        const char *scope = yyjson_get_str(yyjson_obj_get(item, "scope"));
        if (node->source_path && scope && !strcmp(scope, "project")) node->scope = ZIST_SOURCE_PROJECT;
        uint64_t number;
        if (sscanf(key, "n%" SCNu64, &number) == 1 && number >= next_id) next_id = number + 1;
        if (kind != ZIST_NODE_AGENT) continue;
        size_t provider = lookup(provider_ids, ZIST_PROVIDER_COUNT, yyjson_get_str(yyjson_obj_get(item, "provider")));
        size_t access = lookup(access_ids, ZIST_ACCESS_COUNT, yyjson_get_str(yyjson_obj_get(item, "access")));
        if (provider < ZIST_PROVIDER_COUNT) node->agent.provider = (Zist_AgentProvider)provider;
        if (access < ZIST_ACCESS_COUNT) node->agent.access = (Zist_AgentAccess)access;
        const char *model = yyjson_get_str(yyjson_obj_get(item, "model"));
        if (model) snprintf(node->agent.model, sizeof(node->agent.model), "%s", model);
        node->agent.auto_approve = yyjson_is_true(yyjson_obj_get(item, "auto_approve"));
    }
    workflow->next_id = next_id;
    yyjson_arr_foreach(links, index, count, item) {
        yyjson_val *input = yyjson_obj_get(item, "input");
        const char *from = yyjson_get_str(yyjson_obj_get(item, "from"));
        const char *to = yyjson_get_str(yyjson_obj_get(item, "to"));
        if (yyjson_is_int(input) && !zist_workflow_input(workflow, to, (int)yyjson_get_int(input))) {
            zist_workflow_rewire(workflow, from, to, (int)yyjson_get_int(input), NULL, 0);
        }
    }
    yyjson_doc_free(doc);
    return true;
}
