#include "session_page.h"
#include "theme.h"

#include <ca_array.h>
#include <ca_components.h>
#include <ca_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char zist_session_page_css[] =
    ".zist-sp-row { width: 100%; min-height: 52px; padding: 8px 10px 8px 14px; gap: 12px; align-items: center;"
        " border-width: 0px; border-top-width: 1px; border-top-color: var(--zist-line); }"
    ".zist-sp-row.first { border-top-width: 0px; }"
    ".zist-sp-row.active { border-left-width: 2px; border-left-color: var(--zist-accent); background: var(--zist-selected); }"
    ".zist-sp-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; gap: 3px; }"
    ".zist-sp-title { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-text); font-size: 13px; }"
    ".zist-sp-fact { width: 100%; min-width: 0px; flex-shrink: 1; color: var(--zist-text); font-size: 13px; }"
    ".zist-sp-meta { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-muted); font-size: 11px; }"
    ".zist-sp-chip { flex-shrink: 0; padding: 1px 6px; border-radius: 2px; font-size: 10px; background: var(--zist-raised);"
        " color: var(--zist-muted); }"
    ".zist-sp-chip.active { background: var(--zist-accent-soft); color: var(--zist-accent); }"
    ".zist-sp-chip.paused { background: var(--zist-warn-soft); color: var(--zist-warn); }"
    ".zist-sp-chip.failed { background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-sp-actions { flex-shrink: 0; gap: 2px; align-items: center; }"
    ".zist-sp-head { width: 100%; gap: 12px; align-items: center; }"
    ".zist-sp-head-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; gap: 4px; }"
    ".zist-sp-empty { width: 100%; padding: 14px; color: var(--zist-muted); font-size: 12px; }"
    ".zist-sp-add { width: 100%; padding: 10px 10px 10px 14px; gap: 8px; align-items: center; border-width: 0px;"
        " border-top-width: 1px; border-top-color: var(--zist-line); }"
    ".zist-sp-input { flex-grow: 1; flex-basis: 0px; min-width: 0px; }";

enum { ADD_LIMIT = 1000 };

typedef enum { ACTION_OPEN, ACTION_RENAME, ACTION_DELETE, ACTION_EDIT_FACT, ACTION_DELETE_FACT } ActionKind;

/** A row button's target; storage is reserved per build so the address stays stable. */
typedef struct {
    Zist_SessionPage *page;
    ActionKind kind;
    char id[ZIST_SESSION_ID_SIZE];
} Action;

/** What the open dialog will act on. One dialog is asked at a time. */
typedef struct {
    ActionKind kind;
    char id[ZIST_SESSION_ID_SIZE];
} Pending;

struct Zist_SessionPage {
    Zist_Sessions *sessions;
    Zist_Dialogs *dialogs;
    Zist_Memory *memory;
    Zist_SessionPageCallbacks callbacks;
    Ca_Div *root, *list, *facts;
    Ca_TextInput *add;
    Ca_DynArray session_actions, fact_actions;
    Pending pending;
    bool asking;
    const char *status;
};

/** Format how long ago a time was, or its date when it was more than a week ago. */
static void format_age(int64_t when, char *out, size_t size)
{
    int64_t seconds = (int64_t)time(NULL) - when;
    if (when <= 0) snprintf(out, size, "unknown time");
    else if (seconds < 60) snprintf(out, size, "just now");
    else if (seconds < 3600) snprintf(out, size, "%lld min ago", (long long)(seconds / 60));
    else if (seconds < 86400) snprintf(out, size, "%lld h ago", (long long)(seconds / 3600));
    else if (seconds < 7 * 86400) snprintf(out, size, "%lld d ago", (long long)(seconds / 86400));
    else {
        time_t stamp = (time_t)when;
        const struct tm *local = localtime(&stamp);
        if (!local || !strftime(out, size, "%Y-%m-%d", local)) snprintf(out, size, "long ago");
    }
}

/** Reserve a row action, or return NULL when the build's reserved storage is exhausted. */
static Action *reserve(Zist_SessionPage *page, Ca_DynArray *actions, ActionKind kind, const char *id)
{
    if (actions->count == actions->capacity) return NULL;
    Action entry = {.page = page, .kind = kind};
    snprintf(entry.id, sizeof(entry.id), "%s", id);
    if (!ca_dyn_array_push(actions, &entry)) return NULL;
    return ca_dyn_array_back(actions);
}

/** Apply a confirmed rename, deletion, or edit. */
static const char *dialog_result(bool confirmed, const char *text, void *context)
{
    Zist_SessionPage *page = context;
    page->asking = false;
    if (!confirmed) return NULL;
    switch (page->pending.kind) {
    case ACTION_RENAME:
        if (!zist_sessions_rename(page->sessions, page->pending.id, text ? text : "")) page->status = "The session could not be renamed.";
        break;
    case ACTION_DELETE:
        if (!zist_sessions_remove(page->sessions, page->pending.id)) page->status = "The session could not be deleted.";
        break;
    case ACTION_EDIT_FACT:
        if (!zist_memory_update(page->memory, page->pending.id, text ? text : "")) page->status = "The fact could not be saved.";
        break;
    case ACTION_DELETE_FACT:
        if (page->pending.id[0]) zist_memory_remove(page->memory, page->pending.id);
        else zist_memory_clear(page->memory);
        break;
    default:
        break;
    }
    ca_div_invalidate(page->list);
    ca_div_invalidate(page->facts);
    return NULL;
}

/** Show a dialog about one session or fact unless another is already open. */
static void ask(Zist_SessionPage *page, ActionKind kind, const char *id, const Zist_DialogDesc *desc)
{
    if (page->asking) return;
    page->pending.kind = kind;
    snprintf(page->pending.id, sizeof(page->pending.id), "%s", id ? id : "");
    Zist_DialogDesc request = *desc;
    request.on_result = dialog_result;
    request.context = page;
    page->asking = zist_dialog_show(page->dialogs, &request);
}

/** Find a memory entry by ID. */
static const Zist_MemoryEntry *find_fact(const Zist_SessionPage *page, const char *id)
{
    size_t count;
    const Zist_MemoryEntry *entries = zist_memory_entries(page->memory, &count);
    for (size_t i = 0; i < count; ++i) {
        if (!strcmp(entries[i].id, id)) return &entries[i];
    }
    return NULL;
}

/** Run a row button's action. */
static void action_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const Action *action = context;
    Zist_SessionPage *page = action->page;
    page->status = NULL;
    switch (action->kind) {
    case ACTION_OPEN:
        page->callbacks.open_session(action->id, page->callbacks.context);
        break;
    case ACTION_RENAME: {
        const Zist_SessionInfo *info = zist_sessions_find(page->sessions, action->id);
        if (!info) break;
        ask(page, ACTION_RENAME, action->id, &(Zist_DialogDesc){
            .title = "Rename session", .heading = "Rename session", .message = "Leave it empty to use the first message.",
            .confirm = "Rename", .cancel = "Cancel", .prompt = true, .text = info->title, .placeholder = "Session title",
            .max_length = ZIST_SESSION_TITLE_LIMIT + 4});
        break;
    }
    case ACTION_DELETE: {
        const Zist_SessionInfo *info = zist_sessions_find(page->sessions, action->id);
        if (!info) break;
        ask(page, ACTION_DELETE, action->id, &(Zist_DialogDesc){
            .title = "Delete session", .heading = "Delete this session?", .message = info->title,
            .detail = "Its transcript is removed from Zist. The agents' own CLI histories are kept.",
            .confirm = "Delete", .cancel = "Cancel", .danger = true});
        break;
    }
    case ACTION_EDIT_FACT: {
        const Zist_MemoryEntry *fact = find_fact(page, action->id);
        if (!fact) break;
        ask(page, ACTION_EDIT_FACT, action->id, &(Zist_DialogDesc){
            .title = "Edit fact", .heading = "Edit fact", .message = "Leave it empty to forget the fact.",
            .confirm = "Save", .cancel = "Cancel", .prompt = true, .text = fact->text, .max_length = ZIST_MEMORY_TEXT_LIMIT});
        break;
    }
    case ACTION_DELETE_FACT:
        if (action->id[0]) zist_memory_remove(page->memory, action->id);
        else ask(page, ACTION_DELETE_FACT, NULL, &(Zist_DialogDesc){
            .title = "Clear memory", .heading = "Forget every fact?",
            .message = "Agents on this project will no longer be told any of them.",
            .confirm = "Forget all", .cancel = "Cancel", .danger = true});
        break;
    }
    ca_div_invalidate(page->list);
    ca_div_invalidate(page->facts);
}

/** Start a new conversation from the page header. */
static void new_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_SessionPage *page = context;
    page->callbacks.new_conversation(page->callbacks.context);
}

/** Store the fact typed into the add field. */
static void add_fact(Zist_SessionPage *page)
{
    const char *text = page->add ? ca_input_text(page->add) : NULL;
    if (!page->memory || !text || !text[strspn(text, " \t\r\n")]) return;
    if (zist_memory_add(page->memory, text, "You")) {
        ca_set_text(page->add, "");
        page->status = NULL;
    } else {
        page->status = "The fact could not be saved.";
    }
    ca_div_invalidate(page->facts);
}

/** Add a fact from its button. */
static void add_clicked(Ca_Button *button, void *context)
{
    (void)button;
    add_fact(context);
}

/** Add a fact when Enter is pressed in its field. */
static void add_submitted(Ca_TextInput *input, void *context)
{
    (void)input;
    add_fact(context);
}

/** Draw a small icon button for a row action. */
static void icon_action(Zist_SessionPage *page, Ca_DynArray *actions, ActionKind kind, const char *id, const char *icon,
                        const char *tip, const char *style)
{
    Action *action = reserve(page, actions, kind, id);
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.text = icon, .style = style, .disabled = !action,
                                                   .on_click = action ? action_clicked : NULL, .click_data = action});
    ca_btn_end();
    if (button) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = tip});
}

/** Draw the project's sessions, newest first, with the active one marked. */
static void build_list(Ca_Div *div, void *context)
{
    (void)div;
    Zist_SessionPage *page = context;
    size_t count;
    const Zist_SessionInfo *list = zist_sessions_list(page->sessions, &count);
    ca_dyn_array_clear(&page->session_actions);
    if (!ca_dyn_array_reserve(&page->session_actions, count * 3 + 1)) return;
    const char *active = zist_sessions_active(page->sessions);
    if (!count) {
        ca_text(&(Ca_TextDesc){.text = "No saved sessions for this project yet. Send a message to start one.",
                               .wrap = true, .style = "zist-sp-empty"});
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        const Zist_SessionInfo *info = &list[i];
        bool current = active && !strcmp(active, info->id);
        char age[48], meta[256];
        format_age(info->updated, age, sizeof(age));
        snprintf(meta, sizeof(meta), "%s  ·  %zu %s  ·  %s", info->flow, info->messages,
                 info->messages == 1 ? "message" : "messages", age);
        ca_reconcile_key(info->id);
        ca_div_begin(&(Ca_DivDesc){.style = current ? (i ? "zist-sp-row active" : "zist-sp-row first active") :
                                                     (i ? "zist-sp-row" : "zist-sp-row first")});
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-sp-text"});
        ca_text(&(Ca_TextDesc){.text = info->title, .style = "zist-sp-title"});
        ca_text(&(Ca_TextDesc){.text = meta, .style = "zist-sp-meta"});
        ca_div_end();
        if (current) ca_text(&(Ca_TextDesc){.text = "OPEN", .style = "zist-sp-chip active"});
        if (info->status == ZIST_SESSION_PAUSED) ca_text(&(Ca_TextDesc){.text = "PAUSED", .style = "zist-sp-chip paused"});
        else if (info->status == ZIST_SESSION_FAILED) ca_text(&(Ca_TextDesc){.text = "FAILED", .style = "zist-sp-chip failed"});
        ca_div_begin(&(Ca_DivDesc){.style = "zist-sp-actions"});
        if (!current) {
            Action *open = reserve(page, &page->session_actions, ACTION_OPEN, info->id);
            ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_GO_TO_FILE "  Open", .style = "zist-button",
                                       .disabled = !open, .on_click = open ? action_clicked : NULL, .click_data = open});
            ca_btn_end();
        }
        icon_action(page, &page->session_actions, ACTION_RENAME, info->id, CA_ICON_NF_COD_EDIT, "Rename", "zist-button icon");
        icon_action(page, &page->session_actions, ACTION_DELETE, info->id, CA_ICON_NF_COD_TRASH, "Delete",
                    "zist-button icon danger");
        ca_div_end();
        ca_div_end();
    }
}

/** Draw the project's memory: each fact with its author and age, and a field to add one. */
static void build_facts(Ca_Div *div, void *context)
{
    (void)div;
    Zist_SessionPage *page = context;
    size_t count;
    const Zist_MemoryEntry *entries = zist_memory_entries(page->memory, &count);
    ca_dyn_array_clear(&page->fact_actions);
    if (!ca_dyn_array_reserve(&page->fact_actions, count * 2 + 1)) return;
    page->add = NULL;
    if (!page->memory) {
        ca_text(&(Ca_TextDesc){.text = "Open a project to see its memory.", .style = "zist-sp-empty"});
        return;
    }
    if (!count) {
        ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-sp-empty",
            .text = "Nothing remembered yet. Agents save facts by writing <remember>…</remember> in a reply, "
                    "or add one below."});
    }
    for (size_t i = count; i-- > 0;) {
        const Zist_MemoryEntry *entry = &entries[i];
        char age[48], meta[160];
        format_age(entry->created, age, sizeof(age));
        snprintf(meta, sizeof(meta), "%s  ·  %s", entry->source ? entry->source : "Agent", age);
        ca_reconcile_key(entry->id);
        ca_div_begin(&(Ca_DivDesc){.style = i + 1 == count ? "zist-sp-row first" : "zist-sp-row"});
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-sp-text"});
        ca_text(&(Ca_TextDesc){.text = entry->text, .wrap = true, .style = "zist-sp-fact"});
        ca_text(&(Ca_TextDesc){.text = meta, .style = "zist-sp-meta"});
        ca_div_end();
        ca_div_begin(&(Ca_DivDesc){.style = "zist-sp-actions"});
        icon_action(page, &page->fact_actions, ACTION_EDIT_FACT, entry->id, CA_ICON_NF_COD_EDIT, "Edit", "zist-button icon");
        icon_action(page, &page->fact_actions, ACTION_DELETE_FACT, entry->id, CA_ICON_NF_COD_TRASH, "Forget",
                    "zist-button icon danger");
        ca_div_end();
        ca_div_end();
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-sp-add"});
    ca_reconcile_key("add-fact");
    page->add = ca_input(&(Ca_InputDesc){.placeholder = "Add a fact, such as how to build or a convention to follow",
                                         .height = 26, .max_length = ADD_LIMIT, .style = "zist-input zist-sp-input",
                                         .on_submit = add_submitted, .submit_data = page});
    ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_ADD "  Add", .style = "zist-button primary",
                               .on_click = add_clicked, .click_data = page});
    ca_btn_end();
    if (count) icon_action(page, &page->fact_actions, ACTION_DELETE_FACT, "", CA_ICON_NF_COD_CLEAR_ALL, "Forget every fact",
                           "zist-button icon danger");
    ca_div_end();
    if (page->status) ca_text(&(Ca_TextDesc){.text = page->status, .style = "zist-sp-empty"});
}

/** Redraw the list when the store changes. */
static void sessions_changed(Zist_SessionsEventType type, void *context)
{
    (void)type;
    Zist_SessionPage *page = context;
    ca_div_invalidate(page->list);
}

/** Redraw the facts when the memory changes. */
static void memory_changed(Zist_MemoryEventType type, void *context)
{
    (void)type;
    Zist_SessionPage *page = context;
    ca_div_invalidate(page->facts);
}

Zist_SessionPage *zist_session_page_mount(Zist_Sessions *sessions, Zist_Dialogs *dialogs,
                                          const Zist_SessionPageCallbacks *callbacks)
{
    Zist_SessionPage *page = calloc(1, sizeof(*page));
    if (!page) return NULL;
    *page = (Zist_SessionPage){.sessions = sessions, .dialogs = dialogs, .callbacks = *callbacks};
    ca_dyn_array_init(&page->session_actions, sizeof(Action));
    ca_dyn_array_init(&page->fact_actions, sizeof(Action));
    page->root = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-scroll zist-scroll"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-column"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-sp-head"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-sp-head-text"});
    ca_text(&(Ca_TextDesc){.text = "Sessions", .style = "zist-set-heading"});
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-lead",
        .text = "Every conversation on this project is saved with its agents' CLI sessions, so opening one continues "
                "it where it stopped, including a paused message."});
    ca_div_end();
    ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_ADD "  New conversation", .style = "zist-button primary",
                               .on_click = new_clicked, .click_data = page});
    ca_btn_end();
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = "CONVERSATIONS", .style = "zist-set-title"});
    page->list = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-group"});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = "PROJECT MEMORY", .style = "zist-set-title"});
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-lead",
        .text = "Facts every agent on this project is told, in every flow and session. Turn it off per agent in the "
                "Graph inspector."});
    page->facts = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-group"});
    ca_div_end();
    ca_div_end();
    ca_div_end();
    if (!page->root || !page->list || !page->facts || !ca_div_set_builder(page->list, build_list, page) ||
        !ca_div_set_builder(page->facts, build_facts, page) ||
        !zist_sessions_observe(sessions, sessions_changed, page)) {
        zist_session_page_destroy(page);
        return NULL;
    }
    return page;
}

Ca_Div *zist_session_page_div(const Zist_SessionPage *page)
{
    return page->root;
}

void zist_session_page_set_memory(Zist_SessionPage *page, Zist_Memory *memory)
{
    page->memory = memory;
    page->status = NULL;
    if (memory) zist_memory_observe(memory, memory_changed, page);
    ca_div_invalidate(page->facts);
}

void zist_session_page_destroy(Zist_SessionPage *page)
{
    if (!page) return;
    ca_dyn_array_destroy(&page->session_actions);
    ca_dyn_array_destroy(&page->fact_actions);
    free(page);
}
