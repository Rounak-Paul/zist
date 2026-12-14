#include "memory_page.h"

#include <ca_array.h>
#include <ca_components.h>
#include <ca_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char zist_memory_page_css[] =
    ".zist-mp-row { width: 100%; min-height: 52px; padding: 8px 10px 8px 14px; gap: 12px; align-items: center;"
        " border-width: 0px; border-top-width: 1px; border-top-color: var(--zist-line); background: var(--zist-bg); }"
    ".zist-mp-row.first { border-top-width: 0px; }"
    ".zist-mp-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; gap: 3px; }"
    ".zist-mp-fact { width: 100%; min-width: 0px; flex-shrink: 1; color: var(--zist-text); font-size: 13px; }"
    ".zist-mp-meta { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-muted); font-size: 11px; }"
    ".zist-mp-actions { flex-shrink: 0; gap: 5px; align-items: center; }"
    ".zist-mp-empty { width: 100%; padding: 14px; background: var(--zist-bg); color: var(--zist-muted); font-size: 12px; }"
    ".zist-mp-add { width: 100%; padding: 10px 10px 10px 14px; gap: 8px; align-items: center; border-width: 0px;"
        " border-top-width: 1px; border-top-color: var(--zist-ink); background: var(--zist-title); }"
    ".zist-mp-input { flex-grow: 1; flex-basis: 0px; min-width: 0px; }";

enum { ADD_LIMIT = 1000 };

typedef enum { ACTION_EDIT, ACTION_FORGET } ActionKind;

/** A row button's target; storage is reserved per build so the address stays stable. An empty id means every fact. */
typedef struct {
    Zist_MemoryPage *page;
    ActionKind kind;
    char id[ZIST_MEMORY_ID_SIZE];
} Action;

struct Zist_MemoryPage {
    Zist_Dialogs *dialogs;
    Zist_Memory *memory;
    Ca_Div *root, *facts;
    Ca_TextInput *add;
    Ca_DynArray actions;
    ActionKind pending;          /* What the open dialog acts on. */
    char pending_id[ZIST_MEMORY_ID_SIZE];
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
static Action *reserve(Zist_MemoryPage *page, ActionKind kind, const char *id)
{
    if (page->actions.count == page->actions.capacity) return NULL;
    Action entry = {.page = page, .kind = kind};
    snprintf(entry.id, sizeof(entry.id), "%s", id);
    return ca_dyn_array_push(&page->actions, &entry) ? ca_dyn_array_back(&page->actions) : NULL;
}

/** Apply a confirmed edit or forget. */
static const char *dialog_result(bool confirmed, const char *text, void *context)
{
    Zist_MemoryPage *page = context;
    page->asking = false;
    if (!confirmed || !page->memory) return NULL;
    if (page->pending == ACTION_EDIT) {
        if (!zist_memory_update(page->memory, page->pending_id, text ? text : "")) page->status = "The fact could not be saved.";
    } else if (!page->pending_id[0]) {
        zist_memory_clear(page->memory);
    }
    ca_div_invalidate(page->facts);
    return NULL;
}

/** Show a dialog about one fact unless another is already open. */
static void ask(Zist_MemoryPage *page, ActionKind kind, const char *id, const Zist_DialogDesc *desc)
{
    if (page->asking) return;
    page->pending = kind;
    snprintf(page->pending_id, sizeof(page->pending_id), "%s", id);
    Zist_DialogDesc request = *desc;
    request.on_result = dialog_result;
    request.context = page;
    page->asking = zist_dialog_show(page->dialogs, &request);
}

/** Find a memory entry by ID. */
static const Zist_MemoryEntry *find_fact(const Zist_MemoryPage *page, const char *id)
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
    Zist_MemoryPage *page = action->page;
    page->status = NULL;
    if (!page->memory) return;
    if (action->kind == ACTION_EDIT) {
        const Zist_MemoryEntry *fact = find_fact(page, action->id);
        if (fact) ask(page, ACTION_EDIT, action->id, &(Zist_DialogDesc){
            .title = "Edit fact", .heading = "Edit fact", .message = "Leave it empty to forget the fact.",
            .confirm = "Save", .cancel = "Cancel", .prompt = true, .text = fact->text, .max_length = ZIST_MEMORY_TEXT_LIMIT});
    } else if (action->id[0]) {
        zist_memory_remove(page->memory, action->id);
    } else {
        ask(page, ACTION_FORGET, "", &(Zist_DialogDesc){
            .title = "Clear memory", .heading = "Forget every fact?",
            .message = "Agents on this project will no longer be told any of them.",
            .confirm = "Forget all", .cancel = "Cancel", .danger = true});
    }
    ca_div_invalidate(page->facts);
}

/** Store the fact typed into the add field. */
static void add_fact(Zist_MemoryPage *page)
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
static void icon_action(Zist_MemoryPage *page, ActionKind kind, const char *id, const char *icon, const char *tip,
                        const char *style)
{
    Action *action = reserve(page, kind, id);
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.text = icon, .style = style, .disabled = !action,
                                                   .on_click = action ? action_clicked : NULL, .click_data = action});
    ca_btn_end();
    if (button) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = tip});
}

/** Draw the project's memory: each fact with its author and age, and a field to add one. */
static void build_facts(Ca_Div *div, void *context)
{
    (void)div;
    Zist_MemoryPage *page = context;
    size_t count;
    const Zist_MemoryEntry *entries = zist_memory_entries(page->memory, &count);
    ca_dyn_array_clear(&page->actions);
    if (!ca_dyn_array_reserve(&page->actions, count * 2 + 1)) return;
    page->add = NULL;
    if (!page->memory) {
        ca_text(&(Ca_TextDesc){.text = "Open a project to see its memory.", .style = "zist-mp-empty"});
        return;
    }
    if (!count) {
        ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-mp-empty",
            .text = "Nothing remembered yet. Agents save facts by writing <remember>…</remember> in a reply, "
                    "or add one below."});
    }
    for (size_t i = count; i-- > 0;) {
        const Zist_MemoryEntry *entry = &entries[i];
        char age[48], meta[160];
        format_age(entry->created, age, sizeof(age));
        snprintf(meta, sizeof(meta), "%s  ·  %s", entry->source ? entry->source : "Agent", age);
        ca_reconcile_key(entry->id);
        ca_div_begin(&(Ca_DivDesc){.style = i + 1 == count ? "zist-mp-row first" : "zist-mp-row"});
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-mp-text"});
        ca_text(&(Ca_TextDesc){.text = entry->text, .wrap = true, .style = "zist-mp-fact"});
        ca_text(&(Ca_TextDesc){.text = meta, .style = "zist-mp-meta"});
        ca_div_end();
        ca_div_begin(&(Ca_DivDesc){.style = "zist-mp-actions"});
        icon_action(page, ACTION_EDIT, entry->id, CA_ICON_NF_COD_EDIT, "Edit", "zist-button icon");
        icon_action(page, ACTION_FORGET, entry->id, CA_ICON_NF_COD_TRASH, "Forget",
                    "zist-button icon danger");
        ca_div_end();
        ca_div_end();
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-mp-add"});
    ca_reconcile_key("add-fact");
    page->add = ca_input(&(Ca_InputDesc){.placeholder = "Add a fact, such as how to build or a convention to follow",
                                         .height = 26, .max_length = ADD_LIMIT, .style = "zist-input zist-mp-input",
                                         .on_submit = add_submitted, .submit_data = page});
    ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_ADD "  Add", .style = "zist-button primary",
                               .on_click = add_clicked, .click_data = page});
    ca_btn_end();
    if (count) icon_action(page, ACTION_FORGET, "", CA_ICON_NF_COD_CLEAR_ALL, "Forget every fact",
                           "zist-button icon danger");
    ca_div_end();
    if (page->status) ca_text(&(Ca_TextDesc){.text = page->status, .style = "zist-mp-empty"});
}

/** Redraw the facts when the memory changes. */
static void memory_changed(Zist_MemoryEventType type, void *context)
{
    (void)type;
    Zist_MemoryPage *page = context;
    ca_div_invalidate(page->facts);
}

Zist_MemoryPage *zist_memory_page_mount(Zist_Dialogs *dialogs)
{
    Zist_MemoryPage *page = calloc(1, sizeof(*page));
    if (!page) return NULL;
    page->dialogs = dialogs;
    ca_dyn_array_init(&page->actions, sizeof(Action));
    page->root = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-scroll zist-scroll"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-column"});
    ca_text(&(Ca_TextDesc){.text = "Project memory", .style = "zist-set-heading"});
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-lead",
        .text = "Facts every agent on this project is told, in every flow and session. Turn it off per agent in the "
                "Graph inspector."});
    page->facts = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-group"});
    ca_div_end();
    ca_div_end();
    ca_div_end();
    if (!page->root || !page->facts || !ca_div_set_builder(page->facts, build_facts, page)) {
        zist_memory_page_destroy(page);
        return NULL;
    }
    return page;
}

Ca_Div *zist_memory_page_div(const Zist_MemoryPage *page)
{
    return page->root;
}

void zist_memory_page_set_memory(Zist_MemoryPage *page, Zist_Memory *memory)
{
    page->memory = memory;
    page->status = NULL;
    if (memory) zist_memory_observe(memory, memory_changed, page);
    ca_div_invalidate(page->facts);
}

void zist_memory_page_destroy(Zist_MemoryPage *page)
{
    if (!page) return;
    ca_dyn_array_destroy(&page->actions);
    free(page);
}
