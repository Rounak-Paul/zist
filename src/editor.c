#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "editor.h"
#include "chat.h"
#include "copy_button.h"
#include "file_workspace.h"
#include "flow.h"
#include "dialog.h"
#include "git_view.h"
#include "graph_inspector.h"
#include "markdown.h"
#include "model_catalog.h"
#include "navigation.h"
#include "project.h"
#include "runner.h"
#include "settings.h"
#include "memory_page.h"
#include "session_panel.h"
#include "sessions.h"
#include "settings_page.h"
#include "agent_panel.h"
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
    /* The split's own background is the 4px gutter between the outlined sidebar and workspace frames. */
    ".zist-editor-split { height: 100%; flex-grow: 1; flex-basis: 1px;"
        " min-width: 0px; min-height: 0px; overflow: hidden; background: var(--zist-desk); }"
    ".zist-workspace { height: 100%; flex-grow: 1; min-width: 0px; min-height: 0px; overflow: hidden;"
        " background: var(--zist-bg); border-width: 0px; border-left-width: 2px; border-left-color: var(--zist-ink); }"
    ".zist-graph-page { width: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px;"
        " overflow: hidden; background: var(--zist-bg); }"
    ".zist-graph-header { width: 100%; flex-shrink: 0; background: var(--zist-raised); border-width: 0px;"
        " border-bottom-width: 2px; border-bottom-color: var(--zist-ink); }"
    ".zist-toolbar { width: 100%; min-height: 36px; padding: 5px 10px 7px 10px; gap: 6px; flex-wrap: wrap; align-items: center;"
        " flex-shrink: 0; }"
    ".zist-toolbar-spacer { flex-grow: 1; min-width: 8px; }"
    ".zist-button.icon.on { background: var(--zist-selected); color: var(--zist-select-ink); }"
    ".zist-graph-body { width: 100%; flex-grow: 1; flex-basis: 0px; min-height: 0px; min-width: 0px; overflow: hidden; }"
    ".zist-canvas-host { height: 100%; flex-grow: 1; flex-basis: 1px; min-width: 0px; min-height: 0px; overflow: hidden; }"
    ".ca-ng-canvas.zist-canvas { flex-grow: 1; width: 100%; height: 100%; min-height: 0px;"
        " background: var(--zist-bg); overflow: hidden; }"
    ".ca-ng-grid { background: var(--zist-grid); }"
    ".ca-ng-grid.major { background: var(--zist-grid-major); }"
    /* Nodes are small windows: ink outline and a hard ink shadow. Run state recolors the border; selection
       swaps the shadow to blue, so the two never hide each other. */
    ".ca-ng-node { background: var(--zist-field); border-color: var(--zist-ink); border-radius: 3px;"
        " shadow-color: var(--zist-ink); shadow-offset-x: 3px; shadow-offset-y: 3px; shadow-blur: 0px; }"
    ".ca-ng-node:hover { border-color: var(--zist-select-ink); }"
    ".ca-ng-node.selected { border-color: var(--zist-select-ink); shadow-color: var(--zist-select-glow); shadow-offset-x: 5px; shadow-offset-y: 5px; }"
    ".ca-ng-title { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-text); font-size: 13px; font-weight: bold; }"
    ".ca-ng-badge { flex-shrink: 0; padding-left: 8px; color: var(--zist-dim); font-size: 10px; font-weight: bold; }"
    ".ca-ng-pin { background: var(--zist-edge); }"
    ".ca-ng-pin.open { background: var(--zist-field); border-color: var(--zist-edge); }"
    ".ca-ng-pin.target { background: var(--zist-accent); border-color: var(--zist-ink); }"
    ".ca-ng-pin-label { color: var(--zist-dim); font-size: 12px; }"
    ".ca-ng-pin-stub { background: var(--zist-faint); }"
    ".ca-ng-separator { background: var(--zist-ink); }"
    ".ca-ng-link { background: var(--zist-accent); }"
    ".ca-ng-box { background: var(--zist-select-box); border-color: var(--zist-select-ink); }"
    ".ca-ng-wire.dimmed { opacity: 0.4; }"
    ".zist-status { width: 100%; height: 24px; flex-shrink: 0; align-items: center; gap: 12px; padding: 0px 12px;"
        " background: var(--zist-surface); border-width: 0px; border-top-width: 2px; border-top-color: var(--zist-ink); overflow: hidden; }"
    ".zist-count { color: var(--zist-text); font-size: 10px; font-weight: bold; flex-shrink: 0; letter-spacing: 1px; }"
    ".zist-hint { color: var(--zist-dim); font-size: 10px; flex-grow: 1; min-width: 0px; text-align: right; }"
    /* The empty-canvas hint reads as a sticky note. */
    ".zist-empty { max-width: 320px; padding: 10px 12px; border-width: 1px; border-color: var(--zist-ink);"
        " background: var(--zist-butter); color: var(--zist-text); font-size: 13px;"
        " shadow-color: var(--zist-ink); shadow-offset-x: 3px; shadow-offset-y: 3px; shadow-blur: 0px; }";

enum { NODE_WIDTH = 182, NODE_SPACING_X = 216, NODE_SPACING_Y = 152 };
enum { PAGE_CHAT, PAGE_GRAPH, PAGE_SETTINGS, PAGE_GIT, PAGE_MEMORY, PAGE_COUNT };
_Static_assert(PAGE_COUNT <= ZIST_WORKSPACE_PAGE_LIMIT, "The workspace must hold every pinned page");
enum { MENU_COUNT = 3, MENU_ITEM_COUNT = 29 };

/** Title bar menu actions handled by the editor itself; COMMAND_NAVIGATION forwards to the Inspector. */
typedef enum {
    COMMAND_CHAT, COMMAND_GRAPH, COMMAND_FIT, COMMAND_SIDEBAR, COMMAND_INSPECTOR, COMMAND_SETTINGS, COMMAND_SESSIONS, COMMAND_MEMORY,
    COMMAND_NEW_CONVERSATION, COMMAND_NAVIGATION
} EditorCommand;

#ifdef __APPLE__
#define SHORTCUT(label, key) label "    ⌘" key
#else
#define SHORTCUT(label, key) label "    Ctrl+" key
#endif
enum { REFIT_FRAMES = 3 };
static const uint64_t save_delay_ns = 400000000ULL;
static const uint64_t settings_delay_ns = 60000000ULL;

static const Zist_NodeKind toolbar_kinds[] = {
    ZIST_NODE_CHAT, ZIST_NODE_AGENT, ZIST_NODE_CONCAT, ZIST_NODE_MERGE, ZIST_NODE_DECISION, ZIST_NODE_LOOP,
};
static const char *const toolbar_labels[] = {
    CA_ICON_NF_COD_COMMENT "  Chat", CA_ICON_NF_COD_SPARKLE "  Agent", CA_ICON_NF_COD_COMBINE "  Concat",
    CA_ICON_NF_COD_GIT_MERGE "  Merge",
    CA_ICON_NF_COD_GIT_COMPARE "  Decision", CA_ICON_NF_COD_SYNC "  Loop",
};
static const char *const toolbar_tips[] = {
    "Add the Chat node, where your messages enter the workflow",
    "Add an agent that answers its Prompt using Claude, Codex, or Cursor",
    "Join two texts, such as the user's message and a plan",
    "Bring back together the paths a Decision split, passing on whichever arrives",
    "Send a text down Pass or Fail by a rule, or by asking you",
    "Run the nodes after it again whenever Feedback arrives, a limited number of times",
};
_Static_assert(sizeof(toolbar_labels) / sizeof(toolbar_labels[0]) == sizeof(toolbar_kinds) / sizeof(toolbar_kinds[0]) &&
               sizeof(toolbar_tips) / sizeof(toolbar_tips[0]) == sizeof(toolbar_kinds) / sizeof(toolbar_kinds[0]),
               "Every toolbar button needs a label and a tip");
#define TOOLBAR_COUNT (sizeof(toolbar_kinds) / sizeof(toolbar_kinds[0]))

struct Zist_Editor {
    Ca_Instance *instance;
    Ca_Window *window;
    Ca_Stylesheet *style;
    Zist_Workflow workflow;
    Zist_Settings settings;
    Zist_SettingsPage *settings_page;
    Zist_SessionPanel *session_panel;
    Zist_MemoryPage *memory_page;
    Zist_Sessions *sessions;
    Zist_Memory *memory;
    uint64_t settings_due;
    Ca_NodeGraph graph;
    Zist_Dialogs *dialogs;
    Zist_Navigation *navigation;
    Zist_FileWorkspace *files;
    Zist_GitView *git;
    Zist_Runner *runner;
    Zist_Chat *chat;
    char *root, *flow, *flow_directory;
    Zist_FlowStore *flows;
    Ca_Div *workspace, *graph_page, *canvas;
    Zist_GraphInspector *inspector;
    Zist_ModelCatalog *models;
    Ca_Label *count, *hint;
    Ca_Button *add_buttons[TOOLBAR_COUNT], *remove_button, *fit_button, *inspector_button;
    const char *save_error;
    uint64_t save_due;
    bool closing, dirty, load_failed, inspector_hidden;
    int refit_frames;
    struct ToolbarAction { Zist_Editor *editor; Zist_NodeKind kind; } add_actions[TOOLBAR_COUNT];
    struct MenuAction {
        Zist_Editor *editor;
        EditorCommand command;
        Zist_NavigationCommand navigation;
    } menu_actions[MENU_ITEM_COUNT];
};

static Ca_Stylesheet *parse_styles(const Zist_Settings *settings);
static void show_settings(void *context);
static void show_sessions(void *context);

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
    ca_set_style(editor->inspector_button, editor->inspector_hidden ? "zist-button icon" : "zist-button icon on");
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
    if (editor->inspector) zist_graph_inspector_refresh(editor->inspector);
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
    editor->dirty = false;
    editor->save_due = 0;
    zist_runner_set_flow(editor->runner, directory);
    if (editor->chat) zist_chat_set_flow(editor->chat, editor->flow);
    if (editor->inspector) {
        zist_graph_inspector_set_flow(editor->inspector, editor->flow);
        zist_graph_inspector_select(editor->inspector, NULL, 0);
    }
    update_title(editor);
    if (editor->canvas) {
        refresh_views(editor);
        ca_node_graph_request_fit(&editor->graph);
        editor->refit_frames = REFIT_FRAMES;
        ca_instance_request_frame_after(editor->instance, 0);
    }
}

/**
 * Switch the runner, chat, sessions, and memory to another project root; the active flow stays loaded.
 * A project whose memory cannot be loaded runs without one.
 */
static bool open_project(Zist_Editor *editor, const char *root)
{
    char *copy = malloc(strlen(root) + 1);
    if (!copy) return false;
    strcpy(copy, root);
    free(editor->root);
    editor->root = copy;
    zist_runner_set_project(editor->runner, root);
    zist_runner_set_memory(editor->runner, NULL);
    if (editor->memory_page) zist_memory_page_set_memory(editor->memory_page, NULL);
    zist_memory_destroy(editor->memory);
    editor->memory = zist_memory_open(NULL, root);
    zist_runner_set_memory(editor->runner, editor->memory);
    if (editor->memory_page) zist_memory_page_set_memory(editor->memory_page, editor->memory);
    zist_sessions_set_project(editor->sessions, root);
    if (editor->git) zist_git_view_set_project(editor->git, root);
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
        zist_runner_rename_flow(editor->runner, event->previous, event->name);
        zist_sessions_rename_flow(editor->sessions, event->previous, event->name);
        if (editor->chat) zist_chat_rename_flow(editor->chat, event->previous, event->name);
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

/** Show the graph's selection in the inspector and update the toolbar. */
static void selection_changed(Ca_NodeGraph *graph, int selected, void *context)
{
    (void)selected;
    Zist_Editor *editor = context;
    int count = ca_node_graph_selection_count(graph);
    const char **keys = count > 0 ? malloc((size_t)count * sizeof(*keys)) : NULL;
    size_t found = 0;
    for (int i = 0; keys && i < graph->node_count && found < (size_t)count; ++i) {
        Ca_NgNodeState *state = ca_node_graph_state(graph, i);
        if (state && state->valid && ca_node_graph_is_selected(graph, i)) keys[found++] = state->key;
    }
    zist_graph_inspector_select(editor->inspector, keys, found);
    free(keys);
    update_controls(editor);
}

/** Make the node with key the graph's only selection. */
static void select_node(Zist_Editor *editor, const char *key)
{
    for (int i = 0; i < editor->graph.node_count; ++i) {
        Ca_NgNodeState *state = ca_node_graph_state(&editor->graph, i);
        if (!state || !state->valid || strcmp(state->key, key)) continue;
        ca_node_graph_clear_selection(&editor->graph);
        ca_node_graph_select(&editor->graph, i, false);
        selection_changed(&editor->graph, 1, editor);
        ca_div_invalidate(editor->canvas);
        return;
    }
}

/** Ask the workflow model whether a proposed pin pair is legal. */
static bool can_link(Ca_NodeGraph *graph, const Ca_NgPinRef *from, const Ca_NgPinRef *to, void *context)
{
    (void)graph;
    Zist_Editor *editor = context;
    return zist_workflow_can_link(&editor->workflow, from->node, from->pin, to->node, to->pin);
}

/** Apply a completed connect, reconnect, or disconnect gesture. */
static void link_changed(Ca_NodeGraph *graph, const Ca_NgLinkEvent *event, void *context)
{
    (void)graph;
    Zist_Editor *editor = context;
    if (zist_workflow_rewire(&editor->workflow, event->from.node, event->from.pin, event->to.node, event->to.pin,
                            event->detached.node, event->detached.pin)) {
        workflow_changed(editor);
    }
}

/**
 * Return the border color expressing a node's state in the current or last run. Each differs from the default
 * outline; running and waiting pulse in brightness.
 * @param pulse 0 to 1, the position in the pulse.
 */
static uint32_t state_color(const Zist_Palette *palette, Zist_StepState state, float pulse)
{
    switch (state) {
    case ZIST_STEP_RUNNING: return zist_theme_mix(palette->running[0], palette->running[1], pulse);
    case ZIST_STEP_WAITING: return zist_theme_mix(palette->waiting[0], palette->waiting[1], pulse);
    case ZIST_STEP_BLOCKED: return palette->blocked;
    case ZIST_STEP_DONE: return palette->done;
    case ZIST_STEP_FAILED: return palette->failed;
    case ZIST_STEP_BYPASSED: return palette->bypassed;
    default: return 0;
    }
}

/** Return the short header badge for a node. */
static const char *node_badge(const Zist_WorkflowNode *node)
{
    static const char *const agent_badges[ZIST_PROVIDER_COUNT][2] = {
        [ZIST_PROVIDER_CLAUDE] = {"CLAUDE", "CLAUDE · AUTO"},
        [ZIST_PROVIDER_CODEX] = {"CODEX", "CODEX · AUTO"},
        [ZIST_PROVIDER_CURSOR] = {"CURSOR", "CURSOR · AUTO"},
    };
    switch (node->type->kind) {
    case ZIST_NODE_AGENT:
        return agent_badges[node->agent.provider][node->agent.auto_approve && node->agent.access != ZIST_ACCESS_READ];
    case ZIST_NODE_DOCUMENT: return "DOC";
    case ZIST_NODE_SKILL: return "SKILL";
    case ZIST_NODE_DECISION: return node->decision.mode == ZIST_DECISION_ASK ? "ASK" : "RULE";
    case ZIST_NODE_LOOP: {
        static char labels[ZIST_LOOP_LIMIT][12];
        int passes = node->loop.max_iterations < 1 ? 1 : node->loop.max_iterations > ZIST_LOOP_LIMIT ? ZIST_LOOP_LIMIT :
                     node->loop.max_iterations;
        if (!labels[passes - 1][0]) snprintf(labels[passes - 1], sizeof(labels[0]), "×%d", passes);
        return labels[passes - 1];
    }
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
    const Zist_Palette *palette = zist_theme_palette(editor->settings.style, editor->settings.theme);

    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        const Zist_WorkflowNode *node = &nodes[i];
        ca_ng_node_begin(graph, &(Ca_NgNodeDesc){
            .key = node->key, .title = zist_workflow_title(node), .x = node->x, .y = node->y,
            .badge = node_badge(node), .width = NODE_WIDTH, .header_color = zist_theme_tint(palette, node->type->accent),
            .border_color = state_color(palette, zist_runner_step_state(editor->runner, node->key), pulse),
        });
        for (size_t j = 0; j < node->type->input_count; ++j) {
            ca_ng_input_pin(graph, &(Ca_NgPinDesc){
                .label = node->type->inputs[j],
                .open = !zist_workflow_input(workflow, node->key, (int)j),
            });
        }
        for (size_t j = 0; j < node->type->output_count; ++j) {
            ca_ng_output_pin(graph, &(Ca_NgPinDesc){.label = node->type->outputs[j]});
        }
        ca_ng_node_end(graph);
    }

    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        const Zist_WorkflowLink *link = &links[i];
        Zist_StepState source = zist_runner_step_state(editor->runner, link->from);
        float glow = source == ZIST_STEP_RUNNING ? pulse : source == ZIST_STEP_DONE ? 0.6f : 0.0f;
        bool feedback = zist_workflow_is_feedback(workflow, link);
        ca_ng_wire(graph, &(Ca_NgWireDesc){
            .src_node = link->from, .src_pin = link->output, .dst_node = link->to, .dst_pin = link->input,
            /* A running or finished source lights its wires. */
            .color = feedback ? zist_theme_mix(palette->feedback[0], palette->feedback[1], glow) :
                                zist_theme_mix(palette->wire[0], palette->wire[1], glow),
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
    ca_node_graph_clear_selection(&editor->graph);
    ca_node_graph_select(&editor->graph, editor->graph.node_count - 1, false);
    selection_changed(&editor->graph, 1, editor);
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
    zist_graph_inspector_select(editor->inspector, NULL, 0);
    workflow_changed(editor);
}

/** Frame the full workflow in the visible canvas. */
static void fit_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Editor *editor = context;
    ca_node_graph_request_fit(&editor->graph);
}

/** Show or hide the inspector panel and give its space to the canvas. */
static void toggle_inspector(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Editor *editor = context;
    editor->inspector_hidden = !editor->inspector_hidden;
    ca_set_hidden(zist_graph_inspector_div(editor->inspector), editor->inspector_hidden);
    update_controls(editor);
}

/** Fill the inspector's model dropdown when a CLI's list arrives. */
static void models_changed(Zist_AgentProvider provider, void *context)
{
    Zist_Editor *editor = context;
    if (editor->inspector) zist_graph_inspector_models_changed(editor->inspector, provider);
    ca_instance_request_frame_after(editor->instance, 0);
}

/** Apply an inspector request to the model, the graph selection, or the workspace. */
static void inspector_event(const Zist_InspectorEvent *event, void *context)
{
    Zist_Editor *editor = context;
    switch (event->type) {
    case ZIST_INSPECTOR_EDITED:
        workflow_changed(editor);
        break;
    case ZIST_INSPECTOR_SELECT:
        select_node(editor, event->node);
        break;
    case ZIST_INSPECTOR_OPEN_SOURCE: {
        Zist_WorkflowNode *node = zist_workflow_find(&editor->workflow, event->node);
        const char *root = node && node->scope == ZIST_SOURCE_PROJECT ? editor->root : editor->flow_directory;
        if (node && node->source_path && root) zist_file_workspace_open(editor->files, root, node->source_path);
        break;
    }
    case ZIST_INSPECTOR_REMOVE:
        remove_selected(NULL, editor);
        break;
    }
}

/** Dispatch window, chat, graph, or file shortcuts to their owners. */
static void editor_key(const Ca_Event *event, void *context)
{
    Zist_Editor *editor = context;
    if (zist_dialogs_key(editor->dialogs, event)) return;
    if (event->window != editor->window || event->key.action != CA_PRESS) return;
#ifdef __APPLE__
    const int primary = CA_MOD_SUPER;
#else
    const int primary = CA_MOD_CONTROL;
#endif
    int key = event->key.key;
    int page = zist_file_workspace_page(editor->files);
    if (zist_navigation_key(editor->navigation, event)) return;
    if (event->key.mods == (primary | CA_MOD_SHIFT) && key == CA_KEY_G) {
        zist_navigation_command(editor->navigation, ZIST_NAV_SHOW_SOURCE_CONTROL);
        return;
    }
    if (event->key.mods == primary) {
        if (key == CA_KEY_B) {
            zist_navigation_toggle(editor->navigation);
            return;
        }
        if (key == CA_KEY_K) {
            zist_navigation_command(editor->navigation, ZIST_NAV_SHOW_FLOWS);
            return;
        }
        if (key == CA_KEY_COMMA) {
            show_settings(editor);
            return;
        }
        if (key == CA_KEY_1 || key == CA_KEY_2) {
            zist_file_workspace_show_page(editor->files, key == CA_KEY_1 ? PAGE_CHAT : PAGE_GRAPH);
            return;
        }
        if (key == CA_KEY_3) {
            show_sessions(editor);
            return;
        }
    }
    if (zist_navigation_is_editing(editor->navigation)) return;
    if (page < 0) {
        zist_file_workspace_key(editor->files, event);
    } else if (page == PAGE_CHAT) {
        if (key == CA_KEY_ESCAPE && !event->key.mods && !zist_chat_close_viewer(editor->chat)) zist_chat_stop(editor->chat);
    } else if (!event->key.mods && ca_node_graph_hovered(&editor->graph)) {
        if (key == CA_KEY_DELETE || key == CA_KEY_BACKSPACE) remove_selected(NULL, editor);
        else if (key == CA_KEY_F && editor->workflow.nodes.count) fit_clicked(NULL, editor);
    }
}

/** Attach files dropped on the window to the chat message and show the chat. */
static void files_dropped(Ca_Window *window, const char *const *paths, int count, float x, float y, void *context)
{
    (void)window;
    (void)x;
    (void)y;
    Zist_Editor *editor = context;
    if (editor->closing || count <= 0) return;
    zist_file_workspace_show_page(editor->files, PAGE_CHAT);
    zist_chat_attach(editor->chat, paths, (size_t)count);
}

/** Close the workspace tab of a Library document that was moved to the trash. */
static void forget_workspace_file(const char *root, const char *path, void *context)
{
    Zist_Editor *editor = context;
    zist_file_workspace_forget(editor->files, root, path);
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

/** Draw the Source Control tab in the Inspector, or forget it before the pane is rebuilt. */
static void source_control(bool mount, void *context)
{
    Zist_Editor *editor = context;
    if (editor->git) zist_git_view_mount_pane(editor->git, mount);
}

/** Return the part of path below directory, treating either slash as a separator, or NULL outside it. */
static const char *path_below(const char *directory, const char *path)
{
    size_t i = 0;
    for (; directory[i]; ++i) {
        if (!path[i]) return NULL;
        char a = directory[i] == '\\' ? '/' : directory[i], b = path[i] == '\\' ? '/' : path[i];
#ifdef _WIN32
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
#endif
        if (a != b) return NULL;
    }
    if (path[i] == '/' || path[i] == '\\') return path + i + 1;
    return path[i] ? NULL : path + i;
}

/** Open a repository file, as a project file when it lies in the project so it can join the graph. */
static void open_git_file(const char *root, const char *path, void *context)
{
    Zist_Editor *editor = context;
    size_t size = strlen(root) + strlen(path) + 2;
    char *full = malloc(size);
    if (!full) return;
    snprintf(full, size, "%s/%s", root, path);
    const char *relative = editor->root ? path_below(editor->root, full) : NULL;
    if (relative && *relative) zist_file_workspace_open(editor->files, editor->root, relative);
    else zist_file_workspace_open(editor->files, root, path);
    free(full);
}

/** Count unsaved open files that a Git command might change. */
static bool unsaved_files(const char *directory, size_t *count, uint64_t *revision, void *context)
{
    Zist_Editor *editor = context;
    return zist_file_workspace_unsaved(editor->files, directory, count, revision);
}

/** Show what Git changed on disk: reload clean file tabs and the project tree. */
static void git_files_changed(const char *root, void *context)
{
    (void)root;
    Zist_Editor *editor = context;
    zist_file_workspace_reload(editor->files);
    zist_navigation_command(editor->navigation, ZIST_NAV_REFRESH);
}

/** Bring the Git page into view. */
static void show_git_page(void *context)
{
    Zist_Editor *editor = context;
    zist_file_workspace_show_page(editor->files, PAGE_GIT);
}

/** Open a folder, such as a fresh clone, as the project. */
static void open_git_folder(const char *path, void *context)
{
    Zist_Editor *editor = context;
    zist_navigation_open_folder(editor->navigation, path);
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

/** Tell the user why a session action failed. */
static void show_session_error(Zist_Editor *editor, const char *heading, const char *reason)
{
    zist_dialog_show(editor->dialogs, &(Zist_DialogDesc){.title = "Sessions", .heading = heading, .message = reason});
}

/** Save the conversation as a session and start an empty one in the chat. */
static void new_conversation(void *context)
{
    Zist_Editor *editor = context;
    if (!zist_sessions_start_new(editor->sessions)) {
        show_session_error(editor, "A new conversation could not be started.",
                           "Wait for the current message to finish, or stop it, first.");
        return;
    }
    zist_file_workspace_show_page(editor->files, PAGE_CHAT);
}

/** Show the Sessions tab of the navigation pane with its search focused. */
static void show_sessions(void *context)
{
    Zist_Editor *editor = context;
    zist_navigation_command(editor->navigation, ZIST_NAV_SHOW_SESSIONS);
}

/** Show the project memory page in a tab of its own. */
static void show_memory(void *context)
{
    Zist_Editor *editor = context;
    zist_file_workspace_show_page(editor->files, PAGE_MEMORY);
}

/** Draw the Sessions tab into the navigation pane, or forget the widgets drawn last time. */
static void sessions_pane(bool mount, bool focus, void *context)
{
    Zist_Editor *editor = context;
    if (editor->session_panel) zist_session_panel_mount(editor->session_panel, mount, focus);
}

/** Make a flow active by name, for a run that must resume in the flow it went through. */
static bool activate_session_flow(const char *name, void *context)
{
    Zist_Editor *editor = context;
    const char *error = NULL;
    if (!zist_flows_find(editor->flows, name)) return false;
    if (!zist_flows_activate(editor->flows, name, &error)) {
        show_session_error(editor, "The flow could not be opened.", error ? error : "The flow is unavailable.");
        return false;
    }
    return true;
}

/** Open a saved session in the chat. The active flow stays; the conversation's next message runs through it. */
static void open_session(const char *id, void *context)
{
    Zist_Editor *editor = context;
    const char *error = NULL;
    if (zist_runner_busy(editor->runner)) {
        show_session_error(editor, "The session could not be opened.",
                           "Wait for the current message to finish, or stop it, first.");
        return;
    }
    if (!zist_sessions_open(editor->sessions, id, &error)) {
        show_session_error(editor, "The session could not be opened.", error ? error : "Its file could not be read.");
        return;
    }
    zist_file_workspace_show_page(editor->files, PAGE_CHAT);
}

/** Move an agent node to another provider, clearing a model the new provider does not offer. */
static bool switch_provider(const char *key, Zist_AgentProvider provider, void *context)
{
    Zist_Editor *editor = context;
    size_t index = zist_workflow_index(&editor->workflow, key);
    Zist_WorkflowNode *node = ca_dyn_array_at(&editor->workflow.nodes, index);
    if (!node || node->type->kind != ZIST_NODE_AGENT) return false;
    if (node->agent.provider == provider) return true;
    node->agent.provider = provider;
    node->agent.model[0] = '\0';
    workflow_changed(editor);
    return true;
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
    case COMMAND_INSPECTOR:
        zist_file_workspace_show_page(editor->files, PAGE_GRAPH);
        toggle_inspector(NULL, editor);
        break;
    case COMMAND_SETTINGS:
        show_settings(editor);
        break;
    case COMMAND_SESSIONS:
        show_sessions(editor);
        break;
    case COMMAND_MEMORY:
        show_memory(editor);
        break;
    case COMMAND_NEW_CONVERSATION:
        new_conversation(editor);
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
#ifdef __APPLE__
        {0, "Source control    ⇧⌘G", COMMAND_NAVIGATION, ZIST_NAV_SHOW_SOURCE_CONTROL},
#else
        {0, "Source control    Ctrl+Shift+G", COMMAND_NAVIGATION, ZIST_NAV_SHOW_SOURCE_CONTROL},
#endif
        {0, NULL, 0, 0},
        {0, "Refresh", COMMAND_NAVIGATION, ZIST_NAV_REFRESH},
        {1, SHORTCUT("Switch flow…", "K"), COMMAND_NAVIGATION, ZIST_NAV_SHOW_FLOWS},
        {1, "New flow…", COMMAND_NAVIGATION, ZIST_NAV_NEW_FLOW},
        {1, NULL, 0, 0},
        {1, "Rename flow…", COMMAND_NAVIGATION, ZIST_NAV_RENAME_FLOW},
        {1, "Duplicate flow", COMMAND_NAVIGATION, ZIST_NAV_DUPLICATE_FLOW},
        {1, "Move flow to trash…", COMMAND_NAVIGATION, ZIST_NAV_TRASH_FLOW},
        {1, NULL, 0, 0},
        {1, "Import flow…", COMMAND_NAVIGATION, ZIST_NAV_IMPORT_FLOW},
        {1, "Export flow…", COMMAND_NAVIGATION, ZIST_NAV_EXPORT_FLOW},
        {1, NULL, 0, 0},
        {1, "Library", COMMAND_NAVIGATION, ZIST_NAV_SHOW_LIBRARY},
        {1, "New instruction…", COMMAND_NAVIGATION, ZIST_NAV_NEW_INSTRUCTION},
        {1, "New skill…", COMMAND_NAVIGATION, ZIST_NAV_NEW_SKILL},
        {2, SHORTCUT("Chat", "1"), COMMAND_CHAT, 0},
        {2, SHORTCUT("Graph", "2"), COMMAND_GRAPH, 0},
        {2, SHORTCUT("Sessions", "3"), COMMAND_SESSIONS, 0},
        {2, "Project memory", COMMAND_MEMORY, 0},
        {2, "New conversation", COMMAND_NEW_CONVERSATION, 0},
        {2, NULL, 0, 0},
        {2, SHORTCUT("Toggle sidebar", "B"), COMMAND_SIDEBAR, 0},
        {2, "Toggle inspector", COMMAND_INSPECTOR, 0},
        {2, "Fit graph", COMMAND_FIT, 0},
        {2, NULL, 0, 0},
        {2, SHORTCUT("Settings…", ","), COMMAND_SETTINGS, 0},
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

/** Redraw the graph and the inspector whenever run states change; the runner emits before the shell is built. */
static void run_event(const Zist_RunEvent *event, void *context)
{
    Zist_Editor *editor = context;
    if (!editor->canvas) return;
    if (event->type == ZIST_RUN_STATES_CHANGED || event->type == ZIST_RUN_STARTED || event->type == ZIST_RUN_FINISHED ||
        event->type == ZIST_RUN_PAUSED || event->type == ZIST_RUN_RESUMED || event->type == ZIST_RUN_CLEARED) {
        ca_div_invalidate(editor->canvas);
        if (editor->inspector) zist_graph_inspector_refresh(editor->inspector);
        update_controls(editor);
    }
}

/** Re-parse the stylesheet with the current appearance settings and redraw what depends on them. */
static void apply_settings(Zist_Editor *editor)
{
    editor->settings_due = 0;
    zist_settings_clamp(&editor->settings);
    zist_settings_save(&editor->settings);
    zist_runner_set_auto_approve(editor->runner, editor->settings.auto_approve);
    zist_runner_set_context_limit(editor->runner, (uint32_t)editor->settings.context_size * 1000u);
    float scale = (float)editor->settings.ui_scale / 100.0f;
    if (ca_instance_get_scale(editor->instance) != scale) ca_instance_set_scale(editor->instance, scale);
    Ca_Stylesheet *style = parse_styles(&editor->settings);
    if (style) {
        Ca_Stylesheet *previous = editor->style;
        ca_instance_set_stylesheet(editor->instance, style);
        editor->style = style;
        ca_css_destroy(previous);
    }
    zist_chat_settings_changed(editor->chat);
    zist_file_workspace_set_style(editor->files, editor->settings.doc_width, editor->settings.doc_font,
                                  editor->settings.doc_line);
    zist_file_workspace_set_theme(editor->files, editor->settings.style, editor->settings.theme);
    zist_graph_inspector_set_palette(editor->inspector, zist_theme_palette(editor->settings.style, editor->settings.theme));
    ca_div_invalidate(editor->canvas);
}

/** Apply a settings change shortly after the last one, so dragging a slider does not re-style every frame. */
static void settings_edited(void *context)
{
    Zist_Editor *editor = context;
    editor->settings_due = uv_hrtime() + settings_delay_ns;
    ca_instance_request_frame_after(editor->instance, 0.07);
}

/** Show the settings page in a tab of its own. */
static void show_settings(void *context)
{
    Zist_Editor *editor = context;
    zist_file_workspace_show_page(editor->files, PAGE_SETTINGS);
    zist_settings_page_shown(editor->settings_page);
}

/** Build the graph page: toolbar, canvas host, inspector panel, and footer. */
static void build_graph_page(Zist_Editor *editor)
{
    editor->graph_page = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-graph-page"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-graph-header"});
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
    editor->inspector_button = ca_btn_begin(&(Ca_BtnDesc){
        .text = CA_ICON_NF_COD_LAYOUT_SIDEBAR_RIGHT, .style = "zist-button icon on",
        .on_click = toggle_inspector, .click_data = editor,
    });
    ca_btn_end();
    ca_tooltip_for_widget(editor->inspector_button, &(Ca_TooltipDesc){.text = "Toggle inspector"});
    ca_div_end();
    ca_div_end();

    ca_div_begin(&(Ca_DivDesc){.style = "zist-graph-body"});
    editor->canvas = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-canvas-host"});
    ca_div_end();
    editor->inspector = zist_graph_inspector_mount(&editor->workflow, editor->runner, editor->models,
                                                   zist_theme_palette(editor->settings.style, editor->settings.theme),
                                                   inspector_event, editor);
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.style = "zist-status"});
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
    editor->chat = zist_chat_mount(editor->window, editor->runner, &editor->workflow, &editor->settings, &(Zist_ChatCallbacks){
        .open_link = open_chat_link, .open_flows = chat_flow_clicked, .new_conversation = new_conversation,
        .show_sessions = show_sessions, .activate_flow = activate_session_flow, .switch_provider = switch_provider,
        .context = editor,
    });
    build_graph_page(editor);
    editor->settings_page = zist_settings_page_mount(&editor->settings, &(Zist_SettingsCallbacks){
        .changed = settings_edited, .context = editor,
    });
    Ca_Div *git_page = zist_git_view_mount_page(editor->git);
    editor->memory_page = zist_memory_page_mount(editor->dialogs);
    if (editor->memory_page) zist_memory_page_set_memory(editor->memory_page, editor->memory);
    if (editor->chat && editor->settings_page && git_page && editor->memory_page) {
        const Zist_WorkspacePage pages[] = {
            [PAGE_CHAT] = {.label = CA_ICON_NF_COD_COMMENT_DISCUSSION "  Chat", .div = zist_chat_page(editor->chat)},
            [PAGE_GRAPH] = {.label = CA_ICON_NF_COD_TYPE_HIERARCHY "  Graph", .div = editor->graph_page},
            [PAGE_SETTINGS] = {.label = CA_ICON_NF_COD_SETTINGS_GEAR "  Settings",
                               .div = zist_settings_page_div(editor->settings_page), .transient = true},
            [PAGE_GIT] = {.label = CA_ICON_NF_COD_SOURCE_CONTROL "  Git", .div = git_page, .transient = true},
            [PAGE_MEMORY] = {.label = CA_ICON_NF_COD_LIGHTBULB "  Memory", .div = zist_memory_page_div(editor->memory_page),
                             .transient = true},
        };
        editor->files = zist_file_workspace_mount(editor->instance, editor->window, editor->dialogs, pages, PAGE_COUNT, tabs,
                                                  add_open_file, editor);
        if (editor->files) {
            zist_file_workspace_set_style(editor->files, editor->settings.doc_width, editor->settings.doc_font,
                                          editor->settings.doc_line);
            zist_file_workspace_set_theme(editor->files, editor->settings.style, editor->settings.theme);
        }
    }
    ca_div_end();
    ca_split_end();
    ca_ui_end();
    if (editor->inspector) zist_graph_inspector_set_flow(editor->inspector, editor->flow);
    return navigation_mounted && editor->chat && editor->files && editor->inspector && editor->settings_page &&
           editor->memory_page;
}

/** Close the project picker when its owning editor window closes. */
static void editor_window_closed(const Ca_Event *event, void *context)
{
    Zist_Editor *editor = context;
    if (event->window == editor->window) zist_editor_close(editor);
}

/** Parse the shared stylesheet: the theme first, then every module's rules, then the appearance settings. */
static Ca_Stylesheet *parse_styles(const Zist_Settings *settings)
{
    char *theme = zist_theme_css(settings->style, settings->theme);
    if (!theme) return NULL;
    const char *const sheets[] = {
        theme, editor_css, zist_graph_inspector_css, zist_navigation_css, zist_file_workspace_css,
        zist_markdown_css, zist_copy_button_css, zist_chat_css, zist_dialog_css, zist_settings_page_css, zist_agent_panel_css,
        zist_git_view_css, zist_session_panel_css, zist_memory_page_css,
    };
    char *preferences = zist_settings_css(settings);
    if (!preferences) {
        free(theme);
        return NULL;
    }
    size_t size = strlen(preferences) + 1;
    for (size_t i = 0; i < sizeof(sheets) / sizeof(sheets[0]); ++i) size += strlen(sheets[i]);
    char *style = malloc(size);
    if (!style) {
        free(theme);
        free(preferences);
        return NULL;
    }
    char *end = style;
    for (size_t i = 0; i < sizeof(sheets) / sizeof(sheets[0]); ++i) {
        size_t length = strlen(sheets[i]);
        memcpy(end, sheets[i], length);
        end += length;
    }
    strcpy(end, preferences);
    free(theme);
    free(preferences);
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
    zist_settings_load(&editor->settings);
    ca_instance_set_scale(instance, (float)editor->settings.ui_scale / 100.0f);
    editor->runner = zist_runner_create();
    if (editor->runner) {
        zist_runner_set_auto_approve(editor->runner, editor->settings.auto_approve);
        zist_runner_set_context_limit(editor->runner, (uint32_t)editor->settings.context_size * 1000u);
    }
    editor->style = parse_styles(&editor->settings);
    editor->sessions = editor->runner ? zist_sessions_create(NULL, editor->runner) : NULL;
    if (!editor->runner || !editor->sessions || !editor->style || !ca_node_graph_init(&editor->graph) ||
        !zist_runner_observe(editor->runner, run_event, editor)) {
        zist_editor_destroy(editor);
        return NULL;
    }
    editor->flows = zist_flows_create(NULL);
    if (!editor->flows || !zist_flows_observe(editor->flows, flows_event, editor)) {
        zist_editor_destroy(editor);
        return NULL;
    }
    editor->dialogs = zist_dialogs_create(instance);
    editor->models = zist_model_catalog_create(models_changed, editor);
    editor->git = editor->dialogs ? zist_git_view_create(instance, editor->dialogs, &(Zist_GitViewCallbacks){
        .open_file = open_git_file, .unsaved = unsaved_files, .files_changed = git_files_changed,
        .show_output = show_git_page, .open_folder = open_git_folder, .context = editor,
    }) : NULL;
    editor->session_panel = editor->dialogs ? zist_session_panel_create(editor->sessions, editor->dialogs,
        &(Zist_SessionPanelCallbacks){.open_session = open_session, .new_conversation = new_conversation,
                                      .show_memory = show_memory, .context = editor}) : NULL;
    if (!editor->dialogs || !editor->models || !editor->git || !editor->session_panel) {
        zist_editor_destroy(editor);
        return NULL;
    }
    editor->navigation = zist_navigation_create(instance, editor->dialogs, directory, editor->flows, &(Zist_NavigationCallbacks){
        .add_document = add_document_node, .document_removed = forget_workspace_file, .open_file = open_workspace_file,
        .project_changed = project_changed, .show_graph = show_graph, .show_settings = show_settings,
        .source_control = source_control, .sessions = sessions_pane, .context = editor,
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
    ca_instance_set_file_drop_handler(instance, files_dropped, editor);
    return editor;
}

/**
 * Frame a freshly loaded graph once its page has been laid out. A hidden page measures the canvas at
 * almost nothing, so the first fit would zoom out to the minimum; repeat it for a few frames after the
 * Graph page appears, when the canvas has its real size.
 */
static void refit_graph(Zist_Editor *editor)
{
    bool shown = zist_file_workspace_page(editor->files) == PAGE_GRAPH;
    if (!shown || editor->refit_frames <= 0) return;
    --editor->refit_frames;
    ca_node_graph_request_fit(&editor->graph);
    ca_div_invalidate(editor->canvas);
    ca_instance_request_frame_after(editor->instance, 0);
}

void zist_editor_tick(Zist_Editor *editor)
{
    refit_graph(editor);
    zist_dialogs_tick(editor->dialogs);
    zist_file_workspace_tick(editor->files);
    bool pending = zist_runner_tick(editor->runner);
    if (zist_sessions_tick(editor->sessions)) pending = true;
    bool loading = zist_chat_tick(editor->chat);
    if (editor->dirty && editor->save_due && uv_hrtime() >= editor->save_due) save_workflow(editor);
    if (editor->settings_due && uv_hrtime() >= editor->settings_due) apply_settings(editor);
    bool listing = zist_model_catalog_tick(editor->models);
    bool git_visible = zist_navigation_source_control_visible(editor->navigation);
    if (zist_git_view_tick(editor->git, git_visible)) ca_instance_request_frame_after(editor->instance, 0.05);
    else if (git_visible) ca_instance_request_frame_after(editor->instance, 1.0);
    if (listing || zist_settings_page_pending(editor->settings_page)) ca_instance_request_frame_after(editor->instance, 0.1);
    if (zist_runner_busy(editor->runner)) {
        ca_div_invalidate(editor->canvas);
        ca_instance_request_frame_after(editor->instance, 1.0 / 30.0);
    } else if (loading) {
        ca_instance_request_frame_after(editor->instance, 1.0 / 30.0);
    } else if (pending) {
        ca_instance_request_frame_after(editor->instance, 0.5);
    }
}

void zist_editor_close(Zist_Editor *editor)
{
    if (editor) {
        editor->closing = true;
        ca_instance_set_file_drop_handler(editor->instance, NULL, NULL);
        zist_chat_close(editor->chat);
        if (editor->settings_due) apply_settings(editor);
        zist_settings_page_close(editor->settings_page);
        zist_model_catalog_close(editor->models);
        save_workflow(editor);
        zist_sessions_flush(editor->sessions);
        zist_dialogs_close(editor->dialogs);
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
    zist_model_catalog_destroy(editor->models);
    /* Git's processes and watches live on the libuv loop that destroying the runner shuts down. */
    zist_git_view_destroy(editor->git);
    zist_sessions_flush(editor->sessions);
    zist_runner_destroy(editor->runner);
    zist_sessions_destroy(editor->sessions);
    zist_memory_destroy(editor->memory);
    zist_chat_destroy(editor->chat);
    zist_graph_inspector_destroy(editor->inspector);
    ca_node_graph_destroy(&editor->graph);
    zist_workflow_destroy(&editor->workflow);
    zist_navigation_destroy(editor->navigation);
    zist_dialogs_destroy(editor->dialogs);
    zist_memory_page_destroy(editor->memory_page);
    zist_session_panel_destroy(editor->session_panel);
    zist_flows_destroy(editor->flows);
    zist_file_workspace_destroy(editor->files);
    ca_css_destroy(editor->style);
    free(editor->root);
    free(editor->flow);
    free(editor->flow_directory);
    free(editor);
}
