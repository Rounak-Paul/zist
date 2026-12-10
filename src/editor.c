#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "editor.h"
#include "chat.h"
#include "file_workspace.h"
#include "flow.h"
#include "markdown.h"
#include "navigation.h"
#include "project.h"
#include "runner.h"
#include "theme.h"
#include "workflow.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <ca_node_graph.h>
#include <uv.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char editor_css[] =
    ".zist-editor-split { height: 100%; flex-grow: 1; flex-basis: 1px;"
        " min-width: 0px; min-height: 0px; overflow: hidden; background: var(--zist-surface); }"
    ".zist-workspace { height: 100%; flex-grow: 1; min-width: 0px; min-height: 0px; overflow: hidden;"
        " background: var(--zist-bg); }"
    ".zist-graph-page { width: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px;"
        " overflow: hidden; background: var(--zist-bg); }"
    ".zist-graph-header { width: 100%; flex-shrink: 0; background: var(--zist-bg); }"
    ".zist-toolbar { width: 100%; min-height: 44px; padding: 9px 12px; gap: 2px; flex-wrap: wrap;"
        " align-items: center; flex-shrink: 0; }"
    ".zist-toolbar-spacer { flex-grow: 1; min-width: 8px; }"
    ".zist-props { width: 100%; padding: 0px 12px 10px 12px; gap: 8px; flex-wrap: wrap; align-items: center; }"
    ".zist-props-label { color: var(--zist-muted); font-size: 11px; }"
    ".zist-props-input { width: 150px; height: 28px; padding: 4px 8px; font-size: 12px; }"
    ".zist-seg { padding: 2px; gap: 2px; border-radius: 7px; background: var(--zist-surface); align-items: center; }"
    ".zist-seg-btn { height: 24px; padding: 0px 10px; border-width: 0px; border-radius: 5px; background: transparent;"
        " color: var(--zist-muted); font-size: 12px; transition: background-color 120ms ease, color 120ms ease; }"
    ".zist-seg-btn:hover { color: var(--zist-text); }"
    ".zist-seg-btn.active { background: var(--zist-selected); color: var(--zist-text); }"
    ".zist-canvas-host { position: absolute; top: 44px; bottom: 28px; left: 0px; right: 0px; overflow: hidden; }"
    ".ca-ng-canvas.zist-canvas { flex-grow: 1; width: 100%; height: 100%; min-height: 0px;"
        " background: var(--zist-bg); overflow: hidden; }"
    ".ca-ng-grid { background: #141b1d; }"
    ".ca-ng-grid.major { background: #182124; }"
    ".ca-ng-node { background: var(--zist-raised); border-color: var(--zist-edge); border-radius: 7px;"
        " shadow-color: transparent; }"
    ".ca-ng-node:hover { border-color: #33423f; }"
    ".ca-ng-node.selected { border-color: var(--zist-accent); }"
    ".ca-ng-title { color: var(--zist-text); font-size: 13px; font-weight: bold; }"
    ".ca-ng-badge { color: var(--zist-muted); font-size: 10px; }"
    ".ca-ng-pin-label { color: var(--zist-dim); font-size: 12px; }"
    ".ca-ng-separator { background: var(--zist-edge); }"
    ".ca-ng-link { background: var(--zist-accent); }"
    ".ca-ng-wire.dimmed { opacity: 0.5; }"
    ".zist-status { position: absolute; bottom: 0px; left: 0px; width: 100%; height: 28px; align-items: center;"
        " gap: 12px; padding: 0px 14px; background: var(--zist-bg); overflow: hidden; }"
    ".zist-count { color: var(--zist-muted); font-size: 11px; flex-shrink: 0; }"
    ".zist-hint { color: var(--zist-faint); font-size: 11px; flex-grow: 1; min-width: 0px; text-align: right; }"
    ".zist-empty { max-width: 320px; color: var(--zist-muted); font-size: 13px; }";

enum { NODE_WIDTH = 182, NODE_SPACING_X = 216, NODE_SPACING_Y = 152 };
enum { PAGE_CHAT, PAGE_GRAPH };
enum { MENU_COUNT = 3, MENU_ITEM_COUNT = 19 };

/** Title bar menu actions handled by the editor itself; COMMAND_NAVIGATION forwards to the Inspector. */
typedef enum { COMMAND_CHAT, COMMAND_GRAPH, COMMAND_FIT, COMMAND_SIDEBAR, COMMAND_NAVIGATION } EditorCommand;

#ifdef __APPLE__
#define SHORTCUT(label, key) label "    ⌘" key
#else
#define SHORTCUT(label, key) label "    Ctrl+" key
#endif
static const uint64_t save_delay_ns = 400000000ULL;

static const Zist_NodeKind toolbar_kinds[] = {ZIST_NODE_CHAT, ZIST_NODE_AGENT, ZIST_NODE_CONCAT};
static const char *const toolbar_labels[] = {
    CA_ICON_NF_COD_COMMENT "  Chat", CA_ICON_NF_COD_SPARKLE "  Agent", CA_ICON_NF_COD_COMBINE "  Concat",
};
static const char *const toolbar_tips[] = {
    "Add the Chat node, where your messages enter the workflow",
    "Add an agent that answers its Prompt using Claude or Codex",
    "Join two texts, such as the user's message and a plan",
};
static const Zist_AgentAccess access_choices[] = {ZIST_ACCESS_READ, ZIST_ACCESS_ASK, ZIST_ACCESS_EDIT};
static const char *const access_labels[] = {"Read", "Ask", "Edit"};
static const char *const access_tips[] = {
    "Reads files; edits and commands are denied",
    "Asks in the chat before editing files or running commands",
    "Edits files freely; asks before running commands",
};

#define TOOLBAR_COUNT (sizeof(toolbar_kinds) / sizeof(toolbar_kinds[0]))
#define ACCESS_COUNT (sizeof(access_choices) / sizeof(access_choices[0]))

struct Zist_Editor {
    Ca_Instance *instance;
    Ca_Window *window;
    Ca_Stylesheet *style;
    Zist_Workflow workflow;
    Ca_NodeGraph graph;
    Zist_Navigation *navigation;
    Zist_FileWorkspace *files;
    Zist_Runner *runner;
    Zist_Chat *chat;
    char *root, *flow, *flow_directory;
    Zist_FlowStore *flows;
    Ca_Div *workspace, *graph_page, *header, *props, *canvas, *footer;
    Ca_Label *count, *hint;
    Ca_Button *add_buttons[TOOLBAR_COUNT], *remove_button, *fit_button;
    const char *save_error;
    char selected[ZIST_NODE_KEY_SIZE];
    uint64_t save_due;
    float canvas_rect[4];
    bool closing, dirty, load_failed;
    struct ToolbarAction { Zist_Editor *editor; Zist_NodeKind kind; } add_actions[TOOLBAR_COUNT];
    struct MenuAction {
        Zist_Editor *editor;
        EditorCommand command;
        Zist_NavigationCommand navigation;
    } menu_actions[MENU_ITEM_COUNT];
    struct ChoiceAction { Zist_Editor *editor; int value; } provider_actions[ZIST_PROVIDER_COUNT],
        access_actions[ACCESS_COUNT];
};

/** Return the single selected node, or NULL. */
static Zist_WorkflowNode *selected_node(Zist_Editor *editor)
{
    return editor->selected[0] ? zist_workflow_find(&editor->workflow, editor->selected) : NULL;
}

/** Update the graph toolbar and footer from the current model, selection, and run. */
static void update_controls(Zist_Editor *editor)
{
    size_t nodes = editor->workflow.nodes.count;
    size_t links = editor->workflow.links.count;
    char count[96];
    snprintf(count, sizeof(count), "%zu %s  ·  %zu %s", nodes, nodes == 1 ? "node" : "nodes",
             links, links == 1 ? "link" : "links");
    ca_set_text(editor->count, count);
    int selected = ca_node_graph_selection_count(&editor->graph);
    const char *hint = "";
    if (editor->save_error) hint = editor->save_error;
    else if (zist_runner_busy(editor->runner)) hint = "Running. Follow the replies in the Chat tab.";
    else if (selected) hint = selected == 1 ? "Delete removes the selected node" : "Delete removes the selected nodes";
    else if (!zist_workflow_chat(&editor->workflow)) hint = "Add a Chat node; your messages enter the workflow there";
    else if (nodes > 1 && links == 0) hint = "Drag from an output pin to an input pin to connect nodes";
    else if (nodes) hint = "Select an agent to choose its provider, model, and access";
    ca_set_text(editor->hint, hint);
    zist_button_set_enabled(editor->remove_button, "zist-button icon", selected != 0);
    zist_button_set_enabled(editor->fit_button, "zist-button icon", nodes != 0);
    zist_button_set_enabled(editor->add_buttons[0], "zist-button", !zist_workflow_chat(&editor->workflow));
}

/** Title the window with the open project and the active flow. */
static void update_title(Zist_Editor *editor)
{
    char title[512];
    const char *project = editor->root ? zist_project_basename(editor->root) : "";
    snprintf(title, sizeof(title), "%s  ·  %s", *project ? project : "Zist", editor->flow ? editor->flow : "");
    ca_window_set_title(editor->window, title);
}

/** Redraw every view of the workflow model. */
static void refresh_views(Zist_Editor *editor)
{
    update_controls(editor);
    zist_chat_workflow_changed(editor->chat);
    ca_div_invalidate(editor->canvas);
}

/** Record a model change: schedule a save and refresh every view of the workflow. */
static void workflow_changed(Zist_Editor *editor)
{
    editor->dirty = true;
    editor->save_due = uv_hrtime() + save_delay_ns;
    ca_instance_request_frame_after(editor->instance, 0.5);
    refresh_views(editor);
}

/** Write the loaded flow's .zf document, unless it failed to load and must not be overwritten. */
static void save_workflow(Zist_Editor *editor)
{
    if (!editor->dirty || !editor->flow || editor->load_failed) return;
    char *json = zist_workflow_serialize(&editor->workflow);
    bool saved = json && zist_flows_write(editor->flows, editor->flow, json);
    free(json);
    editor->dirty = !saved;
    editor->save_due = saved ? 0 : uv_hrtime() + 10 * save_delay_ns;
    const char *error = saved ? NULL : "Could not save this flow";
    if (error != editor->save_error) {
        editor->save_error = error;
        update_controls(editor);
    }
}

/** Replace the graph with the active flow's document and point the runner at its folder. */
static void load_flow(Zist_Editor *editor)
{
    const char *name = zist_flows_active(editor->flows);
    char *copy = malloc(strlen(name) + 1);
    char *directory = zist_flows_directory(editor->flows, name);
    if (!copy || !directory) {
        free(copy);
        free(directory);
        return;
    }
    strcpy(copy, name);
    free(editor->flow);
    free(editor->flow_directory);
    editor->flow = copy;
    editor->flow_directory = directory;
    char *json = zist_flows_read(editor->flows, name);
    editor->load_failed = !zist_workflow_parse(&editor->workflow, json);
    free(json);
    if (editor->load_failed) zist_workflow_clear(&editor->workflow);
    editor->save_error = editor->load_failed ? "This flow's .zf file could not be read; changes are not saved" : NULL;
    ca_node_graph_destroy(&editor->graph);
    ca_node_graph_init(&editor->graph);
    const Zist_WorkflowNode *nodes = editor->workflow.nodes.data;
    for (size_t i = 0; i < editor->workflow.nodes.count; ++i) {
        ca_node_graph_add_state(&editor->graph, nodes[i].key, nodes[i].x, nodes[i].y);
    }
    editor->selected[0] = '\0';
    editor->dirty = false;
    editor->save_due = 0;
    zist_runner_set_flow(editor->runner, directory);
    if (editor->chat) {
        zist_chat_set_flow(editor->chat, editor->flow);
        zist_chat_clear(editor->chat);
    }
    if (editor->props) ca_div_invalidate(editor->props);
    update_title(editor);
    if (editor->canvas) {
        refresh_views(editor);
        ca_node_graph_request_fit(&editor->graph);
        ca_instance_request_frame_after(editor->instance, 0);
    }
}

/** Switch the runner and chat to another project root; the active flow stays loaded. */
static bool open_project(Zist_Editor *editor, const char *root)
{
    char *copy = malloc(strlen(root) + 1);
    if (!copy) return false;
    strcpy(copy, root);
    free(editor->root);
    editor->root = copy;
    zist_runner_set_project(editor->runner, root);
    if (editor->chat) zist_chat_clear(editor->chat);
    if (editor->flow) update_title(editor);
    return true;
}

/** Keep the loaded flow in step with the catalog: save before changes, follow renames and switches. */
static void flows_event(const Zist_FlowEvent *event, void *context)
{
    Zist_Editor *editor = context;
    switch (event->type) {
    case ZIST_FLOWS_WILL_CHANGE:
        if (editor->flow && !strcmp(event->name, editor->flow)) save_workflow(editor);
        break;
    case ZIST_FLOWS_RENAMED:
        if (editor->flow && !strcmp(event->previous, editor->flow)) {
            char *name = malloc(strlen(event->name) + 1);
            char *directory = zist_flows_directory(editor->flows, event->name);
            if (name && directory) {
                strcpy(name, event->name);
                free(editor->flow);
                free(editor->flow_directory);
                editor->flow = name;
                editor->flow_directory = directory;
                zist_runner_move_flow(editor->runner, directory);
                zist_chat_set_flow(editor->chat, name);
                update_title(editor);
            } else {
                free(name);
                free(directory);
            }
        }
        break;
    case ZIST_FLOWS_ACTIVATED:
        load_flow(editor);
        break;
    default:
        break;
    }
}

/** Mirror drag positions into the workflow model when a gesture ends. */
static void nodes_moved(Ca_NodeGraph *graph, void *context)
{
    Zist_Editor *editor = context;
    for (int i = 0; i < graph->node_count; ++i) {
        Ca_NgNodeState *state = ca_node_graph_state(graph, i);
        if (!state || !state->valid) continue;
        Zist_WorkflowNode *node = zist_workflow_find(&editor->workflow, state->key);
        if (node) {
            node->x = state->canvas_x;
            node->y = state->canvas_y;
        }
    }
    editor->dirty = true;
    editor->save_due = uv_hrtime() + save_delay_ns;
    ca_instance_request_frame_after(editor->instance, 0.5);
}

/** Track a single selected node for the properties row. */
static void selection_changed(Ca_NodeGraph *graph, int selected, void *context)
{
    (void)selected;
    Zist_Editor *editor = context;
    const char *key = "";
    if (ca_node_graph_selection_count(graph) == 1) {
        for (int i = 0; i < graph->node_count; ++i) {
            Ca_NgNodeState *state = ca_node_graph_state(graph, i);
            if (state && state->valid && ca_node_graph_is_selected(graph, i)) key = state->key;
        }
    }
    if (strcmp(key, editor->selected)) {
        snprintf(editor->selected, sizeof(editor->selected), "%s", key);
        ca_div_invalidate(editor->props);
    }
    update_controls(editor);
}

/** Ask the workflow model whether a proposed pin pair is legal. */
static bool can_link(Ca_NodeGraph *graph, const Ca_NgPinRef *from, const Ca_NgPinRef *to, void *context)
{
    (void)graph;
    Zist_Editor *editor = context;
    return from->pin == 0 && zist_workflow_can_link(&editor->workflow, from->node, to->node, to->pin);
}

/** Apply a completed connect, reconnect, or disconnect gesture. */
static void link_changed(Ca_NodeGraph *graph, const Ca_NgLinkEvent *event, void *context)
{
    (void)graph;
    Zist_Editor *editor = context;
    if (zist_workflow_rewire(&editor->workflow, event->from.node, event->to.node, event->to.pin,
                            event->detached.node, event->detached.pin)) {
        workflow_changed(editor);
    }
}

/** Return the border color expressing a node's state in the current or last run. */
static uint32_t state_color(Zist_StepState state, float pulse)
{
    switch (state) {
    case ZIST_STEP_RUNNING: return ca_color(0.35f + 0.21f * pulse, 0.62f + 0.23f * pulse, 0.50f + 0.21f * pulse, 1.0f);
    case ZIST_STEP_DONE: return 0x4E8A6FFF;
    case ZIST_STEP_FAILED: return 0xC0606BFF;
    default: return 0;
    }
}

/** Return the short header badge for a node. */
static const char *node_badge(const Zist_WorkflowNode *node)
{
    switch (node->type->kind) {
    case ZIST_NODE_AGENT: return node->agent.provider == ZIST_PROVIDER_CODEX ? "CODEX" : "CLAUDE";
    case ZIST_NODE_DOCUMENT: return "DOC";
    case ZIST_NODE_SKILL: return "SKILL";
    default: return NULL;
    }
}

/** Render model nodes and links, colored by run state, into the clipped Causality canvas. */
static void build_canvas(Ca_Div *host, void *context)
{
    Zist_Editor *editor = context;
    Ca_NodeGraph *graph = &editor->graph;
    const Zist_Workflow *workflow = &editor->workflow;
    ca_node_graph_begin(graph, host, &(Ca_NodeGraphDesc){
        .style = "zist-canvas",
        .on_link = link_changed, .can_link = can_link, .link_data = editor,
        .on_nodes_moved = nodes_moved, .moved_data = editor,
        .on_node_select = selection_changed, .select_data = editor,
    });
    float pulse = 0.5f + 0.5f * (float)sin((double)uv_hrtime() / 1e9 * 5.0);

    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        const Zist_WorkflowNode *node = &nodes[i];
        ca_ng_node_begin(graph, &(Ca_NgNodeDesc){
            .key = node->key, .title = zist_workflow_title(node), .x = node->x, .y = node->y,
            .badge = node_badge(node), .width = NODE_WIDTH, .header_color = node->type->accent,
            .border_color = state_color(zist_runner_step_state(editor->runner, node->key), pulse),
        });
        for (size_t j = 0; j < node->type->input_count; ++j) {
            ca_ng_input_pin(graph, &(Ca_NgPinDesc){
                .label = node->type->inputs[j],
                .open = !zist_workflow_input(workflow, node->key, (int)j),
            });
        }
        if (node->type->output) ca_ng_output_pin(graph, &(Ca_NgPinDesc){.label = node->type->output});
        ca_ng_node_end(graph);
    }

    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        const Zist_WorkflowLink *link = &links[i];
        Zist_StepState source = zist_runner_step_state(editor->runner, link->from);
        float glow = source == ZIST_STEP_RUNNING ? pulse : source == ZIST_STEP_DONE ? 0.6f : 0.0f;
        ca_ng_wire(graph, &(Ca_NgWireDesc){
            .src_node = link->from, .dst_node = link->to, .dst_pin = link->input,
            .color = ca_color(0.30f + 0.26f * glow, 0.56f + 0.29f * glow, 0.49f + 0.22f * glow, 1.0f),
        });
    }

    if (!workflow->nodes.count) {
        ca_div_begin(&(Ca_DivDesc){.position = CA_POSITION_ABSOLUTE, .pos_x = 24, .pos_y = 24, .no_hover = true});
        ca_text(&(Ca_TextDesc){.text = "Add a Chat node and an Agent from the toolbar, then connect the Chat "
                               "message to the agent's Prompt.", .wrap = true, .style = "zist-empty"});
        ca_div_end();
    }
    ca_node_graph_end(graph);
}

/** Pick a visible grid slot that does not overlap an existing node. */
static void choose_position(Zist_Editor *editor, float *x, float *y)
{
    float center_x = 160, center_y = 120;
    ca_node_graph_view_center(&editor->graph, &center_x, &center_y);
    Ca_Signal *size_signal = ca_div_size_signal(editor->canvas);
    const Ca_DivSize *size = size_signal ? ca_signal_get(size_signal) : NULL;
    float width = size ? size->width / editor->graph.zoom : 0;
    float height = size ? size->height / editor->graph.zoom : 0;
    float left = center_x - width * 0.5f + 28.0f;
    float top = center_y - height * 0.5f + 32.0f;
    int columns = (int)((width - 28.0f) / NODE_SPACING_X);
    int rows = (int)((height - 32.0f) / NODE_SPACING_Y);
    if (columns < 1) columns = 1;
    if (rows < 1) rows = 1;
    const Zist_WorkflowNode *nodes = editor->workflow.nodes.data;
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < columns; ++col) {
            float slot_x = left + (float)col * NODE_SPACING_X;
            float slot_y = top + (float)row * NODE_SPACING_Y;
            size_t i = 0;
            while (i < editor->workflow.nodes.count &&
                   (fabsf(nodes[i].x - slot_x) >= NODE_SPACING_X - 12 ||
                    fabsf(nodes[i].y - slot_y) >= NODE_SPACING_Y - 12)) ++i;
            if (i == editor->workflow.nodes.count) {
                *x = slot_x;
                *y = slot_y;
                return;
            }
        }
    }
    float right = -INFINITY, top_y = INFINITY;
    for (size_t i = 0; i < editor->workflow.nodes.count; ++i) {
        right = fmaxf(right, nodes[i].x);
        top_y = fminf(top_y, nodes[i].y);
    }
    *x = editor->workflow.nodes.count ? right + NODE_SPACING_X : center_x - NODE_WIDTH * 0.5f;
    *y = editor->workflow.nodes.count ? top_y : center_y - 56.0f;
}

/** Place and select a node in the visible workspace, optionally linked to a flow or project document. */
static bool add_node(Zist_Editor *editor, Zist_NodeKind kind, const char *title, const char *path,
                     Zist_SourceScope scope)
{
    float x, y;
    choose_position(editor, &x, &y);
    Zist_WorkflowNode *node = zist_workflow_add(&editor->workflow, kind, x, y, title, path);
    if (!node) return false;
    node->scope = scope;
    if (!ca_node_graph_add_state(&editor->graph, node->key, x, y)) {
        zist_workflow_remove(&editor->workflow, node->key);
        return false;
    }
    ca_node_graph_select(&editor->graph, editor->graph.node_count - 1, false);
    snprintf(editor->selected, sizeof(editor->selected), "%s", node->key);
    ca_div_invalidate(editor->props);
    workflow_changed(editor);
    return true;
}

/** Create a node from a graph toolbar action. */
static void add_node_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const struct ToolbarAction *action = context;
    add_node(action->editor, action->kind, NULL, NULL, ZIST_SOURCE_FLOW);
}

/** Add a flow library document from the Inspector as a Document or Skill node and show the graph. */
static bool add_document_node(const char *title, const char *path, bool skill, void *context)
{
    Zist_Editor *editor = context;
    if (!add_node(editor, skill ? ZIST_NODE_SKILL : ZIST_NODE_DOCUMENT, title, path, ZIST_SOURCE_FLOW)) return false;
    zist_file_workspace_show_page(editor->files, PAGE_GRAPH);
    return true;
}

/** Add an open file as a node: project files resolve per project, the active flow's files travel with it. */
static bool add_open_file(const char *root, const char *path, void *context)
{
    Zist_Editor *editor = context;
    const char *name = zist_project_basename(path);
    size_t length = strlen(name);
    char title[ZIST_DOCUMENT_NAME_LIMIT + 1];
    bool markdown = zist_project_is_markdown(name);
    size_t stem = markdown && strrchr(name, '.') ? (size_t)(strrchr(name, '.') - name) : length;
    snprintf(title, sizeof(title), "%.*s", (int)(stem ? stem : length), name);
    if (editor->root && !strcmp(root, editor->root)) {
        return add_node(editor, ZIST_NODE_DOCUMENT, title, path, ZIST_SOURCE_PROJECT);
    }
    if (editor->flow_directory && !strcmp(root, editor->flow_directory)) {
        bool skill = !strncmp(path, "skills/", 7);
        return add_node(editor, skill ? ZIST_NODE_SKILL : ZIST_NODE_DOCUMENT, title, path, ZIST_SOURCE_FLOW);
    }
    return false;
}

/** Delete selected nodes and incident links as one editor operation. */
static void remove_selected(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Editor *editor = context;
    if (!ca_node_graph_selection_count(&editor->graph)) return;
    for (int i = 0; i < editor->graph.node_count; ++i) {
        if (ca_node_graph_is_selected(&editor->graph, i)) {
            Ca_NgNodeState *state = ca_node_graph_state(&editor->graph, i);
            zist_workflow_remove(&editor->workflow, state->key);
        }
    }
    ca_node_graph_clear_selection(&editor->graph);
    editor->selected[0] = '\0';
    ca_div_invalidate(editor->props);
    workflow_changed(editor);
}

/** Frame the full workflow in the visible canvas. */
static void fit_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Editor *editor = context;
    ca_node_graph_request_fit(&editor->graph);
}

/** Rename the selected node as its title is typed. */
static void title_changed(Ca_TextInput *input, void *context)
{
    Zist_Editor *editor = context;
    Zist_WorkflowNode *node = selected_node(editor);
    if (node && zist_workflow_set_title(node, ca_input_text(input))) workflow_changed(editor);
}

/** Store the selected agent's model as it is typed; empty uses the CLI's default. */
static void model_changed(Ca_TextInput *input, void *context)
{
    Zist_Editor *editor = context;
    Zist_WorkflowNode *node = selected_node(editor);
    if (!node || node->type->kind != ZIST_NODE_AGENT) return;
    const char *text = ca_input_text(input);
    size_t start = strspn(text, " \t");
    snprintf(node->agent.model, sizeof(node->agent.model), "%s", text + start);
    size_t length = strlen(node->agent.model);
    while (length && strchr(" \t", node->agent.model[length - 1])) node->agent.model[--length] = '\0';
    workflow_changed(editor);
}

/** Switch the selected agent's provider. */
static void provider_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const struct ChoiceAction *action = context;
    Zist_WorkflowNode *node = selected_node(action->editor);
    if (!node || node->type->kind != ZIST_NODE_AGENT || node->agent.provider == (Zist_AgentProvider)action->value) return;
    node->agent.provider = (Zist_AgentProvider)action->value;
    node->agent.model[0] = '\0';
    ca_div_invalidate(action->editor->props);
    workflow_changed(action->editor);
}

/** Switch the selected agent's tool access. */
static void access_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const struct ChoiceAction *action = context;
    Zist_WorkflowNode *node = selected_node(action->editor);
    if (!node || node->type->kind != ZIST_NODE_AGENT) return;
    node->agent.access = access_choices[action->value];
    ca_div_invalidate(action->editor->props);
    workflow_changed(action->editor);
}

/** Open the selected document node's file. */
static void open_source_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Editor *editor = context;
    Zist_WorkflowNode *node = selected_node(editor);
    const char *root = node && node->scope == ZIST_SOURCE_PROJECT ? editor->root : editor->flow_directory;
    if (node && node->source_path && root) zist_file_workspace_open(editor->files, root, node->source_path);
}

/** Draw the selected node's editable properties below the toolbar. */
static void build_props(Ca_Div *div, void *context)
{
    Zist_Editor *editor = context;
    Zist_WorkflowNode *node = selected_node(editor);
    ca_set_hidden(div, node == NULL);
    if (!node) return;
    ca_reconcile_key(node->key);
    ca_text(&(Ca_TextDesc){.text = "Name", .style = "zist-props-label"});
    ca_input(&(Ca_InputDesc){.text = node->title ? node->title : "", .placeholder = node->type->name,
        .max_length = 63, .style = "zist-input zist-props-input", .on_change = title_changed, .change_data = editor});
    if (node->type->kind == ZIST_NODE_AGENT) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-seg"});
        for (int i = 0; i < ZIST_PROVIDER_COUNT; ++i) {
            editor->provider_actions[i] = (struct ChoiceAction){.editor = editor, .value = i};
            ca_btn_begin(&(Ca_BtnDesc){.text = zist_agent_provider_name((Zist_AgentProvider)i),
                .style = node->agent.provider == (Zist_AgentProvider)i ? "zist-seg-btn active" : "zist-seg-btn",
                .on_click = provider_clicked, .click_data = &editor->provider_actions[i]});
            ca_btn_end();
        }
        ca_div_end();
        ca_reconcile_key(node->agent.provider == ZIST_PROVIDER_CODEX ? "model-codex" : "model-claude");
        ca_input(&(Ca_InputDesc){.text = node->agent.model, .placeholder = "Default model",
            .max_length = ZIST_MODEL_SIZE - 1, .style = "zist-input zist-props-input",
            .on_change = model_changed, .change_data = editor});
        ca_div_begin(&(Ca_DivDesc){.style = "zist-seg"});
        for (size_t i = 0; i < ACCESS_COUNT; ++i) {
            editor->access_actions[i] = (struct ChoiceAction){.editor = editor, .value = (int)i};
            bool active = node->agent.access == access_choices[i] ||
                          (i == 0 && node->agent.access == ZIST_ACCESS_NONE);
            Ca_Button *choice = ca_btn_begin(&(Ca_BtnDesc){.text = access_labels[i],
                .style = active ? "zist-seg-btn active" : "zist-seg-btn",
                .on_click = access_clicked, .click_data = &editor->access_actions[i]});
            ca_btn_end();
            ca_tooltip_for_widget(choice, &(Ca_TooltipDesc){.text = access_tips[i]});
        }
        ca_div_end();
    } else if (node->source_path) {
        ca_text(&(Ca_TextDesc){.text = node->source_path, .style = "zist-props-label"});
        ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_GO_TO_FILE "  Open", .style = "zist-button",
                                   .on_click = open_source_clicked, .click_data = editor});
        ca_btn_end();
    } else if (node->type->kind == ZIST_NODE_CHAT) {
        ca_text(&(Ca_TextDesc){.text = "Each chat message enters the workflow here.", .style = "zist-props-label"});
    }
}

/** Dispatch window, chat, graph, or file shortcuts to their owners. */
static void editor_key(const Ca_Event *event, void *context)
{
    Zist_Editor *editor = context;
    if (event->window != editor->window || event->key.action != CA_PRESS) return;
#ifdef __APPLE__
    const int primary = CA_MOD_SUPER;
#else
    const int primary = CA_MOD_CONTROL;
#endif
    int key = event->key.key;
    int page = zist_file_workspace_page(editor->files);
    if (zist_navigation_key(editor->navigation, event)) return;
    if (event->key.mods == primary) {
        if (key == CA_KEY_B) {
            zist_navigation_toggle(editor->navigation);
            return;
        }
        if (key == CA_KEY_K) {
            zist_navigation_command(editor->navigation, ZIST_NAV_SHOW_FLOWS);
            return;
        }
        if (key == CA_KEY_1 || key == CA_KEY_2) {
            zist_file_workspace_show_page(editor->files, key == CA_KEY_1 ? PAGE_CHAT : PAGE_GRAPH);
            return;
        }
        if (key == CA_KEY_ENTER && page == PAGE_CHAT) {
            zist_chat_request_send(editor->chat);
            ca_instance_request_frame_after(editor->instance, 0);
            return;
        }
    }
    if (zist_navigation_is_editing(editor->navigation)) return;
    if (page < 0) {
        zist_file_workspace_key(editor->files, event);
    } else if (page == PAGE_CHAT) {
        if (key == CA_KEY_ESCAPE && !event->key.mods) zist_chat_stop(editor->chat);
    } else if (!event->key.mods && ca_node_graph_hovered(&editor->graph)) {
        if (key == CA_KEY_DELETE || key == CA_KEY_BACKSPACE) remove_selected(NULL, editor);
        else if (key == CA_KEY_F && editor->workflow.nodes.count) fit_clicked(NULL, editor);
    }
}

/** Open the selected Inspector file in the central workspace. */
static void open_workspace_file(const char *root, const char *path, void *context)
{
    Zist_Editor *editor = context;
    zist_file_workspace_open(editor->files, root, path);
}

/** Open a project-relative link from a chat reply; wiki links without an extension name Markdown files. */
static void open_chat_link(const char *target, bool wiki, void *context)
{
    Zist_Editor *editor = context;
    if (!editor->root || !*target || strstr(target, "://") || target[0] == '#') return;
    while (*target == '/') ++target;
    size_t length = strcspn(target, wiki ? "#|" : "#?");
    if (!length) return;
    const char *name = target;
    for (size_t i = 0; i < length; ++i) if (target[i] == '/') name = target + i + 1;
    bool extension = memchr(name, '.', length - (size_t)(name - target)) != NULL;
    char *path = malloc(length + 4);
    if (!path) return;
    memcpy(path, target, length);
    strcpy(path + length, wiki && !extension ? ".md" : "");
    zist_file_workspace_open(editor->files, editor->root, path);
    free(path);
}

/** Follow the project root chosen in the Inspector. */
static void project_changed(const char *root, void *context)
{
    open_project(context, root);
}

/** Bring the active flow's graph into view. */
static void show_graph(void *context)
{
    Zist_Editor *editor = context;
    zist_file_workspace_show_page(editor->files, PAGE_GRAPH);
}

/** Open the flow switcher from the chat composer. */
static void chat_flow_clicked(void *context)
{
    Zist_Editor *editor = context;
    zist_navigation_command(editor->navigation, ZIST_NAV_SHOW_FLOWS);
}

/** Run a title bar menu action: an editor view change or an Inspector command. */
static void menu_selected(void *context)
{
    const struct MenuAction *action = context;
    Zist_Editor *editor = action->editor;
    switch (action->command) {
    case COMMAND_CHAT:
        zist_file_workspace_show_page(editor->files, PAGE_CHAT);
        break;
    case COMMAND_GRAPH:
        zist_file_workspace_show_page(editor->files, PAGE_GRAPH);
        break;
    case COMMAND_FIT:
        zist_file_workspace_show_page(editor->files, PAGE_GRAPH);
        ca_node_graph_request_fit(&editor->graph);
        break;
    case COMMAND_SIDEBAR:
        zist_navigation_toggle(editor->navigation);
        break;
    case COMMAND_NAVIGATION:
        zist_navigation_command(editor->navigation, action->navigation);
        break;
    }
    ca_instance_request_frame_after(editor->instance, 0);
}

/** Install the Project, Flow, and View menus in the title bar. */
static void install_menus(Zist_Editor *editor)
{
    static const struct {
        int menu;
        const char *label;
        EditorCommand command;
        Zist_NavigationCommand navigation;
    } entries[] = {
        {0, "Open folder…", COMMAND_NAVIGATION, ZIST_NAV_OPEN_FOLDER},
        {0, "Show files", COMMAND_NAVIGATION, ZIST_NAV_SHOW_FILES},
        {0, NULL, 0, 0},
        {0, "Refresh", COMMAND_NAVIGATION, ZIST_NAV_REFRESH},
        {1, SHORTCUT("Switch flow…", "K"), COMMAND_NAVIGATION, ZIST_NAV_SHOW_FLOWS},
        {1, "New flow…", COMMAND_NAVIGATION, ZIST_NAV_NEW_FLOW},
        {1, NULL, 0, 0},
        {1, "Rename flow…", COMMAND_NAVIGATION, ZIST_NAV_RENAME_FLOW},
        {1, "Duplicate flow", COMMAND_NAVIGATION, ZIST_NAV_DUPLICATE_FLOW},
        {1, "Move flow to trash…", COMMAND_NAVIGATION, ZIST_NAV_TRASH_FLOW},
        {1, NULL, 0, 0},
        {1, "Library", COMMAND_NAVIGATION, ZIST_NAV_SHOW_LIBRARY},
        {1, "New instruction…", COMMAND_NAVIGATION, ZIST_NAV_NEW_INSTRUCTION},
        {1, "New skill…", COMMAND_NAVIGATION, ZIST_NAV_NEW_SKILL},
        {2, SHORTCUT("Chat", "1"), COMMAND_CHAT, 0},
        {2, SHORTCUT("Graph", "2"), COMMAND_GRAPH, 0},
        {2, NULL, 0, 0},
        {2, SHORTCUT("Toggle sidebar", "B"), COMMAND_SIDEBAR, 0},
        {2, "Fit graph", COMMAND_FIT, 0},
    };
    _Static_assert(sizeof(entries) / sizeof(entries[0]) == MENU_ITEM_COUNT, "Menu storage must match its entries");
    static const char *const titles[MENU_COUNT] = {"Project", "Flow", "View"};
    Ca_MenuItemDesc items[MENU_ITEM_COUNT];
    Ca_MenuDesc menus[MENU_COUNT];
    for (size_t i = 0; i < MENU_ITEM_COUNT; ++i) {
        editor->menu_actions[i] = (struct MenuAction){.editor = editor, .command = entries[i].command,
                                                      .navigation = entries[i].navigation};
        items[i] = entries[i].label ?
            (Ca_MenuItemDesc){.label = entries[i].label, .action = menu_selected, .action_data = &editor->menu_actions[i]} :
            (Ca_MenuItemDesc){.separator = true};
    }
    size_t first = 0;
    for (int menu = 0; menu < MENU_COUNT; ++menu) {
        size_t last = first;
        while (last < MENU_ITEM_COUNT && entries[last].menu == menu) ++last;
        menus[menu] = (Ca_MenuDesc){.label = titles[menu], .items = items + first, .item_count = (int)(last - first)};
        first = last;
    }
    ca_window_set_title_bar_menus(editor->window, menus, MENU_COUNT);
}

/** Redraw the graph whenever run states change. */
static void run_event(const Zist_RunEvent *event, void *context)
{
    Zist_Editor *editor = context;
    if (event->type == ZIST_RUN_STATES_CHANGED || event->type == ZIST_RUN_STARTED || event->type == ZIST_RUN_FINISHED) {
        ca_div_invalidate(editor->canvas);
        update_controls(editor);
    }
}

/** Build the graph page: toolbar, properties row, canvas host, and footer. */
static void build_graph_page(Zist_Editor *editor)
{
    editor->graph_page = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-graph-page"});
    editor->header = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-graph-header"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-toolbar"});
    for (size_t i = 0; i < TOOLBAR_COUNT; ++i) {
        editor->add_actions[i] = (struct ToolbarAction){.editor = editor, .kind = toolbar_kinds[i]};
        editor->add_buttons[i] = ca_btn_begin(&(Ca_BtnDesc){
            .text = toolbar_labels[i], .style = "zist-button", .on_click = add_node_clicked,
            .click_data = &editor->add_actions[i],
        });
        ca_btn_end();
        ca_tooltip_for_widget(editor->add_buttons[i], &(Ca_TooltipDesc){.text = toolbar_tips[i]});
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-toolbar-spacer"});
    ca_div_end();
    editor->fit_button = ca_btn_begin(&(Ca_BtnDesc){
        .text = CA_ICON_NF_COD_SCREEN_FULL, .style = "zist-button icon disabled", .disabled = true,
        .on_click = fit_clicked, .click_data = editor,
    });
    ca_btn_end();
    ca_tooltip_for_widget(editor->fit_button, &(Ca_TooltipDesc){.text = "Fit to view (F)"});
    editor->remove_button = ca_btn_begin(&(Ca_BtnDesc){
        .text = CA_ICON_NF_COD_TRASH, .style = "zist-button icon disabled", .disabled = true,
        .on_click = remove_selected, .click_data = editor,
    });
    ca_btn_end();
    ca_tooltip_for_widget(editor->remove_button, &(Ca_TooltipDesc){.text = "Delete selection"});
    ca_div_end();
    editor->props = ca_div_begin(&(Ca_DivDesc){.style = "zist-props", .hidden = true});
    ca_div_end();
    ca_div_end();

    editor->canvas = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-canvas-host"});
    ca_div_end();
    editor->footer = ca_div_begin(&(Ca_DivDesc){.style = "zist-status"});
    editor->count = ca_text(&(Ca_TextDesc){.text = "", .style = "zist-count"});
    editor->hint = ca_text(&(Ca_TextDesc){.text = "", .style = "zist-hint"});
    ca_div_end();
    ca_div_end();
}

/** Build the Inspector, the Chat and Graph pages, and the file workspace. */
static bool build_shell(Zist_Editor *editor)
{
    ca_ui_begin(editor->window, &(Ca_DivDesc){.style = "zist-root"});
    zist_navigation_mount_rail(editor->navigation);
    if (!ca_split_begin(&(Ca_SplitDesc){
        .direction = CA_HORIZONTAL, .bar_size = 4,
        .fixed_pane = CA_SPLIT_FIXED_FIRST, .fixed_size = 260,
        .min_fixed_size = 190, .max_fixed_size = 430, .style = "zist-editor-split",
    })) {
        ca_ui_end();
        return false;
    }
    bool navigation_mounted = zist_navigation_mount_pane(editor->navigation);

    editor->workspace = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-workspace"});
    Ca_Div *tabs = ca_div_begin(&(Ca_DivDesc){.style = "zist-ws-tabs"});
    ca_div_end();
    editor->chat = zist_chat_mount(editor->window, editor->runner, &editor->workflow, &(Zist_ChatCallbacks){
        .open_link = open_chat_link, .open_flows = chat_flow_clicked, .context = editor,
    });
    build_graph_page(editor);
    if (editor->chat) {
        const Zist_WorkspacePage pages[] = {
            [PAGE_CHAT] = {.label = CA_ICON_NF_COD_COMMENT_DISCUSSION "  Chat", .div = zist_chat_page(editor->chat)},
            [PAGE_GRAPH] = {.label = CA_ICON_NF_COD_TYPE_HIERARCHY "  Graph", .div = editor->graph_page},
        };
        editor->files = zist_file_workspace_mount(editor->instance, editor->window, pages, 2, tabs,
                                                  add_open_file, editor);
    }
    ca_div_end();
    ca_split_end();
    ca_ui_end();
    return navigation_mounted && editor->chat && editor->files && editor->props &&
           ca_div_set_builder(editor->props, build_props, editor);
}

/** Fit the canvas between the measured graph header and footer while the Graph page is shown. */
static void resize_canvas(void *context)
{
    Zist_Editor *editor = context;
    if (editor->closing || !editor->files || zist_file_workspace_page(editor->files) != PAGE_GRAPH) return;
    ca_signal_get(ca_div_size_signal(editor->graph_page));
    ca_signal_get(ca_div_size_signal(editor->header));
    ca_signal_get(ca_div_size_signal(editor->footer));
    float width = ca_div_get_layout_width(editor->graph_page);
    float height = ca_div_get_layout_height(editor->graph_page);
    float top = ca_div_get_layout_height(editor->header);
    float footer = ca_div_get_layout_height(editor->footer);
    if (width <= 0 || height <= top + footer || top <= 0 || footer <= 0) return;
    const float rect[4] = {0, top, width, height - top - footer};
    if (!memcmp(rect, editor->canvas_rect, sizeof(rect))) return;
    memcpy(editor->canvas_rect, rect, sizeof(rect));
    ca_div_set_absolute_rect(editor->canvas, rect[0], rect[1], rect[2], rect[3]);
    ca_instance_request_frame_after(editor->instance, 0);
}

/** Close the project picker when its owning editor window closes. */
static void editor_window_closed(const Ca_Event *event, void *context)
{
    Zist_Editor *editor = context;
    if (event->window == editor->window) zist_editor_close(editor);
}

/** Parse the shared stylesheet from every module's rules, theme first. */
static Ca_Stylesheet *parse_styles(void)
{
    const char *const sheets[] = {
        zist_theme_css, editor_css, zist_navigation_css, zist_file_workspace_css, zist_markdown_css, zist_chat_css,
    };
    size_t size = 1;
    for (size_t i = 0; i < sizeof(sheets) / sizeof(sheets[0]); ++i) size += strlen(sheets[i]);
    char *style = malloc(size);
    if (!style) return NULL;
    char *end = style;
    for (size_t i = 0; i < sizeof(sheets) / sizeof(sheets[0]); ++i) {
        size_t length = strlen(sheets[i]);
        memcpy(end, sheets[i], length);
        end += length;
    }
    *end = '\0';
    Ca_Stylesheet *parsed = ca_css_parse(style);
    free(style);
    return parsed;
}

Zist_Editor *zist_editor_open(Ca_Instance *instance, Ca_Window *window, const char *directory)
{
    Zist_Editor *editor = calloc(1, sizeof(*editor));
    if (!editor) return NULL;
    editor->instance = instance;
    editor->window = window;
    zist_workflow_init(&editor->workflow);
    editor->runner = zist_runner_create();
    editor->style = parse_styles();
    if (!editor->runner || !editor->style || !ca_node_graph_init(&editor->graph) ||
        !zist_runner_observe(editor->runner, run_event, editor)) {
        zist_editor_destroy(editor);
        return NULL;
    }
    editor->flows = zist_flows_create(NULL);
    if (!editor->flows || !zist_flows_observe(editor->flows, flows_event, editor)) {
        zist_editor_destroy(editor);
        return NULL;
    }
    editor->navigation = zist_navigation_create(instance, directory, editor->flows, &(Zist_NavigationCallbacks){
        .add_document = add_document_node, .open_file = open_workspace_file,
        .project_changed = project_changed, .show_graph = show_graph, .context = editor,
    });
    if (!editor->navigation || !open_project(editor, zist_navigation_root(editor->navigation))) {
        zist_editor_destroy(editor);
        return NULL;
    }
    ca_instance_set_stylesheet(instance, editor->style);
    if (!build_shell(editor) || !ca_div_set_builder(editor->canvas, build_canvas, editor)) {
        ca_instance_set_stylesheet(instance, NULL);
        zist_editor_destroy(editor);
        return NULL;
    }
    install_menus(editor);
    load_flow(editor);
    if (!editor->flow) {
        ca_instance_set_stylesheet(instance, NULL);
        zist_editor_destroy(editor);
        return NULL;
    }
    ca_event_set_handler(instance, CA_EVENT_KEY, editor_key, editor);
    ca_event_set_handler(instance, CA_EVENT_WINDOW_CLOSE, editor_window_closed, editor);
    ca_effect(instance, resize_canvas, editor);
    return editor;
}

void zist_editor_tick(Zist_Editor *editor)
{
    zist_file_workspace_tick(editor->files);
    resize_canvas(editor);
    bool pending = zist_runner_tick(editor->runner);
    zist_chat_tick(editor->chat);
    if (editor->dirty && editor->save_due && uv_hrtime() >= editor->save_due) save_workflow(editor);
    if (zist_runner_busy(editor->runner)) {
        ca_div_invalidate(editor->canvas);
        ca_instance_request_frame_after(editor->instance, 1.0 / 30.0);
    } else if (pending) {
        ca_instance_request_frame_after(editor->instance, 0.5);
    }
}

void zist_editor_close(Zist_Editor *editor)
{
    if (editor) {
        editor->closing = true;
        save_workflow(editor);
        zist_navigation_close_picker(editor->navigation);
    }
}

bool zist_editor_can_close(Zist_Editor *editor)
{
    return !editor || zist_file_workspace_can_close(editor->files);
}

void zist_editor_destroy(Zist_Editor *editor)
{
    if (!editor) return;
    save_workflow(editor);
    zist_runner_destroy(editor->runner);
    zist_chat_destroy(editor->chat);
    ca_node_graph_destroy(&editor->graph);
    zist_workflow_destroy(&editor->workflow);
    zist_navigation_destroy(editor->navigation);
    zist_flows_destroy(editor->flows);
    zist_file_workspace_destroy(editor->files);
    ca_css_destroy(editor->style);
    free(editor->root);
    free(editor->flow);
    free(editor->flow_directory);
    free(editor);
}
