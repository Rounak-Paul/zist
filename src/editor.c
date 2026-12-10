#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "editor.h"
#include "navigation.h"
#include "file_workspace.h"
#include "markdown.h"
#include "workflow.h"

#include <ca_components.h>
#include <ca_node_graph.h>
#include <uv.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const agent_inputs[] = {"Instructions", "Context", "Skills"};
static const char *const concat_inputs[] = {"Text A", "Text B"};
static const Zist_NodeType types[] = {
    {.name = "Markdown", .accent = 0x28473DFF, .output = "Text"},
    {.name = "Agent", .accent = 0x4C3D29FF, .inputs = agent_inputs, .input_count = 3, .output = "Reply"},
    {.name = "Concat", .accent = 0x2C4054FF, .inputs = concat_inputs, .input_count = 2, .output = "Text"},
};

static const Zist_NodeType skill_type = {.name = "Skill", .accent = 0x453756FF, .output = "Skill"};

static const char editor_css[] =
    ".ca-titlebar { height: 34px; background: #141e21; border-bottom: 1px solid #344549; }"
    ".ca-titlebar-title { color: #d8ede6; font-size: 12px; }"
    ".ca-titlebar-control { color: #b3d7c8; }"
    ".ca-titlebar-control:hover { background: #283e3a; color: #e1f3eb; }"
    ".ca-titlebar-control:active { background: #334f46; }"
    ".ca-titlebar-close:hover { background: #733b43; color: #fff2f3; }"
    ".zist-root { overflow: hidden; background: #101619; }"
    ".zist-editor-split { height: 100%; flex-grow: 1; flex-basis: 1px;"
        " min-width: 0px; min-height: 0px; overflow: hidden; background: #28383b; }"
    ".zist-workspace { height: 100%; flex-grow: 1; min-width: 0px; min-height: 0px; overflow: hidden; }"
    ".zist-graph-page { width: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px;"
        " overflow: hidden; background: #0b1215; }"
    ".zist-toolbar { width: 100%; min-height: 45px; padding: 8px 12px; gap: 6px; flex-wrap: wrap;"
        " align-items: center; flex-shrink: 0; background: #141e21; border-bottom: 1px solid #344549; }"
    ".zist-separator { width: 1px; height: 21px; margin: 0px 3px;"
        " flex-shrink: 0; background: #344549; }"
    ".zist-button { background: #192629; color: #d0e9df; border: 1px solid #3b5454;"
        " border-radius: 2px; padding: 0px 9px; font-size: 12px; flex-shrink: 0; }"
    ".zist-button:hover { background: #283e3a; border-color: #699887; }"
    ".zist-button:active { background: #334f46; }"
    ".zist-add { color: #a7e1c1; }"
    ".zist-preview { color: #f2cd80; }"
    ".zist-canvas-host { position: absolute; top: 43px; bottom: 31px; left: 0px; right: 0px; overflow: hidden; }"
    ".ca-ng-canvas.zist-canvas { flex-grow: 1; width: 100%; height: 100%; min-height: 0px;"
        " background: #0b1215; overflow: hidden; }"
    ".ca-ng-grid { background: #162428; }"
    ".ca-ng-grid.major { background: #223237; }"
    ".ca-ng-node { background: #152124; border-color: #405b5a; border-radius: 3px; }"
    ".ca-ng-node.selected { border-color: #a2e4c1; }"
    ".ca-ng-title { color: #e1f3eb; font-size: 13px; font-weight: bold; }"
    ".ca-ng-pin-label { color: #adcec3; font-size: 12px; }"
    ".ca-ng-separator { background: #304645; }"
    ".ca-ng-link { background: #b2efcf; }"
    ".ca-ng-wire.dimmed { opacity: 0.55; }"
    ".zist-status { position: absolute; bottom: 0px; left: 0px; width: 100%; height: 31px; align-items: center; gap: 12px;"
        " padding: 0px 12px; background: #141e21; border-top: 1px solid #344549; overflow: hidden; }"
    ".zist-count { color: #b3d7c8; font-size: 11px; flex-shrink: 0; }"
    ".zist-empty { color: #95b3ae; font-size: 13px; }";

enum { NODE_WIDTH = 182, NODE_SPACING_X = 216, NODE_SPACING_Y = 152 };
static const double preview_step = 0.42;
static const double preview_pulse = 0.68;

struct Zist_Editor {
    Ca_Instance *instance;
    Ca_Window *window;
    Ca_Stylesheet *style;
    Zist_Workflow workflow;
    Ca_NodeGraph graph;
    Zist_Navigation *navigation;
    Zist_FileWorkspace *files;
    Ca_Div *workspace, *graph_page, *toolbar, *canvas, *footer;
    Ca_Label *count;
    Ca_Button *remove_button, *preview_button, *fit_button;
    Ca_Progress *progress;
    bool closing;
    struct AddNodeAction {
        Zist_Editor *editor;
        const Zist_NodeType *type;
    } add_actions[sizeof(types) / sizeof(types[0])];
    size_t *preview_layers;
    double preview_started, preview_elapsed, preview_duration;
};

/** Update the graph toolbar and footer from the current model and selection. */
static void update_controls(Zist_Editor *editor)
{
    size_t nodes = editor->workflow.nodes.count;
    size_t links = editor->workflow.links.count;
    char count[96];
    snprintf(count, sizeof(count), "%zu %s  ·  %zu %s", nodes, nodes == 1 ? "node" : "nodes",
             links, links == 1 ? "link" : "links");
    ca_set_text(editor->count, count);
    ca_set_disabled(editor->remove_button, ca_node_graph_selection_count(&editor->graph) == 0);
    ca_set_disabled(editor->fit_button, nodes == 0);
    ca_set_disabled(editor->preview_button, links == 0);
}

/** Restore idle visuals and release a completed or cancelled preview. */
static void stop_preview(Zist_Editor *editor)
{
    if (!editor->preview_layers) return;
    free(editor->preview_layers);
    editor->preview_layers = NULL;
    ca_set_hidden(editor->progress, true);
    ca_set_text(editor->preview_button, "Preview flow");
    ca_div_invalidate(editor->canvas);
}

/** Assign an animation stage to each node, following the directed links. */
static bool prepare_preview(Zist_Editor *editor)
{
    size_t count = editor->workflow.nodes.count;
    size_t *layers = calloc(count, sizeof(*layers));
    size_t *incoming = calloc(count, sizeof(*incoming));
    if (!layers || !incoming) {
        free(layers);
        free(incoming);
        return false;
    }

    const Zist_WorkflowNode *nodes = editor->workflow.nodes.data;
    const Zist_WorkflowLink *links = editor->workflow.links.data;
    size_t link_count = editor->workflow.links.count;
    for (size_t i = 0; i < link_count; ++i) {
        ++incoming[zist_workflow_index(&editor->workflow, links[i].to)];
    }

    size_t last_stage = 0;
    for (size_t visited = 0; visited < count; ++visited) {
        size_t source = 0;
        while (source < count && incoming[source] != 0) ++source;
        if (source == count) break;
        incoming[source] = SIZE_MAX;
        size_t next = layers[source] + 1;
        if (layers[source] > last_stage) last_stage = layers[source];
        for (size_t i = 0; i < link_count; ++i) {
            if (strcmp(links[i].from, nodes[source].key)) continue;
            size_t destination = zist_workflow_index(&editor->workflow, links[i].to);
            if (incoming[destination] == SIZE_MAX) continue;
            --incoming[destination];
            if (next > layers[destination]) layers[destination] = next;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        if (incoming[i] != SIZE_MAX) layers[i] = last_stage;
    }
    free(incoming);
    editor->preview_layers = layers;
    editor->preview_started = (double)uv_hrtime() / 1e9;
    editor->preview_elapsed = 0;
    editor->preview_duration = last_stage * preview_step + preview_pulse;
    return true;
}

/** Start or stop a visual-only preview of the user's current wiring. */
static void preview_clicked(Ca_Button *button, void *context)
{
    Zist_Editor *editor = context;
    if (editor->preview_layers) {
        stop_preview(editor);
    } else if (editor->workflow.links.count && prepare_preview(editor)) {
        ca_node_graph_clear_selection(&editor->graph);
        update_controls(editor);
        ca_set_text(button, "Stop preview");
        ca_progress_set(editor->progress, 0);
        ca_set_hidden(editor->progress, false);
        ca_div_invalidate(editor->canvas);
        ca_instance_request_frame_after(editor->instance, 0);
    }
}

void zist_editor_tick(Zist_Editor *editor)
{
    zist_file_workspace_tick(editor->files);
    if (!editor->preview_layers) return;
    editor->preview_elapsed = (double)uv_hrtime() / 1e9 - editor->preview_started;
    if (editor->preview_elapsed >= editor->preview_duration) {
        stop_preview(editor);
        return;
    }
    ca_progress_set(editor->progress, (float)(editor->preview_elapsed / editor->preview_duration));
    ca_div_invalidate(editor->canvas);
    ca_instance_request_frame_after(editor->instance, 1.0 / 30.0);
}

/** Compute the pulse envelope at the given stage of the visual preview. */
static float pulse_at(const Zist_Editor *editor, size_t stage)
{
    if (!editor->preview_layers) return 0;
    double phase = (editor->preview_elapsed - preview_step * (double)stage) / preview_pulse;
    return phase > 0 && phase < 1 ? (float)sin(phase * 3.141592653589793) : 0;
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
}

/** Enable selection actions when the canvas selection changes. */
static void selection_changed(Ca_NodeGraph *graph, int selected, void *context)
{
    (void)graph;
    (void)selected;
    update_controls(context);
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
        stop_preview(editor);
        update_controls(editor);
        ca_div_invalidate(editor->canvas);
    }
}

/** Render model nodes and links into the clipped Causality canvas. */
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

    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        const Zist_WorkflowNode *node = &nodes[i];
        float pulse = editor->preview_layers ? pulse_at(editor, editor->preview_layers[i]) : 0;
        ca_ng_node_begin(graph, &(Ca_NgNodeDesc){
            .key = node->key, .title = node->title ? node->title : node->type->name, .x = node->x, .y = node->y,
            .badge = node->source_path ? (node->type == &skill_type ? "SKILL" : "MD") : NULL,
            .width = NODE_WIDTH, .header_color = node->type->accent,
            .border_color = pulse > 0 ? ca_color(0.28f + 0.49f * pulse, 0.46f + 0.51f * pulse,
                                                0.42f + 0.36f * pulse, 1.0f) : 0,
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
        float pulse = 0;
        if (editor->preview_layers) {
            size_t source = zist_workflow_index(workflow, link->from);
            pulse = pulse_at(editor, editor->preview_layers[source]);
        }
        ca_ng_wire(graph, &(Ca_NgWireDesc){
            .src_node = link->from, .dst_node = link->to, .dst_pin = link->input,
            .color = ca_color(0.30f + 0.56f * pulse, 0.56f + 0.44f * pulse, 0.49f + 0.31f * pulse, 1.0f),
        });
    }

    if (!workflow->nodes.count) {
        ca_div_begin(&(Ca_DivDesc){
            .position = CA_POSITION_ABSOLUTE, .pos_x = 24, .pos_y = 24,
            .no_hover = true,
        });
        ca_text(&(Ca_TextDesc){.text = "Add a node to start", .style = "zist-empty"});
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
    float offset = (float)(editor->workflow.nodes.count % 6) * 18.0f;
    *x = center_x - NODE_WIDTH * 0.5f + offset;
    *y = center_y - 56.0f + offset;
}

/** Place a node in the visible workspace, optionally linked to a project document. */
static bool add_node(Zist_Editor *editor, const Zist_NodeType *type, const char *title, const char *path)
{
    float x, y;
    choose_position(editor, &x, &y);
    Zist_WorkflowNode *node = zist_workflow_add(&editor->workflow, type, x, y, title, path);
    if (!node) return false;
    if (!ca_node_graph_add_state(&editor->graph, node->key, x, y)) {
        zist_workflow_remove(&editor->workflow, node->key);
        return false;
    }
    stop_preview(editor);
    ca_node_graph_select(&editor->graph, editor->graph.node_count - 1, false);
    update_controls(editor);
    ca_div_invalidate(editor->canvas);
    return true;
}

/** Create an unbound node from a graph toolbar action. */
static void add_node_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const struct AddNodeAction *action = context;
    add_node(action->editor, action->type, NULL, NULL);
}

/** Create a node from the Inspector without copying or changing the source file. */
static bool add_document_node(const char *title, const char *path, bool skill, void *context)
{
    Zist_Editor *editor = context;
    if (!add_node(editor, skill ? &skill_type : &types[0], title, path)) return false;
    zist_file_workspace_show_graph(editor->files);
    return true;
}

/** Delete selected nodes and incident links as one editor operation. */
static void remove_selected(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Editor *editor = context;
    if (!ca_node_graph_selection_count(&editor->graph)) return;
    stop_preview(editor);
    for (int i = 0; i < editor->graph.node_count; ++i) {
        if (ca_node_graph_is_selected(&editor->graph, i)) {
            Ca_NgNodeState *state = ca_node_graph_state(&editor->graph, i);
            zist_workflow_remove(&editor->workflow, state->key);
        }
    }
    ca_node_graph_clear_selection(&editor->graph);
    update_controls(editor);
    ca_div_invalidate(editor->canvas);
}

/** Frame the full workflow in the visible canvas. */
static void fit_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Editor *editor = context;
    ca_node_graph_request_fit(&editor->graph);
}

/** Dispatch graph or file shortcuts to the active central tab. */
static void editor_key(const Ca_Event *event, void *context)
{
    Zist_Editor *editor = context;
    if (event->window != editor->window || zist_navigation_is_editing(editor->navigation)) return;
    if (!zist_file_workspace_graph_active(editor->files)) {
        zist_file_workspace_key(editor->files, event);
    } else if (event->key.action == CA_PRESS && ca_node_graph_hovered(&editor->graph) &&
        (event->key.key == CA_KEY_DELETE || event->key.key == CA_KEY_BACKSPACE)) {
        remove_selected(NULL, editor);
    }
}

/** Open the selected Inspector file in the central workspace. */
static void open_workspace_file(const char *root, const char *path, void *context)
{
    Zist_Editor *editor = context;
    zist_file_workspace_open(editor->files, root, path);
}

/** Build the Inspector, controls, canvas host, and bounded workspace footer. */
static bool build_shell(Zist_Editor *editor)
{
    ca_ui_begin(editor->window, &(Ca_DivDesc){.style = "zist-root"});
    zist_navigation_mount_rail(editor->navigation);
    if (!ca_split_begin(&(Ca_SplitDesc){
        .direction = CA_HORIZONTAL, .bar_size = 6,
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
    editor->graph_page = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-graph-page"});
    editor->toolbar = ca_div_begin(&(Ca_DivDesc){.style = "zist-toolbar"});
    const char *buttons[] = {"+ Markdown", "+ Agent", "+ Concat"};
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        editor->add_actions[i].editor = editor;
        editor->add_actions[i].type = &types[i];
        ca_btn_begin(&(Ca_BtnDesc){
            .text = buttons[i], .width = i == 0 ? 110 : 83, .height = 27,
            .style = "zist-button zist-add", .on_click = add_node_clicked,
            .click_data = &editor->add_actions[i],
        });
        ca_btn_end();
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-separator"});
    ca_div_end();
    editor->fit_button = ca_btn_begin(&(Ca_BtnDesc){
        .text = "Fit", .width = 46, .height = 27, .style = "zist-button", .disabled = true,
        .on_click = fit_clicked, .click_data = editor,
    });
    ca_btn_end();
    editor->remove_button = ca_btn_begin(&(Ca_BtnDesc){
        .text = "Delete", .width = 66, .height = 27, .style = "zist-button", .disabled = true,
        .on_click = remove_selected, .click_data = editor,
    });
    ca_btn_end();
    editor->preview_button = ca_btn_begin(&(Ca_BtnDesc){
        .text = "Preview flow", .width = 105, .height = 27, .style = "zist-button zist-preview",
        .disabled = true, .on_click = preview_clicked, .click_data = editor,
    });
    ca_btn_end();
    ca_div_end();

    editor->canvas = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-canvas-host"});
    ca_div_end();

    editor->footer = ca_div_begin(&(Ca_DivDesc){.style = "zist-status"});
    editor->count = ca_text(&(Ca_TextDesc){.text = "0 nodes  ·  0 links", .style = "zist-count"});
    editor->progress = ca_progress(&(Ca_ProgressDesc){.width = 92, .height = 5, .bar_color = 0xA2E4C1FF, .hidden = true});
    ca_div_end();
    ca_div_end();
    editor->files = zist_file_workspace_mount(editor->instance, editor->window, editor->graph_page, tabs);
    ca_div_end();
    ca_split_end();
    ca_ui_end();
    return navigation_mounted && editor->files;
}

/** Fit the canvas between the measured toolbar and footer when their bounds change. */
static void resize_canvas(void *context)
{
    Zist_Editor *editor = context;
    if (editor->closing) return;
    ca_signal_get(ca_div_size_signal(editor->graph_page));
    ca_signal_get(ca_div_size_signal(editor->toolbar));
    ca_signal_get(ca_div_size_signal(editor->footer));
    float width = ca_div_get_layout_width(editor->graph_page);
    float height = ca_div_get_layout_height(editor->graph_page);
    float top = ca_div_get_layout_height(editor->toolbar);
    float footer = ca_div_get_layout_height(editor->footer);
    if (width > 0 && height > top + footer && top > 0 && footer > 0) {
        ca_div_set_absolute_rect(editor->canvas, 0, top, width, height - top - footer);
        ca_instance_request_frame_after(editor->instance, 0);
    }
}

/** Close the project picker when its owning editor window closes. */
static void editor_window_closed(const Ca_Event *event, void *context)
{
    Zist_Editor *editor = context;
    if (event->window == editor->window) zist_editor_close(editor);
}

Zist_Editor *zist_editor_open(Ca_Instance *instance, Ca_Window *window, const char *directory)
{
    Zist_Editor *editor = calloc(1, sizeof(*editor));
    if (!editor) return NULL;
    editor->instance = instance;
    editor->window = window;
    zist_workflow_init(&editor->workflow);
    if (!ca_node_graph_init(&editor->graph)) {
        zist_editor_destroy(editor);
        return NULL;
    }
    size_t style_size = sizeof(editor_css) + strlen(zist_file_workspace_css) + strlen(zist_markdown_css);
    char *style = malloc(style_size);
    if (style) {
        snprintf(style, style_size, "%s%s%s", editor_css, zist_file_workspace_css, zist_markdown_css);
        editor->style = ca_css_parse(style);
        free(style);
    }
    if (!editor->style) {
        zist_editor_destroy(editor);
        return NULL;
    }
    editor->navigation = zist_navigation_create(instance, directory, add_document_node, open_workspace_file, editor);
    if (!editor->navigation) {
        zist_editor_destroy(editor);
        return NULL;
    }
    ca_instance_set_stylesheet(instance, editor->style);
    if (!build_shell(editor) || !ca_div_set_builder(editor->canvas, build_canvas, editor)) {
        ca_instance_set_stylesheet(instance, NULL);
        zist_editor_destroy(editor);
        return NULL;
    }
    ca_event_set_handler(instance, CA_EVENT_KEY, editor_key, editor);
    ca_event_set_handler(instance, CA_EVENT_WINDOW_CLOSE, editor_window_closed, editor);
    ca_effect(instance, resize_canvas, editor);
    return editor;
}

void zist_editor_close(Zist_Editor *editor)
{
    if (editor) {
        editor->closing = true;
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
    free(editor->preview_layers);
    ca_node_graph_destroy(&editor->graph);
    zist_workflow_destroy(&editor->workflow);
    zist_navigation_destroy(editor->navigation);
    zist_file_workspace_destroy(editor->files);
    ca_css_destroy(editor->style);
    free(editor);
}
