#include "chat.h"
#include "markdown.h"
#include "theme.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char zist_chat_css[] =
    ".zist-chat { width: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px;"
        " overflow: hidden; background: var(--zist-bg); }"
    ".zist-chat-log { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; padding: 24px 20px 16px 20px; align-items: center; overflow-y: auto; overflow-x: hidden; }"
    ".zist-chat-column { width: 100%; max-width: 760px; gap: 24px; flex-shrink: 0; }"
    ".zist-chat-turn { width: 100%; gap: 16px; }"
    ".zist-chat-user-row { width: 100%; padding-left: 72px; justify-content: flex-end; }"
    ".zist-chat-user { min-width: 0px; flex-shrink: 1; padding: 8px 12px; border-radius: 0px; border-width: 0px; border-right-width: 2px; border-right-color: var(--zist-accent); background: var(--zist-raised); }"
    ".zist-chat-user-text { min-width: 0px; flex-shrink: 1; color: var(--zist-text); font-size: 14px; }"
    ".zist-chat-block { width: 100%; gap: 8px; }"
    ".zist-chat-head { width: 100%; height: 22px; gap: 8px; align-items: center; }"
    ".zist-chat-avatar { width: 20px; height: 20px; flex-shrink: 0; justify-content: center; align-items: center; border-radius: 3px; background: var(--zist-claude-soft); }"
    ".zist-chat-avatar.codex { background: var(--zist-codex-soft); }"
    ".zist-chat-avatar-icon { color: var(--zist-claude); font-size: 12px; }"
    ".zist-chat-avatar-icon.codex { color: var(--zist-codex); }"
    ".zist-chat-title { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 12px; font-weight: bold; }"
    ".zist-chat-provider { flex-shrink: 0; color: var(--zist-muted); font-size: 10px; letter-spacing: 1px; }"
    ".zist-chat-state { flex-shrink: 0; padding: 0px 5px; border-radius: 2px; font-size: 10px; background: var(--zist-accent-soft); color: var(--zist-accent); }"
    ".zist-chat-state.failed { background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-chat-usage { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; padding-left: 8px; color: var(--zist-faint); font-size: 10px; text-align: right; }"
    ".zist-chat-body { width: 100%; padding-left: 28px; gap: 8px; }"
    ".zist-chat-muted { color: var(--zist-muted); font-size: 13px; }"
    ".zist-chat-activity { width: 100%; padding: 4px 10px; gap: 8px; align-items: start; border-width: 0px; border-left-width: 2px; border-left-color: var(--zist-accent-soft); background: var(--zist-surface); }"
    ".zist-chat-activity-icon { flex-shrink: 0; color: var(--zist-accent); font-size: 12px; }"
    ".zist-chat-activity-text { flex-grow: 1; min-width: 0px; flex-shrink: 1; color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-callout { width: 100%; padding: 6px 10px; gap: 8px; align-items: start; border-width: 0px; border-left-width: 2px; border-left-color: var(--zist-danger); background: var(--zist-danger-soft); }"
    ".zist-chat-callout-icon { flex-shrink: 0; color: var(--zist-danger); font-size: 13px; }"
    ".zist-chat-callout-text { flex-grow: 1; min-width: 0px; flex-shrink: 1; color: #f0b7bd; font-size: 12px; }"
    ".zist-chat-notice { width: 100%; gap: 8px; align-items: start; }"
    ".zist-chat-notice-icon { width: 20px; flex-shrink: 0; color: var(--zist-faint); font-size: 12px; }"
    ".zist-chat-notice-text { flex-grow: 1; min-width: 0px; flex-shrink: 1; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-approval { width: 100%; padding: 10px 12px; gap: 8px; border-radius: 0px; border-width: 0px; border-left-width: 2px; border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-chat-approval-title { color: var(--zist-warn); font-size: 12px; font-weight: bold; }"
    ".zist-chat-approval-detail { width: 100%; padding: 6px 10px; border-radius: 3px; background: var(--zist-bg); color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-row { gap: 6px; align-items: center; }"
    ".zist-chat-empty { width: 100%; max-width: 760px; padding-top: 10vh; gap: 10px; flex-shrink: 0; }"
    ".zist-chat-mark { width: 34px; height: 34px; margin-bottom: 4px; justify-content: center; align-items: center; border-radius: 4px; border-width: 1px; border-color: #2c4a3e; background: var(--zist-accent-soft); }"
    ".zist-chat-mark-icon { color: var(--zist-accent); font-size: 17px; }"
    ".zist-chat-empty-title { color: var(--zist-text); font-size: 18px; font-weight: bold; }"
    ".zist-chat-empty-text { color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-pipeline { width: 100%; padding: 8px 10px; gap: 8px; align-items: center; border-radius: 3px; border-width: 1px; border-color: var(--zist-line); background: var(--zist-surface); }"
    ".zist-chat-pipeline-label { flex-shrink: 0; color: var(--zist-faint); font-size: 10px; letter-spacing: 1px; }"
    ".zist-chat-pipeline-flow { min-width: 0px; flex-shrink: 1; max-width: 280px; white-space: nowrap;"
        " text-overflow: ellipsis; color: var(--zist-accent); font-size: 12px; font-weight: bold; }"
    ".zist-chat-pipeline-agents { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap;"
        " text-overflow: ellipsis; color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-hints { width: 100%; padding-top: 2px; gap: 16px; flex-wrap: wrap; align-items: center; }"
    ".zist-chat-hint { gap: 6px; align-items: center; }"
    ".zist-kbd { padding: 1px 5px; border-radius: 2px; border-width: 1px; border-color: var(--zist-edge); background: var(--zist-surface); color: var(--zist-dim); font-size: 10px; }"
    ".zist-chat-hint-text { color: var(--zist-faint); font-size: 10px; }"
    ".zist-chat-composer { width: 100%; flex-shrink: 0; padding: 4px 20px 14px 20px; align-items: center; }"
    ".zist-chat-box { width: 100%; max-width: 760px; padding: 10px 8px 8px 12px; gap: 6px; border-radius: 4px; border-width: 1px; border-color: var(--zist-edge); background: var(--zist-surface); }"
    ".zist-chat-input { width: 100%; height: 52px; padding: 0px; border-width: 0px; border-radius: 0px; background: transparent; color: var(--zist-text); font-size: 13px; }"
    ".zist-chat-bar { width: 100%; gap: 4px; align-items: center; }"
    ".zist-chat-chip { height: 22px; max-width: 280px; min-width: 0px; padding: 0px 7px; gap: 6px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; border-width: 0px; border-radius: 2px; background: var(--zist-accent-soft); color: var(--zist-accent); font-size: 11px; transition: background-color 120ms ease; }"
    ".zist-chat-chip:hover { background: var(--zist-accent-hover); }"
    ".zist-chat-flow { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; padding: 0px 6px; color: var(--zist-muted); font-size: 10px; letter-spacing: 1px; }"
    ".zist-chat-flow.error { color: var(--zist-warn); }";

#define CHAT_LOG_ID "zist-chat-log"
enum { APPROVAL_DETAIL_LIMIT = 600, FLOW_SUMMARY_LIMIT = 512 };

typedef enum { ITEM_AGENT, ITEM_NOTICE } ItemKind;
typedef enum { APPROVAL_PENDING, APPROVAL_ALLOWED, APPROVAL_DENIED } ApprovalState;

typedef struct Item Item;

typedef struct {
    Item *item;
    char *id, *tool, *detail;
    ApprovalState state;
    bool allow;
} Approval;

/** One agent's output, or a notice, within a turn. */
struct Item {
    Zist_Chat *chat;
    ItemKind kind;
    char key[ZIST_NODE_KEY_SIZE];
    char *title, *text, *activity, *error;
    size_t length, capacity;
    Zist_AgentProvider provider;
    Zist_StepState state;
    Zist_AgentUsage usage;
    Ca_DynArray approvals;
    Ca_Div *div;
    Zist_Markdown markdown;
};

typedef struct {
    char *message;
    Ca_DynArray items;
} Turn;

struct Zist_Chat {
    Ca_Window *window;
    Zist_Runner *runner;
    const Zist_Workflow *workflow;
    Zist_ChatCallbacks callbacks;
    char *flow_name;
    Ca_Button *flow_chip;
    Ca_Div *page, *log;
    Ca_TextInput *input;
    Ca_Label *flow;
    Ca_Button *send, *reset;
    Ca_DynArray turns;
    const char *status;
    bool follow, send_requested;
    float followed_y;
};

/** Copy a nullable string. */
static char *copy_text(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Copy at most limit bytes of text, ending on a UTF-8 boundary. */
static char *copy_prefix(const char *text, size_t limit)
{
    if (!text) return NULL;
    size_t length = strlen(text);
    if (length > limit) {
        length = limit;
        while (length && ((unsigned char)text[length] & 0xC0) == 0x80) --length;
    }
    char *copy = malloc(length + 4);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    strcpy(copy + length, strlen(text) > length ? "…" : "");
    return copy;
}

/** Release an item and its approvals. */
static void free_item(Item *item)
{
    Approval *approvals = item->approvals.data;
    for (size_t i = 0; i < item->approvals.count; ++i) {
        free(approvals[i].id);
        free(approvals[i].tool);
        free(approvals[i].detail);
    }
    ca_dyn_array_destroy(&item->approvals);
    zist_markdown_clear(&item->markdown);
    free(item->title);
    free(item->text);
    free(item->activity);
    free(item->error);
    free(item);
}

/** Release every turn of the transcript. */
static void free_turns(Zist_Chat *chat)
{
    Turn **turns = chat->turns.data;
    for (size_t i = 0; i < chat->turns.count; ++i) {
        Item **items = turns[i]->items.data;
        for (size_t j = 0; j < turns[i]->items.count; ++j) free_item(items[j]);
        ca_dyn_array_destroy(&turns[i]->items);
        free(turns[i]->message);
        free(turns[i]);
    }
    ca_dyn_array_clear(&chat->turns);
}

/** Return the newest turn, or NULL. */
static Turn *current_turn(const Zist_Chat *chat)
{
    return chat->turns.count ? ((Turn **)chat->turns.data)[chat->turns.count - 1] : NULL;
}

/** Find the newest turn's agent item for a node. */
static Item *find_item(const Zist_Chat *chat, const char *key)
{
    Turn *turn = current_turn(chat);
    if (!turn || !key) return NULL;
    Item **items = turn->items.data;
    for (size_t i = turn->items.count; i > 0; --i) {
        if (items[i - 1]->kind == ITEM_AGENT && !strcmp(items[i - 1]->key, key)) return items[i - 1];
    }
    return NULL;
}

/** Append an item to the newest turn. */
static Item *add_item(Zist_Chat *chat, ItemKind kind, const Zist_RunEvent *event)
{
    Turn *turn = current_turn(chat);
    Item *item = turn ? calloc(1, sizeof(*item)) : NULL;
    if (!item) return NULL;
    *item = (Item){.chat = chat, .kind = kind, .provider = event->provider, .state = ZIST_STEP_RUNNING,
                   .markdown = {.open = chat->callbacks.open_link, .context = chat->callbacks.context}};
    ca_dyn_array_init(&item->approvals, sizeof(Approval));
    snprintf(item->key, sizeof(item->key), "%s", event->node ? event->node : "");
    item->title = copy_text(event->title ? event->title : "Workflow");
    if (kind == ITEM_NOTICE) item->text = copy_text(event->text);
    if (!item->title || (kind == ITEM_NOTICE && !item->text) || !ca_dyn_array_push(&turn->items, &item)) {
        free_item(item);
        return NULL;
    }
    ca_div_invalidate(chat->log);
    return item;
}

/** Append streamed text to an item. */
static bool append_text(Item *item, const char *text)
{
    size_t length = strlen(text);
    if (item->length + length + 1 > item->capacity) {
        size_t capacity = item->capacity ? item->capacity : 512;
        while (capacity < item->length + length + 1) capacity *= 2;
        char *data = realloc(item->text, capacity);
        if (!data) return false;
        item->text = data;
        item->capacity = capacity;
    }
    memcpy(item->text + item->length, text, length + 1);
    item->length += length;
    return true;
}

/** Redraw one item without rebuilding the transcript. */
static void refresh_item(Item *item)
{
    if (item->div) ca_div_invalidate(item->div);
}

/** Show Send or Stop and enable New chat when idle. */
static void update_composer(Zist_Chat *chat)
{
    bool busy = zist_runner_busy(chat->runner);
    ca_set_text(chat->send, busy ? CA_ICON_NF_COD_DEBUG_STOP "  Stop" : CA_ICON_NF_COD_SEND "  Send");
    ca_set_style(chat->send, busy ? "zist-button danger" : "zist-button primary");
    zist_button_set_enabled(chat->reset, "zist-button icon", !busy && chat->turns.count);
}

/** Answer an approval request from its inline buttons. */
static void approval_clicked(Approval *approval)
{
    Item *item = approval->item;
    if (approval->state != APPROVAL_PENDING) return;
    if (zist_runner_approve(item->chat->runner, item->key, approval->id, approval->allow)) {
        approval->state = approval->allow ? APPROVAL_ALLOWED : APPROVAL_DENIED;
    } else {
        free(item->error);
        item->error = copy_text("The approval could not be delivered.");
    }
    refresh_item(item);
}

/** Allow a pending request. */
static void allow_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Approval *approval = context;
    approval->allow = true;
    approval_clicked(approval);
}

/** Deny a pending request. */
static void deny_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Approval *approval = context;
    approval->allow = false;
    approval_clicked(approval);
}

/** Format token usage for an item header. */
static void format_usage(const Zist_AgentUsage *usage, char *out, size_t size)
{
    out[0] = '\0';
    if (!usage->input && !usage->output) return;
    char input[32], output[32];
    snprintf(input, sizeof(input), usage->input >= 1000 ? "%.1fk" : "%.0f",
             usage->input >= 1000 ? (double)usage->input / 1000.0 : (double)usage->input);
    snprintf(output, sizeof(output), usage->output >= 1000 ? "%.1fk" : "%.0f",
             usage->output >= 1000 ? (double)usage->output / 1000.0 : (double)usage->output);
    int length = snprintf(out, size, "%s in · %s out", input, output);
    if (usage->has_cost && length > 0 && (size_t)length < size)
        snprintf(out + length, size - (size_t)length, " · $%.3f", usage->estimated_cost_usd);
}

/** Draw an agent's header, reply, activity, approvals, and outcome. */
static void build_item(Ca_Div *div, void *context)
{
    (void)div;
    Item *item = context;
    zist_markdown_clear(&item->markdown);
    if (item->kind == ITEM_NOTICE) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-notice"});
        ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_INFO, .style = "zist-chat-notice-icon"});
        ca_text(&(Ca_TextDesc){.text = item->text, .wrap = true, .style = "zist-chat-notice-text"});
        ca_div_end();
        return;
    }
    bool running = item->state == ZIST_STEP_RUNNING;
    bool failed = item->state == ZIST_STEP_FAILED;
    bool codex = item->provider == ZIST_PROVIDER_CODEX;
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-head"});
    ca_div_begin(&(Ca_DivDesc){.style = codex ? "zist-chat-avatar codex" : "zist-chat-avatar"});
    ca_text(&(Ca_TextDesc){.text = codex ? CA_ICON_NF_COD_TERMINAL : CA_ICON_NF_COD_SPARKLE,
                           .style = codex ? "zist-chat-avatar-icon codex" : "zist-chat-avatar-icon"});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = item->title, .style = "zist-chat-title"});
    ca_text(&(Ca_TextDesc){.text = zist_agent_provider_name(item->provider), .style = "zist-chat-provider"});
    if (running) ca_text(&(Ca_TextDesc){.text = "Working", .style = "zist-chat-state"});
    else if (failed) ca_text(&(Ca_TextDesc){.text = "Failed", .style = "zist-chat-state failed"});
    char usage[96];
    format_usage(&item->usage, usage, sizeof(usage));
    ca_text(&(Ca_TextDesc){.text = usage, .style = "zist-chat-usage"});
    ca_div_end();

    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-body"});
    if (item->length) zist_markdown_draw(&item->markdown, item->text);
    else if (running) ca_text(&(Ca_TextDesc){.text = "Thinking…", .style = "zist-chat-muted"});
    if (running && item->activity) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-activity"});
        ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_TOOLS, .style = "zist-chat-activity-icon"});
        ca_text(&(Ca_TextDesc){.text = item->activity, .wrap = true, .style = "zist-chat-activity-text"});
        ca_div_end();
    }

    Approval *approvals = item->approvals.data;
    for (size_t i = 0; i < item->approvals.count; ++i) {
        Approval *approval = &approvals[i];
        ca_reconcile_key(approval->id);
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-approval"});
        char title[160];
        snprintf(title, sizeof(title), approval->state == APPROVAL_PENDING ? "Allow %s?" :
                 approval->state == APPROVAL_ALLOWED ? "Allowed %s" : "Denied %s",
                 approval->tool ? approval->tool : "this action");
        ca_text(&(Ca_TextDesc){.text = title, .wrap = true, .style = "zist-chat-approval-title"});
        if (approval->detail) ca_text(&(Ca_TextDesc){.text = approval->detail, .wrap = true, .style = "zist-chat-approval-detail"});
        if (approval->state == APPROVAL_PENDING && running) {
            ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-row"});
            ca_btn_begin(&(Ca_BtnDesc){.text = "Allow", .style = "zist-button primary",
                                       .on_click = allow_clicked, .click_data = approval});
            ca_btn_end();
            ca_btn_begin(&(Ca_BtnDesc){.text = "Deny", .style = "zist-button",
                                       .on_click = deny_clicked, .click_data = approval});
            ca_btn_end();
            ca_div_end();
        }
        ca_div_end();
    }
    if (item->error) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-callout"});
        ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_ERROR, .style = "zist-chat-callout-icon"});
        ca_text(&(Ca_TextDesc){.text = item->error, .wrap = true, .style = "zist-chat-callout-text"});
        ca_div_end();
    }
    ca_div_end();
}

/** Summarize the workflow's agents for the composer, or explain what is missing. */
static void update_flow(Zist_Chat *chat)
{
    char summary[FLOW_SUMMARY_LIMIT];
    size_t agents = zist_workflow_describe(chat->workflow, summary, sizeof(summary));
    const char *text = chat->status ? chat->status : agents ? summary :
                       "Add an Agent node in the Graph tab to start chatting.";
    ca_set_text(chat->flow, text);
    ca_set_style(chat->flow, chat->status ? "zist-chat-flow error" : "zist-chat-flow");
}

#ifdef __APPLE__
#define CHAT_KEY(key) "⌘" key
#else
#define CHAT_KEY(key) "Ctrl+" key
#endif

/** Draw a keyboard shortcut hint for the empty state. */
static void draw_hint(const char *keys, const char *text)
{
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-hint"});
    ca_text(&(Ca_TextDesc){.text = keys, .style = "zist-kbd"});
    ca_text(&(Ca_TextDesc){.text = text, .style = "zist-chat-hint-text"});
    ca_div_end();
}

/** Draw the welcome screen: what a message does, the active flow's agents, and the key shortcuts. */
static void draw_empty_state(Zist_Chat *chat)
{
    char agents[FLOW_SUMMARY_LIMIT];
    bool has_agents = zist_workflow_describe(chat->workflow, agents, sizeof(agents)) > 0;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-empty"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-mark"});
    ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_COMMENT_DISCUSSION, .style = "zist-chat-mark-icon"});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = "What are we building?", .style = "zist-chat-empty-title"});
    ca_text(&(Ca_TextDesc){.text = "Each message runs through the active flow. Every agent keeps its own session, "
                           "so follow-ups continue the same conversation.", .wrap = true, .style = "zist-chat-empty-text"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-pipeline"});
    ca_text(&(Ca_TextDesc){.text = "FLOW", .style = "zist-chat-pipeline-label"});
    ca_text(&(Ca_TextDesc){.text = chat->flow_name ? chat->flow_name : "Active flow", .style = "zist-chat-pipeline-flow"});
    ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_ARROW_RIGHT, .style = "zist-chat-pipeline-label"});
    ca_text(&(Ca_TextDesc){.text = has_agents ? agents : "No agents yet. Add one in the Graph tab.",
                           .style = "zist-chat-pipeline-agents"});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-hints"});
    draw_hint(CHAT_KEY("↩"), "Send");
    draw_hint(CHAT_KEY("K"), "Switch flow");
    draw_hint(CHAT_KEY("2"), "Edit graph");
    ca_div_end();
    ca_div_end();
}

/** Draw the transcript, or the empty state before the first message. */
static void build_log(Ca_Div *div, void *context)
{
    (void)div;
    Zist_Chat *chat = context;
    if (!chat->turns.count) {
        draw_empty_state(chat);
        return;
    }
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-column"});
    Turn **turns = chat->turns.data;
    for (size_t i = 0; i < chat->turns.count; ++i) {
        Turn *turn = turns[i];
        char key[32];
        snprintf(key, sizeof(key), "turn-%zu", i);
        ca_reconcile_key(key);
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-turn"});
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-user-row"});
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-user"});
        ca_text(&(Ca_TextDesc){.text = turn->message, .wrap = true, .style = "zist-chat-user-text"});
        ca_div_end();
        ca_div_end();
        Item **items = turn->items.data;
        for (size_t j = 0; j < turn->items.count; ++j) {
            snprintf(key, sizeof(key), "item-%zu-%zu", i, j);
            ca_reconcile_key(key);
            items[j]->div = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-block"});
            ca_div_end();
            if (items[j]->div) ca_div_set_builder(items[j]->div, build_item, items[j]);
        }
        ca_div_end();
    }
    ca_div_end();
}

/** Translate runner events into transcript changes. */
static void transcript_event(const Zist_RunEvent *event, void *context)
{
    Zist_Chat *chat = context;
    Item *item = event->node ? find_item(chat, event->node) : NULL;
    switch (event->type) {
    case ZIST_RUN_STARTED: {
        Turn *turn = calloc(1, sizeof(*turn));
        if (turn) {
            ca_dyn_array_init(&turn->items, sizeof(Item *));
            turn->message = copy_text(event->text);
            if (!turn->message || !ca_dyn_array_push(&chat->turns, &turn)) {
                free(turn->message);
                free(turn);
            }
        }
        chat->follow = true;
        chat->followed_y = -1.0f;
        ca_div_invalidate(chat->log);
        update_composer(chat);
        break;
    }
    case ZIST_RUN_STEP_STARTED:
        if (!item) add_item(chat, ITEM_AGENT, event);
        break;
    case ZIST_RUN_STEP_TEXT:
        if (item && append_text(item, event->text)) refresh_item(item);
        break;
    case ZIST_RUN_STEP_ACTIVITY:
        if (!item) break;
        free(item->activity);
        item->activity = NULL;
        if (!event->success && event->text) {
            char line[256];
            snprintf(line, sizeof(line), "%s%s%s", event->text, event->detail ? ": " : "",
                     event->detail ? event->detail : "");
            item->activity = copy_prefix(line, 200);
        }
        refresh_item(item);
        break;
    case ZIST_RUN_STEP_APPROVAL: {
        if (!item) break;
        Approval approval = {.item = item, .id = copy_text(event->id), .tool = copy_text(event->text),
                             .detail = copy_prefix(event->detail, APPROVAL_DETAIL_LIMIT)};
        if (!approval.id || !ca_dyn_array_push(&item->approvals, &approval)) {
            free(approval.id);
            free(approval.tool);
            free(approval.detail);
            zist_runner_approve(chat->runner, item->key, event->id, false);
            break;
        }
        Approval *approvals = item->approvals.data;
        for (size_t i = 0; i < item->approvals.count; ++i) approvals[i].item = item;
        refresh_item(item);
        break;
    }
    case ZIST_RUN_STEP_FINISHED:
        if (!item) break;
        item->state = event->success ? ZIST_STEP_DONE : ZIST_STEP_FAILED;
        item->usage = event->usage;
        free(item->error);
        item->error = event->success ? NULL : copy_text(event->text ? event->text : "The agent did not finish.");
        refresh_item(item);
        break;
    case ZIST_RUN_NOTICE:
        add_item(chat, ITEM_NOTICE, event);
        break;
    case ZIST_RUN_FINISHED:
        update_composer(chat);
        break;
    default:
        break;
    }
}

/** Send or stop from the composer's primary button. */
static void send_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    if (zist_runner_busy(chat->runner)) zist_chat_stop(chat);
    else zist_chat_send(chat);
}

/** Start a new conversation from the composer. */
static void reset_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    if (zist_runner_reset(chat->runner)) zist_chat_clear(chat);
}

/** Clear a stale error once the user edits the message. */
static void input_changed(Ca_TextInput *input, void *context)
{
    (void)input;
    Zist_Chat *chat = context;
    if (!chat->status) return;
    chat->status = NULL;
    update_flow(chat);
}

/** Open the flow switcher from the composer's flow chip. */
static void flow_chip_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    chat->callbacks.open_flows(chat->callbacks.context);
}

Zist_Chat *zist_chat_mount(Ca_Window *window, Zist_Runner *runner, const Zist_Workflow *workflow,
                           const Zist_ChatCallbacks *callbacks)
{
    Zist_Chat *chat = calloc(1, sizeof(*chat));
    if (!chat) return NULL;
    *chat = (Zist_Chat){.window = window, .runner = runner, .workflow = workflow, .callbacks = *callbacks};
    ca_dyn_array_init(&chat->turns, sizeof(Turn *));
    chat->page = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat"});
    chat->log = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .id = CHAT_LOG_ID,
                                           .style = "zist-chat-log zist-scroll"});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-composer"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-box"});
    chat->input = ca_input(&(Ca_InputDesc){.multiline = true, .style = "zist-chat-input",
#ifdef __APPLE__
        .placeholder = "Message the workflow…  ⌘↩ to send",
#else
        .placeholder = "Message the workflow…  Ctrl+Enter to send",
#endif
        .on_change = input_changed, .change_data = chat});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-bar"});
    chat->flow_chip = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_LAYERS, .style = "zist-chat-chip",
                                                 .on_click = flow_chip_clicked, .click_data = chat});
    ca_btn_end();
#ifdef __APPLE__
    ca_tooltip_for_widget(chat->flow_chip, &(Ca_TooltipDesc){.text = "Active flow. Click to switch (⌘K)"});
#else
    ca_tooltip_for_widget(chat->flow_chip, &(Ca_TooltipDesc){.text = "Active flow. Click to switch (Ctrl+K)"});
#endif
    chat->flow = ca_text(&(Ca_TextDesc){.text = "", .style = "zist-chat-flow"});
    chat->reset = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_ADD, .style = "zist-button icon disabled",
                                             .disabled = true, .on_click = reset_clicked, .click_data = chat});
    ca_btn_end();
    ca_tooltip_for_widget(chat->reset, &(Ca_TooltipDesc){.text = "New conversation"});
    chat->send = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_SEND "  Send", .style = "zist-button primary",
                                            .on_click = send_clicked, .click_data = chat});
    ca_btn_end();
    ca_div_end();
    ca_div_end();
    ca_div_end();
    ca_div_end();
    if (!chat->page || !chat->log || !chat->input || !chat->flow || !chat->flow_chip || !chat->send || !chat->reset ||
        !ca_div_set_builder(chat->log, build_log, chat) || !zist_runner_observe(runner, transcript_event, chat)) {
        zist_chat_destroy(chat);
        return NULL;
    }
    update_flow(chat);
    return chat;
}

Ca_Div *zist_chat_page(const Zist_Chat *chat)
{
    return chat->page;
}

void zist_chat_send(Zist_Chat *chat)
{
    const char *text = ca_input_text(chat->input);
    size_t start = strspn(text, " \t\r\n");
    size_t end = strlen(text);
    while (end > start && strchr(" \t\r\n", text[end - 1])) --end;
    if (end == start || zist_runner_busy(chat->runner)) return;
    char *message = malloc(end - start + 1);
    if (!message) return;
    memcpy(message, text + start, end - start);
    message[end - start] = '\0';
    const char *error;
    if (zist_runner_start(chat->runner, chat->workflow, message, &error)) {
        chat->status = NULL;
        ca_set_text(chat->input, "");
    } else {
        chat->status = error;
    }
    free(message);
    update_flow(chat);
}

void zist_chat_request_send(Zist_Chat *chat)
{
    chat->send_requested = true;
}

void zist_chat_stop(Zist_Chat *chat)
{
    zist_runner_stop(chat->runner);
}

void zist_chat_clear(Zist_Chat *chat)
{
    free_turns(chat);
    chat->status = NULL;
    chat->follow = false;
    ca_div_invalidate(chat->log);
    update_composer(chat);
    update_flow(chat);
}

void zist_chat_set_flow(Zist_Chat *chat, const char *name)
{
    size_t size = strlen(name) + 1;
    char *copy = malloc(size);
    if (!copy) return;
    memcpy(copy, name, size);
    free(chat->flow_name);
    chat->flow_name = copy;
    char label[160];
    snprintf(label, sizeof(label), "%s  %s", CA_ICON_NF_COD_LAYERS, name);
    ca_set_text(chat->flow_chip, label);
    update_flow(chat);
    ca_div_invalidate(chat->log);
}

void zist_chat_workflow_changed(Zist_Chat *chat)
{
    update_flow(chat);
    if (!chat->turns.count) ca_div_invalidate(chat->log);
}

void zist_chat_tick(Zist_Chat *chat)
{
    if (chat->send_requested) {
        chat->send_requested = false;
        zist_chat_send(chat);
    }
    if (!chat->follow) return;
    float y = ca_get_scroll_y(chat->window, CHAT_LOG_ID);
    if (chat->followed_y >= 0.0f && y < chat->followed_y - 1.0f) {
        chat->follow = false;
        return;
    }
    ca_scroll_to_bottom(chat->window, CHAT_LOG_ID);
    chat->followed_y = ca_get_scroll_y(chat->window, CHAT_LOG_ID);
}

void zist_chat_destroy(Zist_Chat *chat)
{
    if (!chat) return;
    free_turns(chat);
    ca_dyn_array_destroy(&chat->turns);
    free(chat->flow_name);
    free(chat);
}
