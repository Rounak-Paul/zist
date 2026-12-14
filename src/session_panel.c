#include "session_panel.h"

#include <ca_array.h>
#include <ca_components.h>
#include <ca_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char zist_session_panel_css[] =
    ".zist-sess-row { width: 100%; height: 44px; flex-shrink: 0; gap: 2px; padding: 0px 6px 0px 0px; align-items: center;"
        " border-width: 0px; border-left-width: 3px; border-left-color: transparent; border-bottom-width: 1px; border-bottom-color: var(--zist-line); background: var(--zist-bg); transition: background-color 100ms ease; }"
    ".zist-sess-row:hover { background: var(--zist-hover); }"
    ".zist-sess-row.active { background: var(--zist-selected); border-left-color: var(--zist-select-ink); }"
    ".zist-sess-open { height: 44px; flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; padding: 0px 4px 0px 10px;"
        " gap: 2px; align-items: start; justify-content: center; border-width: 0px; border-radius: 0px; background: transparent; }"
    ".zist-sess-line { width: 100%; min-width: 0px; gap: 6px; align-items: center; }"
    ".zist-sess-title { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-dim); font-size: 12px; }"
    ".zist-sess-row.active .zist-sess-title { color: var(--zist-select-ink); font-weight: bold; }"
    ".zist-sess-meta { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis;"
        " color: var(--zist-muted); font-size: 11px; }"
    ".zist-sess-chip { flex-shrink: 0; padding: 0px 5px; border-radius: 2px; font-size: 9px; }"
    ".zist-sess-chip.paused { background: var(--zist-warn-soft); color: var(--zist-warn); }"
    ".zist-sess-chip.failed { background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-sess-pane { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; overflow: hidden; background: var(--zist-bg); }"
    ".zist-sess-open:active { background: var(--zist-pressed); }"
    ".zist-sess-open:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: -2px; }"
    ".zist-sess-state { width: 100%; padding: 10px 12px; background: var(--zist-raised);"
        " border-bottom-width: 1px; border-bottom-color: var(--zist-line); color: var(--zist-muted); font-size: 12px; }";

typedef enum { ACTION_OPEN, ACTION_RENAME, ACTION_DELETE } ActionKind;

/** A row button's target; storage is reserved per build so the address stays stable. */
typedef struct {
    Zist_SessionPanel *panel;
    ActionKind kind;
    char id[ZIST_SESSION_ID_SIZE];
} Action;

struct Zist_SessionPanel {
    Zist_Sessions *sessions;
    Zist_Dialogs *dialogs;
    Zist_SessionPanelCallbacks callbacks;
    Ca_Div *list;               /* The mounted list, or NULL while unmounted. */
    Ca_DynArray actions;        /* Action, one per row button of the last build. */
    char *query;                /* The search text; NULL when empty. */
    ActionKind pending;         /* What the open dialog acts on. */
    char pending_id[ZIST_SESSION_ID_SIZE];
    bool asking;
    const char *status;         /* The last action's failure, shown above the list. */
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

/** Redraw the list if it is mounted. */
static void invalidate(Zist_SessionPanel *panel)
{
    if (panel->list) ca_div_invalidate(panel->list);
}

/** Apply a confirmed rename or deletion. */
static const char *dialog_result(bool confirmed, const char *text, void *context)
{
    Zist_SessionPanel *panel = context;
    panel->asking = false;
    if (!confirmed) return NULL;
    if (panel->pending == ACTION_RENAME && !zist_sessions_rename(panel->sessions, panel->pending_id, text ? text : "")) {
        panel->status = "The session could not be renamed.";
    } else if (panel->pending == ACTION_DELETE && !zist_sessions_remove(panel->sessions, panel->pending_id)) {
        panel->status = "The session could not be deleted. Stop its running message first.";
    }
    invalidate(panel);
    return NULL;
}

/** Ask about one session unless another dialog of the panel is already open. */
static void ask(Zist_SessionPanel *panel, ActionKind kind, const char *id, const Zist_DialogDesc *desc)
{
    if (panel->asking) return;
    panel->pending = kind;
    snprintf(panel->pending_id, sizeof(panel->pending_id), "%s", id);
    Zist_DialogDesc request = *desc;
    request.on_result = dialog_result;
    request.context = panel;
    panel->asking = zist_dialog_show(panel->dialogs, &request);
}

/** Run a row button's action. */
static void action_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const Action *action = context;
    Zist_SessionPanel *panel = action->panel;
    const Zist_SessionInfo *info = zist_sessions_find(panel->sessions, action->id);
    panel->status = NULL;
    if (!info) {
        invalidate(panel);
        return;
    }
    switch (action->kind) {
    case ACTION_OPEN: {
        char id[ZIST_SESSION_ID_SIZE];
        snprintf(id, sizeof(id), "%s", action->id);
        panel->callbacks.open_session(id, panel->callbacks.context);
        break;
    }
    case ACTION_RENAME:
        ask(panel, ACTION_RENAME, action->id, &(Zist_DialogDesc){
            .title = "Rename session", .heading = "Rename session", .message = "Leave it empty to use the first message.",
            .confirm = "Rename", .cancel = "Cancel", .prompt = true, .text = info->title, .placeholder = "Session title",
            .max_length = ZIST_SESSION_TITLE_LIMIT + 4});
        break;
    case ACTION_DELETE:
        ask(panel, ACTION_DELETE, action->id, &(Zist_DialogDesc){
            .title = "Delete session", .heading = "Delete this session?", .message = info->title,
            .detail = "Its transcript is removed from Zist. The agents' own CLI histories are kept.",
            .confirm = "Delete", .cancel = "Cancel", .danger = true});
        break;
    }
}

/** Reserve a row action, or return NULL when the build's reserved storage is exhausted. */
static Action *reserve(Zist_SessionPanel *panel, ActionKind kind, const char *id)
{
    if (panel->actions.count == panel->actions.capacity) return NULL;
    Action entry = {.panel = panel, .kind = kind};
    snprintf(entry.id, sizeof(entry.id), "%s", id);
    return ca_dyn_array_push(&panel->actions, &entry) ? ca_dyn_array_back(&panel->actions) : NULL;
}

/** Draw a small icon button for a row action. */
static void icon_action(Zist_SessionPanel *panel, ActionKind kind, const char *id, const char *icon, const char *tip,
                        const char *style)
{
    Action *action = reserve(panel, kind, id);
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.text = icon, .style = style, .disabled = !action,
                                                   .on_click = action ? action_clicked : NULL, .click_data = action});
    ca_btn_end();
    if (button) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = tip});
}

/** Draw one session: a button that opens it, its flows and age, its state, and its rename and delete actions. */
static void draw_row(Zist_SessionPanel *panel, const Zist_SessionInfo *info, bool current)
{
    char age[48], meta[256];
    format_age(info->updated, age, sizeof(age));
    snprintf(meta, sizeof(meta), "%s%s%zu %s  ·  %s", info->flows, *info->flows ? "  ·  " : "", info->messages,
             info->messages == 1 ? "message" : "messages", age);
    ca_reconcile_key(info->id);
    ca_div_begin(&(Ca_DivDesc){.style = current ? "zist-sess-row active" : "zist-sess-row"});
    Action *open = reserve(panel, ACTION_OPEN, info->id);
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.direction = CA_VERTICAL, .style = "zist-sess-open",
        .disabled = !open, .on_click = open ? action_clicked : NULL, .click_data = open});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-sess-line"});
    ca_text(&(Ca_TextDesc){.text = info->title, .style = "zist-sess-title"});
    if (info->status == ZIST_SESSION_PAUSED) ca_text(&(Ca_TextDesc){.text = "PAUSED", .style = "zist-sess-chip paused"});
    else if (info->status == ZIST_SESSION_FAILED) ca_text(&(Ca_TextDesc){.text = "FAILED", .style = "zist-sess-chip failed"});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = meta, .style = "zist-sess-meta"});
    ca_btn_end();
    if (button) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = current ? "The open conversation" :
                                                                               "Open this conversation"});
    icon_action(panel, ACTION_RENAME, info->id, CA_ICON_NF_COD_EDIT, "Rename", "zist-button icon");
    icon_action(panel, ACTION_DELETE, info->id, CA_ICON_NF_COD_TRASH, "Delete", "zist-button icon danger");
    ca_div_end();
}

/** Draw the sessions that match the search, newest first. */
static void build_list(Ca_Div *div, void *context)
{
    (void)div;
    Zist_SessionPanel *panel = context;
    size_t count;
    const Zist_SessionInfo *list = zist_sessions_list(panel->sessions, &count);
    ca_dyn_array_clear(&panel->actions);
    if (panel->status) ca_text(&(Ca_TextDesc){.text = panel->status, .wrap = true, .style = "zist-sess-state"});
    if (!ca_dyn_array_reserve(&panel->actions, count * 3)) {
        ca_text(&(Ca_TextDesc){.text = "Out of memory.", .style = "zist-sess-state"});
        return;
    }
    if (!count) {
        ca_text(&(Ca_TextDesc){.text = "No conversations on this project yet. Send a message to start one.",
                               .wrap = true, .style = "zist-sess-state"});
        return;
    }
    const char *active = zist_sessions_active(panel->sessions);
    size_t shown = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!zist_sessions_matches(&list[i], panel->query)) continue;
        draw_row(panel, &list[i], active && !strcmp(active, list[i].id));
        ++shown;
    }
    if (!shown) ca_text(&(Ca_TextDesc){.text = "No conversation matches the search.", .wrap = true, .style = "zist-sess-state"});
}

/** Store the search text and filter the list without rebuilding the search field. */
static void search_changed(Ca_TextInput *input, void *context)
{
    Zist_SessionPanel *panel = context;
    const char *text = ca_input_text(input);
    char *copy = NULL;
    if (text && *text) {
        size_t size = strlen(text) + 1;
        copy = malloc(size);
        if (!copy) return;
        memcpy(copy, text, size);
    }
    free(panel->query);
    panel->query = copy;
    invalidate(panel);
}

/** Start a new conversation from the header. */
static void new_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_SessionPanel *panel = context;
    panel->callbacks.new_conversation(panel->callbacks.context);
}

/** Show the project memory from the header. */
static void memory_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_SessionPanel *panel = context;
    panel->callbacks.show_memory(panel->callbacks.context);
}

/** Draw a header icon button. */
static void header_button(const char *icon, const char *tip, Ca_ClickFn click, Zist_SessionPanel *panel)
{
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.text = icon, .style = "zist-button icon", .on_click = click,
                                                   .click_data = panel});
    ca_btn_end();
    if (button) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = tip});
}

/** Redraw the list when the store changes. */
static void sessions_changed(Zist_SessionsEventType type, void *context)
{
    (void)type;
    invalidate(context);
}

Zist_SessionPanel *zist_session_panel_create(Zist_Sessions *sessions, Zist_Dialogs *dialogs,
                                             const Zist_SessionPanelCallbacks *callbacks)
{
    Zist_SessionPanel *panel = calloc(1, sizeof(*panel));
    if (!panel) return NULL;
    *panel = (Zist_SessionPanel){.sessions = sessions, .dialogs = dialogs, .callbacks = *callbacks};
    ca_dyn_array_init(&panel->actions, sizeof(Action));
    if (!zist_sessions_observe(sessions, sessions_changed, panel)) {
        zist_session_panel_destroy(panel);
        return NULL;
    }
    return panel;
}

void zist_session_panel_mount(Zist_SessionPanel *panel, bool mount, bool focus)
{
    panel->list = NULL;
    if (!mount) return;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-sess-pane"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-header"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-heading"});
    ca_text(&(Ca_TextDesc){.text = "Sessions", .style = "zist-nav-title"});
    header_button(CA_ICON_NF_COD_ADD, "New conversation", new_clicked, panel);
    header_button(CA_ICON_NF_COD_LIGHTBULB, "Project memory", memory_clicked, panel);
    ca_div_end();
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-search"});
    Ca_TextInput *search = ca_input(&(Ca_InputDesc){.text = panel->query ? panel->query : "",
        .placeholder = CA_ICON_NF_COD_SEARCH "  Search sessions", .height = 26, .max_length = 128, .style = "zist-input",
        .on_change = search_changed, .change_data = panel});
    ca_div_end();
    panel->list = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-list zist-scroll"});
    ca_div_end();
    ca_div_end();
    if (panel->list && !ca_div_set_builder(panel->list, build_list, panel)) panel->list = NULL;
    if (focus && search) ca_input_focus(search);
}

void zist_session_panel_destroy(Zist_SessionPanel *panel)
{
    if (!panel) return;
    ca_dyn_array_destroy(&panel->actions);
    free(panel->query);
    free(panel);
}
