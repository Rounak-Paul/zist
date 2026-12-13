#include "graph_inspector.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char zist_graph_inspector_css[] =
    ".zist-insp { width: 272px; height: 100%; flex-shrink: 0; overflow: hidden;"
        " background: var(--zist-surface); border-left-width: 1px; border-left-color: var(--zist-line); }"
    ".zist-insp-scroll { width: 100%; flex-grow: 1; flex-basis: 0px; min-height: 0px; overflow-y: auto;"
        " overflow-x: hidden; }"
    ".zist-insp-part { width: 100%; flex-shrink: 0; }"
    ".zist-insp-head { width: 100%; padding: 12px; gap: 10px; align-items: center; flex-shrink: 0;"
        " border-bottom-width: 1px; border-bottom-color: var(--zist-line); }"
    ".zist-insp-glyph { width: 28px; height: 28px; flex-shrink: 0; justify-content: center; align-items: center;"
        " border-radius: 3px; }"
    ".zist-insp-glyph-icon { color: var(--zist-text); font-size: 14px; }"
    ".zist-insp-titles { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; gap: 2px; }"
    ".zist-insp-title { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-text); font-size: 13px; font-weight: bold; }"
    ".zist-insp-subtitle { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-faint); font-size: 10px; letter-spacing: 1px; }"
    ".zist-insp-section { width: 100%; padding: 12px 12px 4px 12px; gap: 8px; flex-shrink: 0; }"
    ".zist-insp-section-title { color: var(--zist-faint); font-size: 10px; font-weight: bold; letter-spacing: 1px; }"
    ".zist-insp-field { width: 100%; gap: 4px; }"
    ".zist-insp-label { color: var(--zist-muted); font-size: 11px; }"
    ".zist-insp-text { width: 100%; color: var(--zist-dim); font-size: 12px; }"
    ".zist-insp-note { width: 100%; color: var(--zist-muted); font-size: 11px; }"
    ".zist-insp-seg { width: 100%; height: 26px; padding: 2px; gap: 2px; align-items: center; border-radius: 3px;"
        " border-width: 1px; border-color: var(--zist-line); background: var(--zist-bg); }"
    ".zist-insp-seg-btn { height: 20px; flex-grow: 1; flex-basis: 0px; min-width: 0px; padding: 0px 6px;"
        " border-width: 0px; border-radius: 2px; background: transparent; color: var(--zist-muted); font-size: 12px;"
        " transition: background-color 120ms ease, color 120ms ease; }"
    ".zist-insp-seg-btn:hover { color: var(--zist-text); }"
    ".zist-insp-seg-btn.active { background: var(--zist-selected); color: var(--zist-accent); }"
    ".zist-insp-row { width: 100%; min-height: 24px; gap: 6px; align-items: center; }"
    ".zist-insp-pin { width: 88px; flex-shrink: 0; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-muted); font-size: 11px; }"
    ".zist-insp-link { height: 24px; flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; padding: 0px 6px; gap: 6px;"
        " align-items: center; justify-content: start; border-width: 0px; border-radius: 3px; background: transparent;"
        " transition: background-color 100ms ease; }"
    ".zist-insp-link:hover { background: var(--zist-hover); }"
    ".zist-insp-link-icon { width: 14px; flex-shrink: 0; color: var(--zist-faint); font-size: 12px; }"
    ".zist-insp-link-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; white-space: nowrap;"
        " text-overflow: ellipsis; color: var(--zist-dim); font-size: 12px; }"
    ".zist-insp-link-kind { flex-shrink: 0; color: var(--zist-faint); font-size: 10px; }"
    ".zist-insp-open { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; padding-left: 6px; white-space: nowrap;"
        " text-overflow: ellipsis; color: var(--zist-faint); font-size: 11px; }"
    ".zist-insp-open.warn { color: var(--zist-warn); }"
    ".zist-insp-state { flex-shrink: 0; padding: 0px 5px; border-radius: 2px; font-size: 10px;"
        " background: var(--zist-raised); color: var(--zist-muted); }"
    ".zist-insp-state.running, .zist-insp-state.done { background: var(--zist-accent-soft); color: var(--zist-accent); }"
    ".zist-insp-state.failed { background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-insp-check { width: 100%; padding: 5px 8px; gap: 6px; align-items: start; border-width: 0px;"
        " border-left-width: 2px; border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-insp-check.ok { border-left-color: var(--zist-accent); background: var(--zist-accent-soft); }"
    ".zist-insp-check-icon { flex-shrink: 0; color: var(--zist-warn); font-size: 12px; }"
    ".zist-insp-check.ok .zist-insp-check-icon { color: var(--zist-accent); }"
    ".zist-insp-check-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; color: var(--zist-dim); font-size: 11px; }"
    ".zist-insp-switch-row { width: 100%; gap: 8px; align-items: center; }"
    ".zist-insp-switch-label { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; color: var(--zist-dim); font-size: 12px; }"
    ".zist-switch { width: 30px; height: 16px; flex-shrink: 0; }"
    ".zist-insp-select { width: 100%; height: 26px; padding: 0px 8px; flex-shrink: 0; border-width: 1px; border-color: var(--zist-line); border-radius: 3px; background: var(--zist-bg); color: var(--zist-text); font-size: 12px; }"
    ".zist-insp-actions { width: 100%; padding: 14px 12px 14px 12px; gap: 6px; flex-shrink: 0; align-items: center; }";

enum { INSPECTOR_TITLE_LIMIT = 63 };

static const Zist_AgentAccess access_choices[] = {ZIST_ACCESS_READ, ZIST_ACCESS_ASK, ZIST_ACCESS_EDIT};
static const char *const access_labels[] = {"Read", "Ask", "Edit"};
static const char *const access_notes[] = {
    "Reads files. Edits and commands are denied.",
    "Asks in the chat before editing files or running commands.",
    "Edits files freely and asks before running commands.",
};
#define ACCESS_COUNT (sizeof(access_choices) / sizeof(access_choices[0]))

/** What choosing an entry of the model dropdown does. */
typedef enum { MODEL_USE, MODEL_CUSTOM, MODEL_RELOAD } ModelAction;

/* The default entry, the listed models, an unlisted current model, Custom, and Reload. */
enum { MODEL_OPTION_LIMIT = 68 };

typedef struct {
    ModelAction action;
    char id[ZIST_MODEL_SIZE];  /* The model MODEL_USE stores; empty for the CLI's default. */
} ModelOption;

/** A node row's click target; storage is reserved per details build so the address stays stable. */
typedef struct {
    Zist_GraphInspector *inspector;
    char key[ZIST_NODE_KEY_SIZE];
} Target;

struct Zist_GraphInspector {
    Zist_Workflow *workflow;
    const Zist_Runner *runner;
    Zist_ModelCatalog *models;
    ModelOption model_options[MODEL_OPTION_LIMIT];
    size_t model_option_count;
    char custom_model[ZIST_NODE_KEY_SIZE];  /* The node whose model is being typed, if any. */
    Zist_InspectorObserver observer;
    void *context;
    Ca_Div *root, *form, *details;
    Ca_Label *title;
    Ca_DynArray selection, targets;
    size_t target_limit;
    char *flow;
    struct Choice { Zist_GraphInspector *inspector; int value; } providers[ZIST_PROVIDER_COUNT],
        access[ACCESS_COUNT];
};

/** Deliver a request to the observer. */
static void emit(Zist_GraphInspector *inspector, Zist_InspectorEventType type, const char *node)
{
    inspector->observer(&(Zist_InspectorEvent){.type = type, .node = node}, inspector->context);
}

/** Return the only selected node, or NULL when zero or several are selected. */
static Zist_WorkflowNode *single_node(Zist_GraphInspector *inspector)
{
    if (inspector->selection.count != 1) return NULL;
    return zist_workflow_find(inspector->workflow, inspector->selection.data);
}

/** Return the glyph that names a node's kind. */
static const char *kind_icon(const Zist_WorkflowNode *node)
{
    switch (node->type->kind) {
    case ZIST_NODE_CHAT: return CA_ICON_NF_COD_COMMENT;
    case ZIST_NODE_DOCUMENT: return CA_ICON_NF_COD_BOOK;
    case ZIST_NODE_SKILL: return CA_ICON_NF_COD_SPARKLE;
    case ZIST_NODE_CONCAT: return CA_ICON_NF_COD_COMBINE;
    case ZIST_NODE_AGENT: return node->agent.provider == ZIST_PROVIDER_CODEX ? CA_ICON_NF_COD_TERMINAL :
                                                                             CA_ICON_NF_COD_SPARKLE;
    default: return CA_ICON_NF_COD_CIRCLE_FILLED;
    }
}

/** Report whether any link leaves the node's output. */
static bool has_output(const Zist_Workflow *workflow, const char *key)
{
    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        if (!strcmp(links[i].from, key)) return true;
    }
    return false;
}

/** Reserve a click target for a node row, or NULL when the build's reserved storage is exhausted. */
static Target *target(Zist_GraphInspector *inspector, const char *key)
{
    if (inspector->targets.count >= inspector->target_limit) return NULL;
    Target entry = {.inspector = inspector};
    snprintf(entry.key, sizeof(entry.key), "%s", key);
    if (!ca_dyn_array_push(&inspector->targets, &entry)) return NULL;
    return ca_dyn_array_back(&inspector->targets);
}

/** Ask for the models of the selected agent's provider, so its dropdown has them. */
static void request_models(Zist_GraphInspector *inspector)
{
    const Zist_WorkflowNode *node = single_node(inspector);
    if (node && node->type->kind == ZIST_NODE_AGENT) zist_model_catalog_request(inspector->models, node->agent.provider);
}

/** Store the model picked from the dropdown, open the field for typing one, or read the list again. */
static void model_selected(Ca_Select *select, void *context)
{
    Zist_GraphInspector *inspector = context;
    Zist_WorkflowNode *node = single_node(inspector);
    int index = ca_select_get(select);
    if (!node || node->type->kind != ZIST_NODE_AGENT || index < 0 || (size_t)index >= inspector->model_option_count) return;
    const ModelOption *option = &inspector->model_options[index];
    inspector->custom_model[0] = '\0';
    if (option->action == MODEL_CUSTOM) {
        snprintf(inspector->custom_model, sizeof(inspector->custom_model), "%s", node->key);
    } else if (option->action == MODEL_RELOAD) {
        zist_model_catalog_reload(inspector->models, node->agent.provider);
    } else if (strcmp(node->agent.model, option->id)) {
        snprintf(node->agent.model, sizeof(node->agent.model), "%s", option->id);
        emit(inspector, ZIST_INSPECTOR_EDITED, node->key);
    }
    ca_div_invalidate(inspector->form);
}

/** Append a dropdown entry and return its index. */
static size_t add_model_option(Zist_GraphInspector *inspector, const char **labels, const char *label,
                               ModelAction action, const char *id)
{
    size_t index = inspector->model_option_count;
    if (index == MODEL_OPTION_LIMIT) return index - 1;
    ModelOption *option = &inspector->model_options[index];
    option->action = action;
    snprintf(option->id, sizeof(option->id), "%s", id ? id : "");
    labels[index] = label;
    ++inspector->model_option_count;
    return index;
}

/** Select the clicked row's node in the graph. */
static void target_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Target *entry = context;
    emit(entry->inspector, ZIST_INSPECTOR_SELECT, entry->key);
}

/** Rename the selected node as its title is typed. */
static void title_changed(Ca_TextInput *input, void *context)
{
    Zist_GraphInspector *inspector = context;
    Zist_WorkflowNode *node = single_node(inspector);
    if (node && zist_workflow_set_title(node, ca_input_text(input))) emit(inspector, ZIST_INSPECTOR_EDITED, node->key);
}

/** Store the selected agent's model as it is typed, without surrounding blanks; empty uses the CLI default. */
static void model_changed(Ca_TextInput *input, void *context)
{
    Zist_GraphInspector *inspector = context;
    Zist_WorkflowNode *node = single_node(inspector);
    if (!node || node->type->kind != ZIST_NODE_AGENT) return;
    const char *text = ca_input_text(input);
    snprintf(node->agent.model, sizeof(node->agent.model), "%s", text + strspn(text, " \t"));
    size_t length = strlen(node->agent.model);
    while (length && strchr(" \t", node->agent.model[length - 1])) node->agent.model[--length] = '\0';
    emit(inspector, ZIST_INSPECTOR_EDITED, node->key);
}

/** Switch the selected agent's provider; the model name belongs to the old provider and is cleared. */
static void provider_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const struct Choice *choice = context;
    Zist_GraphInspector *inspector = choice->inspector;
    Zist_WorkflowNode *node = single_node(inspector);
    if (!node || node->type->kind != ZIST_NODE_AGENT || node->agent.provider == (Zist_AgentProvider)choice->value) return;
    node->agent.provider = (Zist_AgentProvider)choice->value;
    node->agent.model[0] = '\0';
    inspector->custom_model[0] = '\0';
    request_models(inspector);
    ca_div_invalidate(inspector->form);
    emit(inspector, ZIST_INSPECTOR_EDITED, node->key);
}

/** Switch the selected agent's tool access. */
static void access_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const struct Choice *choice = context;
    Zist_GraphInspector *inspector = choice->inspector;
    Zist_WorkflowNode *node = single_node(inspector);
    if (!node || node->type->kind != ZIST_NODE_AGENT || node->agent.access == access_choices[choice->value]) return;
    node->agent.access = access_choices[choice->value];
    ca_div_invalidate(inspector->form);
    emit(inspector, ZIST_INSPECTOR_EDITED, node->key);
}

/** Turn automatic approval of the selected agent's requests on or off. */
static void auto_approve_changed(Ca_Toggle *toggle, void *context)
{
    Zist_GraphInspector *inspector = context;
    Zist_WorkflowNode *node = single_node(inspector);
    if (!node || node->type->kind != ZIST_NODE_AGENT) return;
    bool on = ca_toggle_get(toggle);
    if (node->agent.auto_approve == on) return;
    node->agent.auto_approve = on;
    ca_div_invalidate(inspector->form);
    emit(inspector, ZIST_INSPECTOR_EDITED, node->key);
}

/** Ask the owner to open the selected document node's file. */
static void open_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_GraphInspector *inspector = context;
    Zist_WorkflowNode *node = single_node(inspector);
    if (node && node->source_path) emit(inspector, ZIST_INSPECTOR_OPEN_SOURCE, node->key);
}

/** Ask the owner to delete the selection. */
static void remove_clicked(Ca_Button *button, void *context)
{
    (void)button;
    emit(context, ZIST_INSPECTOR_REMOVE, NULL);
}

/**
 * Draw the panel header and return its title label.
 * @param background Glyph fill as RGBA; 0 uses the raised surface colour.
 */
static Ca_Label *draw_head(const char *icon, uint32_t background, const char *title, const char *subtitle)
{
    ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-head"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-glyph", .background = background ? background : 0x161D20FF});
    ca_text(&(Ca_TextDesc){.text = icon, .style = "zist-insp-glyph-icon"});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-insp-titles"});
    Ca_Label *label = ca_text(&(Ca_TextDesc){.text = title, .style = "zist-insp-title"});
    ca_text(&(Ca_TextDesc){.text = subtitle, .style = "zist-insp-subtitle"});
    ca_div_end();
    ca_div_end();
    return label;
}

/** Open a titled section; close it with ca_div_end(). */
static void begin_section(const char *title)
{
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-insp-section"});
    ca_text(&(Ca_TextDesc){.text = title, .style = "zist-insp-section-title"});
}

/** Open a labelled field; close it with ca_div_end(). */
static void begin_field(const char *label)
{
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-insp-field"});
    ca_text(&(Ca_TextDesc){.text = label, .style = "zist-insp-label"});
}

/** Draw the model dropdown, the field for a typed name, and why the list may be missing. */
static void draw_model_picker(Zist_GraphInspector *inspector, const Zist_WorkflowNode *node)
{
    Zist_AgentProvider provider = node->agent.provider;
    bool codex = provider == ZIST_PROVIDER_CODEX;
    Zist_ModelState state = zist_model_catalog_state(inspector->models, provider);
    size_t count;
    const Zist_ModelInfo *models = zist_model_catalog_list(inspector->models, provider, &count);
    const char *labels[MODEL_OPTION_LIMIT];
    inspector->model_option_count = 0;
    size_t selected = add_model_option(inspector, labels, "CLI default", MODEL_USE, "");
    bool listed = !node->agent.model[0];
    for (size_t i = 0; i < count && inspector->model_option_count + 3 <= MODEL_OPTION_LIMIT; ++i) {
        size_t index = add_model_option(inspector, labels, models[i].name, MODEL_USE, models[i].id);
        if (!strcmp(node->agent.model, models[i].id)) {
            selected = index;
            listed = true;
        }
    }
    if (!listed) selected = add_model_option(inspector, labels, node->agent.model, MODEL_USE, node->agent.model);
    bool typing = !strcmp(inspector->custom_model, node->key);
    size_t custom = add_model_option(inspector, labels, "Custom…", MODEL_CUSTOM, NULL);
    if (typing) selected = custom;
    if (state != ZIST_MODELS_LOADING) add_model_option(inspector, labels, "Reload list", MODEL_RELOAD, NULL);

    ca_reconcile_key(codex ? "models-codex" : "models-claude");
    ca_select(&(Ca_SelectDesc){.options = labels, .option_count = (int)inspector->model_option_count,
        .selected = (int)selected, .style = "zist-insp-select", .on_change = model_selected, .change_data = inspector});
    if (typing) {
        ca_reconcile_key(codex ? "model-codex" : "model-claude");
        ca_input(&(Ca_InputDesc){.text = node->agent.model, .placeholder = "Model name", .height = 26,
            .max_length = ZIST_MODEL_SIZE - 1, .style = "zist-input", .on_change = model_changed, .change_data = inspector});
    }
    if (state == ZIST_MODELS_LOADING) {
        ca_text(&(Ca_TextDesc){.text = codex ? "Reading models from Codex…" : "Reading models from Claude Code…",
                               .wrap = true, .style = "zist-insp-note"});
    } else if (state == ZIST_MODELS_UNAVAILABLE) {
        ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-insp-note",
            .text = codex ? "Codex did not list its models. Sign in and reload, or choose Custom… to type a name."
                          : "Claude Code did not list its models. Sign in and reload, or choose Custom… to type a name."});
    }
}

/** Draw the agent's provider, model, and access controls. */
static void draw_agent_fields(Zist_GraphInspector *inspector, const Zist_WorkflowNode *node)
{
    begin_field("Provider");
    ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-seg"});
    for (int i = 0; i < ZIST_PROVIDER_COUNT; ++i) {
        inspector->providers[i] = (struct Choice){.inspector = inspector, .value = i};
        ca_btn_begin(&(Ca_BtnDesc){.text = zist_agent_provider_name((Zist_AgentProvider)i),
            .style = node->agent.provider == (Zist_AgentProvider)i ? "zist-insp-seg-btn active" : "zist-insp-seg-btn",
            .on_click = provider_clicked, .click_data = &inspector->providers[i]});
        ca_btn_end();
    }
    ca_div_end();
    ca_div_end();

    begin_field("Model");
    draw_model_picker(inspector, node);
    ca_div_end();

    size_t active = 0;
    for (size_t i = 0; i < ACCESS_COUNT; ++i) {
        if (node->agent.access == access_choices[i]) active = i;
    }
    begin_field("Access");
    ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-seg"});
    for (size_t i = 0; i < ACCESS_COUNT; ++i) {
        inspector->access[i] = (struct Choice){.inspector = inspector, .value = (int)i};
        ca_btn_begin(&(Ca_BtnDesc){.text = access_labels[i],
            .style = i == active ? "zist-insp-seg-btn active" : "zist-insp-seg-btn",
            .on_click = access_clicked, .click_data = &inspector->access[i]});
        ca_btn_end();
    }
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = access_notes[active], .wrap = true, .style = "zist-insp-note"});
    ca_div_end();

    bool asks = node->agent.access != ZIST_ACCESS_READ && node->agent.access != ZIST_ACCESS_NONE;
    begin_field("Approvals");
    ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-switch-row"});
    ca_text(&(Ca_TextDesc){.text = "Auto-approve requests", .style = "zist-insp-switch-label"});
    ca_toggle(&(Ca_ToggleDesc){.on = node->agent.auto_approve && asks, .disabled = !asks, .style = "zist-switch",
                               .on_change = auto_approve_changed, .change_data = inspector});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-insp-note",
        .text = !asks ? "Read access never asks, so there is nothing to approve." :
                node->agent.auto_approve ? "Edits and commands run without asking. Review the agent's access first." :
                "Each edit or command waits for Allow or Deny in the chat."});
    ca_div_end();
}

/** Draw the header and editable properties of one node. */
static void draw_node_form(Zist_GraphInspector *inspector, Zist_WorkflowNode *node)
{
    char subtitle[64];
    if (node->type->kind == ZIST_NODE_AGENT) {
        snprintf(subtitle, sizeof(subtitle), "AGENT · %s", zist_agent_provider_name(node->agent.provider));
    } else if (node->source_path) {
        snprintf(subtitle, sizeof(subtitle), "%s · %s", node->type->kind == ZIST_NODE_SKILL ? "SKILL" : "DOCUMENT",
                 node->scope == ZIST_SOURCE_PROJECT ? "PROJECT" : "FLOW");
    } else {
        snprintf(subtitle, sizeof(subtitle), "%s", node->type->name);
    }
    ca_reconcile_key(node->key);
    inspector->title = draw_head(kind_icon(node), node->type->accent, zist_workflow_title(node), subtitle);

    begin_section("PROPERTIES");
    begin_field("Name");
    ca_input(&(Ca_InputDesc){.text = node->title ? node->title : "", .placeholder = node->type->name, .height = 26,
        .max_length = INSPECTOR_TITLE_LIMIT, .style = "zist-input", .on_change = title_changed, .change_data = inspector});
    ca_div_end();
    switch (node->type->kind) {
    case ZIST_NODE_AGENT:
        draw_agent_fields(inspector, node);
        break;
    case ZIST_NODE_CHAT:
        ca_text(&(Ca_TextDesc){.text = "Each chat message enters the workflow here and leaves through Message.",
                               .wrap = true, .style = "zist-insp-note"});
        break;
    case ZIST_NODE_CONCAT:
        ca_text(&(Ca_TextDesc){.text = "Joins Text A and Text B with a blank line between them. "
                               "An empty input is left out.", .wrap = true, .style = "zist-insp-note"});
        break;
    default:
        begin_field(node->scope == ZIST_SOURCE_PROJECT ? "Project file" : "Flow file");
        if (node->source_path) {
            ca_text(&(Ca_TextDesc){.text = node->source_path, .wrap = true, .style = "zist-insp-text"});
            ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-row"});
            ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_GO_TO_FILE "  Open file", .style = "zist-button",
                                       .on_click = open_clicked, .click_data = inspector});
            ca_btn_end();
            ca_div_end();
        } else {
            ca_text(&(Ca_TextDesc){.text = "No file is linked to this node.", .style = "zist-insp-note"});
        }
        ca_div_end();
        break;
    }
    ca_div_end();
}

/** Draw the header and form for the current selection, or the flow's header when nothing is selected. */
static void build_form(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GraphInspector *inspector = context;
    inspector->title = NULL;
    Zist_WorkflowNode *node = single_node(inspector);
    if (node) {
        draw_node_form(inspector, node);
    } else if (inspector->selection.count) {
        char title[48];
        snprintf(title, sizeof(title), "%zu nodes", inspector->selection.count);
        draw_head(CA_ICON_NF_COD_LAYERS, 0, title, "SELECTION");
    } else {
        draw_head(CA_ICON_NF_COD_LAYERS, 0, inspector->flow ? inspector->flow : "Flow", "FLOW");
    }
}

/** Draw a row that selects key when clicked: kind glyph, title, and an optional trailing detail. */
static void draw_node_link(Zist_GraphInspector *inspector, const Zist_WorkflowNode *node, const char *detail)
{
    Target *entry = target(inspector, node->key);
    ca_btn_begin(&(Ca_BtnDesc){.style = "zist-insp-link", .on_click = entry ? target_clicked : NULL, .click_data = entry});
    ca_text(&(Ca_TextDesc){.text = kind_icon(node), .style = "zist-insp-link-icon"});
    ca_text(&(Ca_TextDesc){.text = zist_workflow_title(node), .style = "zist-insp-link-text"});
    if (detail) ca_text(&(Ca_TextDesc){.text = detail, .style = "zist-insp-link-kind"});
    ca_btn_end();
}

/** Draw the node's state in the current or last run, if it took part. */
static void draw_run_state(const Zist_GraphInspector *inspector, const Zist_WorkflowNode *node)
{
    static const struct { const char *label, *style; } states[] = {
        [ZIST_STEP_RUNNING] = {"Running", "zist-insp-state running"},
        [ZIST_STEP_DONE] = {"Done", "zist-insp-state done"},
        [ZIST_STEP_FAILED] = {"Failed", "zist-insp-state failed"},
        [ZIST_STEP_SKIPPED] = {"Skipped", "zist-insp-state"},
    };
    Zist_StepState state = zist_runner_step_state(inspector->runner, node->key);
    if ((size_t)state >= sizeof(states) / sizeof(states[0]) || !states[state].label) return;
    begin_section("LAST RUN");
    ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-row"});
    ca_text(&(Ca_TextDesc){.text = states[state].label, .style = states[state].style});
    ca_div_end();
    ca_div_end();
}

/** Draw where each input comes from and where the output goes; rows select the node at the other end. */
static void draw_connections(Zist_GraphInspector *inspector, const Zist_WorkflowNode *node)
{
    Zist_Workflow *workflow = inspector->workflow;
    if (node->type->input_count) {
        begin_section("INPUTS");
        for (size_t i = 0; i < node->type->input_count; ++i) {
            ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-row"});
            ca_text(&(Ca_TextDesc){.text = node->type->inputs[i], .style = "zist-insp-pin"});
            const Zist_WorkflowLink *link = zist_workflow_input(workflow, node->key, (int)i);
            const Zist_WorkflowNode *source = link ? zist_workflow_find(workflow, link->from) : NULL;
            if (source) {
                draw_node_link(inspector, source, NULL);
            } else {
                bool required = node->type->kind == ZIST_NODE_AGENT && i == ZIST_AGENT_PROMPT;
                ca_text(&(Ca_TextDesc){.text = required ? "Not connected · skipped" : "Not connected",
                                       .style = required ? "zist-insp-open warn" : "zist-insp-open"});
            }
            ca_div_end();
        }
        ca_div_end();
    }
    if (!node->type->output) return;
    begin_section("OUTPUT");
    const Zist_WorkflowLink *links = workflow->links.data;
    bool connected = false;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        if (strcmp(links[i].from, node->key)) continue;
        const Zist_WorkflowNode *destination = zist_workflow_find(workflow, links[i].to);
        if (!destination || links[i].input < 0 || (size_t)links[i].input >= destination->type->input_count) continue;
        connected = true;
        ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-row"});
        ca_text(&(Ca_TextDesc){.text = node->type->output, .style = "zist-insp-pin"});
        draw_node_link(inspector, destination, destination->type->inputs[links[i].input]);
        ca_div_end();
    }
    if (!connected) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-row"});
        ca_text(&(Ca_TextDesc){.text = node->type->output, .style = "zist-insp-pin"});
        ca_text(&(Ca_TextDesc){.text = "Not connected", .style = "zist-insp-open"});
        ca_div_end();
    }
    ca_div_end();
}

/** Draw one overview check as a warning, or as a pass when ok. */
static void draw_check(const char *text, bool ok)
{
    ca_div_begin(&(Ca_DivDesc){.style = ok ? "zist-insp-check ok" : "zist-insp-check"});
    ca_text(&(Ca_TextDesc){.text = ok ? CA_ICON_NF_COD_PASS_FILLED : CA_ICON_NF_COD_WARNING,
                           .style = "zist-insp-check-icon"});
    ca_text(&(Ca_TextDesc){.text = text, .wrap = true, .style = "zist-insp-check-text"});
    ca_div_end();
}

/** Draw the checks that decide whether a chat message can run through the flow. */
static void draw_checks(const Zist_Workflow *workflow)
{
    begin_section("CHECKS");
    size_t issues = 0, agents = 0;
    const Zist_WorkflowNode *chat = zist_workflow_chat(workflow);
    if (!chat) {
        draw_check("Add a Chat node. Messages enter the workflow there.", false);
        ++issues;
    } else if (!has_output(workflow, chat->key)) {
        draw_check("Connect the Chat node's Message to an agent's Prompt.", false);
        ++issues;
    }
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    char text[128];
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        const Zist_WorkflowNode *node = &nodes[i];
        if (node->type->kind == ZIST_NODE_AGENT) {
            ++agents;
            if (zist_workflow_input(workflow, node->key, ZIST_AGENT_PROMPT)) continue;
            snprintf(text, sizeof(text), "%s has no Prompt, so it is skipped.", zist_workflow_title(node));
        } else if (node->type->kind != ZIST_NODE_CHAT && !has_output(workflow, node->key)) {
            snprintf(text, sizeof(text), "%s is not connected to anything.", zist_workflow_title(node));
        } else {
            continue;
        }
        draw_check(text, false);
        ++issues;
    }
    if (!agents) {
        draw_check("Add an Agent to answer messages.", false);
        ++issues;
    }
    if (!issues) draw_check("Ready. Messages run through every agent.", true);
    ca_div_end();
}

/** Draw the flow overview: totals, checks, and every node as a selectable row. */
static void draw_overview(Zist_GraphInspector *inspector)
{
    const Zist_Workflow *workflow = inspector->workflow;
    begin_section("SUMMARY");
    char summary[96];
    snprintf(summary, sizeof(summary), "%zu %s  ·  %zu %s", workflow->nodes.count,
             workflow->nodes.count == 1 ? "node" : "nodes", workflow->links.count,
             workflow->links.count == 1 ? "link" : "links");
    ca_text(&(Ca_TextDesc){.text = summary, .style = "zist-insp-text"});
    ca_text(&(Ca_TextDesc){.text = "Select a node to edit it. Drag from an output pin to an input pin to connect "
                           "two nodes.", .wrap = true, .style = "zist-insp-note"});
    ca_div_end();
    draw_checks(workflow);
    if (!workflow->nodes.count) return;
    begin_section("NODES");
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) draw_node_link(inspector, &nodes[i], nodes[i].type->name);
    ca_div_end();
}

/** Draw the delete action for the current selection. */
static void draw_remove(Zist_GraphInspector *inspector, size_t count)
{
    char label[48];
    if (count == 1) snprintf(label, sizeof(label), CA_ICON_NF_COD_TRASH "  Delete node");
    else snprintf(label, sizeof(label), CA_ICON_NF_COD_TRASH "  Delete %zu nodes", count);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-insp-actions"});
    ca_btn_begin(&(Ca_BtnDesc){.text = label, .style = "zist-button danger", .on_click = remove_clicked,
                               .click_data = inspector});
    ca_btn_end();
    ca_div_end();
}

/** Draw the parts that follow the model and run states: connections, selection rows, or the overview. */
static void build_details(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GraphInspector *inspector = context;
    const Zist_Workflow *workflow = inspector->workflow;
    ca_dyn_array_clear(&inspector->targets);
    size_t needed = workflow->nodes.count + workflow->links.count + 1;
    inspector->target_limit = ca_dyn_array_reserve(&inspector->targets, needed) ? needed : 0;
    Zist_WorkflowNode *node = single_node(inspector);
    if (node) {
        draw_run_state(inspector, node);
        draw_connections(inspector, node);
        draw_remove(inspector, 1);
    } else if (inspector->selection.count) {
        begin_section("SELECTED");
        const char (*keys)[ZIST_NODE_KEY_SIZE] = inspector->selection.data;
        for (size_t i = 0; i < inspector->selection.count; ++i) {
            const Zist_WorkflowNode *selected = zist_workflow_find(inspector->workflow, keys[i]);
            if (selected) draw_node_link(inspector, selected, selected->type->name);
        }
        ca_div_end();
        draw_remove(inspector, inspector->selection.count);
    } else {
        draw_overview(inspector);
    }
}

void zist_graph_inspector_models_changed(Zist_GraphInspector *inspector, Zist_AgentProvider provider)
{
    const Zist_WorkflowNode *node = single_node(inspector);
    if (node && node->type->kind == ZIST_NODE_AGENT && node->agent.provider == provider) {
        ca_div_invalidate(inspector->form);
    }
}

Zist_GraphInspector *zist_graph_inspector_mount(Zist_Workflow *workflow, const Zist_Runner *runner,
                                                Zist_ModelCatalog *models, Zist_InspectorObserver observer,
                                                void *context)
{
    Zist_GraphInspector *inspector = calloc(1, sizeof(*inspector));
    if (!inspector) return NULL;
    *inspector = (Zist_GraphInspector){.workflow = workflow, .runner = runner, .models = models, .observer = observer,
                                       .context = context};
    ca_dyn_array_init(&inspector->selection, ZIST_NODE_KEY_SIZE);
    ca_dyn_array_init(&inspector->targets, sizeof(Target));
    inspector->root = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-insp"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-insp-scroll zist-scroll"});
    inspector->form = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-insp-part"});
    ca_div_end();
    inspector->details = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-insp-part"});
    ca_div_end();
    ca_div_end();
    ca_div_end();
    if (!inspector->root || !inspector->form || !inspector->details ||
        !ca_div_set_builder(inspector->form, build_form, inspector) ||
        !ca_div_set_builder(inspector->details, build_details, inspector)) {
        zist_graph_inspector_destroy(inspector);
        return NULL;
    }
    return inspector;
}

Ca_Div *zist_graph_inspector_div(const Zist_GraphInspector *inspector)
{
    return inspector->root;
}

void zist_graph_inspector_select(Zist_GraphInspector *inspector, const char *const *keys, size_t count)
{
    ca_dyn_array_clear(&inspector->selection);
    for (size_t i = 0; i < count; ++i) {
        if (!keys[i] || !zist_workflow_find(inspector->workflow, keys[i])) continue;
        char key[ZIST_NODE_KEY_SIZE];
        snprintf(key, sizeof(key), "%s", keys[i]);
        if (!ca_dyn_array_push(&inspector->selection, key)) break;
    }
    ca_div_invalidate(inspector->form);
    ca_div_invalidate(inspector->details);
    inspector->custom_model[0] = '\0';
    request_models(inspector);
}

void zist_graph_inspector_set_flow(Zist_GraphInspector *inspector, const char *name)
{
    size_t size = name ? strlen(name) + 1 : 0;
    char *copy = size ? malloc(size) : NULL;
    if (size && !copy) return;
    if (copy) memcpy(copy, name, size);
    free(inspector->flow);
    inspector->flow = copy;
    if (!inspector->selection.count) ca_div_invalidate(inspector->form);
}

void zist_graph_inspector_refresh(Zist_GraphInspector *inspector)
{
    char (*keys)[ZIST_NODE_KEY_SIZE] = inspector->selection.data;
    size_t before = inspector->selection.count;
    for (size_t i = inspector->selection.count; i-- > 0;) {
        if (!zist_workflow_find(inspector->workflow, keys[i])) ca_dyn_array_erase(&inspector->selection, i, 1);
    }
    if (inspector->selection.count != before) {
        ca_div_invalidate(inspector->form);
    } else {
        Zist_WorkflowNode *node = single_node(inspector);
        if (node && inspector->title) ca_set_text(inspector->title, zist_workflow_title(node));
    }
    ca_div_invalidate(inspector->details);
}

void zist_graph_inspector_destroy(Zist_GraphInspector *inspector)
{
    if (!inspector) return;
    ca_dyn_array_destroy(&inspector->selection);
    ca_dyn_array_destroy(&inspector->targets);
    free(inspector->flow);
    free(inspector);
}
