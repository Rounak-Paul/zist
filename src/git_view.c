#include "git_view.h"
#include "git.h"
#include "theme.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char zist_git_view_css[] =
    ".zist-git-pane { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; overflow: hidden; background: var(--zist-bg); }"
    ".zist-git-header { width: 100%; padding: 6px 6px 4px 12px; gap: 4px; flex-shrink: 0; overflow: hidden; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink); }"
    ".zist-git-title-row { width: 100%; height: 24px; gap: 0px; align-items: center; }"
    ".zist-git-repo { width: 100%; height: 20px; gap: 5px; align-items: center; overflow: hidden; }"
    ".zist-git-repo-name { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".zist-git-branch { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 11px; }"
    ".zist-git-sync { flex-shrink: 0; white-space: nowrap; color: var(--zist-accent); font-size: 11px; }"
    ".zist-git-icon { width: 14px; flex-shrink: 0; color: var(--zist-muted); font-size: 12px; }"
    ".zist-git-badge { flex-shrink: 0; padding: 0px 5px; border-radius: 2px; background: var(--zist-accent-soft); color: var(--zist-accent); font-size: 10px; }"
    ".zist-git-badge.warn { background: var(--zist-warn-soft); color: var(--zist-warn); }"
    ".zist-git-badge.danger { background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-git-badge.muted { background: var(--zist-raised); color: var(--zist-muted); }"
    ".zist-git-back { height: 20px; padding: 0px 4px; gap: 4px; flex-shrink: 1; min-width: 0px; align-items: center; justify-content: start; border-width: 0px; border-radius: 2px; background: transparent; color: var(--zist-muted); font-size: 11px; }"
    ".zist-git-back:hover { background: var(--zist-hover); color: var(--zist-accent); }"
    ".zist-git-banner { width: 100%; padding: 4px 4px 4px 8px; gap: 4px; align-items: center; flex-wrap: wrap; flex-shrink: 0; border-width: 1px; border-color: var(--zist-ink); border-left-width: 3px; border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-git-banner.error { border-left-color: var(--zist-danger); background: var(--zist-danger-soft); }"
    ".zist-git-banner.info { border-left-color: var(--zist-accent); background: var(--zist-accent-soft); }"
    ".zist-git-banner-text { flex-grow: 1; flex-basis: 120px; min-width: 0px; color: var(--zist-dim); font-size: 11px; }"
    ".zist-git-commit { width: 100%; padding: 8px 10px; background: var(--zist-raised); border-bottom-width: 1px; border-bottom-color: var(--zist-ink); gap: 6px; flex-shrink: 0; }"
    ".zist-git-message { height: 58px; }"
    ".zist-git-commit-row { width: 100%; gap: 4px; align-items: center; }"
    ".zist-git-grow { flex-grow: 1; }"
    ".zist-git-list { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; padding: 0px 0px 8px 0px; overflow-y: auto; overflow-x: hidden; }"
    ".zist-git-section { width: 100%; height: 26px; flex-shrink: 0; gap: 2px; padding: 4px 6px 0px 4px; align-items: center; }"
    ".zist-git-section-toggle { flex-grow: 1; min-width: 0px; height: 22px; padding: 0px 4px; gap: 4px; align-items: center; justify-content: start; border-width: 1px; border-color: var(--zist-ink); border-radius: 0px; background: var(--zist-title); }"
    ".zist-git-section-toggle:hover { background: var(--zist-title-hover); }"
    ".zist-git-chevron { width: 12px; flex-shrink: 0; color: var(--zist-muted); font-size: 11px; }"
    ".zist-git-section-title { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 10px; font-weight: bold; letter-spacing: 1px; }"
    ".zist-git-row { width: 100%; flex-shrink: 0; gap: 2px; padding: 0px 6px 0px 0px; align-items: center; overflow: hidden; border-left-width: 3px; border-left-color: transparent; }"
    ".zist-git-row:hover { background: var(--zist-hover); }"
    ".zist-git-row.current { background: var(--zist-selected); border-left-color: var(--zist-select-ink); }"
    ".zist-git-row-main { flex-grow: 1; flex-basis: 1px; flex-shrink: 1; min-width: 0px; padding: 0px 0px 0px 12px; gap: 6px; align-items: center; justify-content: start; border-width: 0px; border-radius: 0px; background: transparent; overflow: hidden; }"
    ".zist-git-status { width: 12px; flex-shrink: 0; color: var(--zist-muted); font-size: 11px; font-weight: bold; }"
    ".zist-git-status.M { color: var(--zist-warn); }"
    ".zist-git-status.A { color: var(--zist-accent); }"
    ".zist-git-status.D { color: var(--zist-danger); }"
    ".zist-git-status.U { color: var(--zist-danger); }"
    ".zist-git-status.R { color: var(--zist-codex); }"
    ".zist-git-name { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-dim); font-size: 12px; }"
    ".zist-git-name.strong { color: var(--zist-text); }"
    ".zist-git-dir { flex-grow: 1; flex-shrink: 1; min-width: 0px; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".zist-git-text { flex-grow: 1; min-width: 0px; gap: 1px; overflow: hidden; }"
    ".zist-git-line-row { width: 100%; gap: 5px; align-items: center; overflow: hidden; }"
    ".zist-git-detail { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 10px; }"
    ".zist-git-tool { width: 20px; height: 20px; padding: 0px; flex-shrink: 0; justify-content: center; border-width: 0px; border-radius: 2px; background: transparent; color: var(--zist-muted); font-size: 12px; }"
    ".zist-git-tool:hover { background: var(--zist-selected); color: var(--zist-text); }"
    ".zist-git-empty { padding: 2px 12px 6px 26px; color: var(--zist-muted); font-size: 11px; }"
    ".zist-git-state { width: 100%; padding: 10px 12px; gap: 8px; flex-shrink: 0; background: var(--zist-raised); border-bottom-width: 1px; border-bottom-color: var(--zist-line); }"
    ".zist-git-state-text { width: 100%; color: var(--zist-muted); font-size: 12px; }"
    ".zist-git-actions { width: 100%; gap: 4px; flex-wrap: wrap; align-items: center; }"
    ".zist-git-page { width: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px; overflow: hidden; background: var(--zist-bg); }"
    ".zist-git-page-tools { width: 100%; height: 32px; flex-shrink: 0; padding: 0px 8px 0px 14px; gap: 6px; align-items: center; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink); }"
    ".zist-git-page-title { flex-grow: 1; flex-basis: 1px; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 11px; }"
    ".zist-git-page-body { width: 100%; flex-grow: 1; flex-basis: 0px; min-height: 0px; padding: 8px 0px 16px 0px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field); overflow-y: auto; overflow-x: auto; }"
    ".zist-git-out { min-width: 100%; padding: 0px 14px; flex-shrink: 0; white-space: pre; color: var(--zist-dim); font-size: 12px; }"
    ".zist-git-out.add { color: var(--zist-accent); background: var(--zist-accent-soft); }"
    ".zist-git-out.del { color: var(--zist-danger); background: var(--zist-danger-soft); }"
    ".zist-git-out.hunk { color: var(--zist-select-ink); background: var(--zist-selected); }"
    ".zist-git-out.meta { color: var(--zist-text); font-weight: bold; }"
    ".zist-git-out.commit { color: var(--zist-warn); }"
    ".zist-git-out.note { color: var(--zist-muted); white-space: normal; }"
    ".zist-git-back:focus, .zist-git-section-toggle:focus, .zist-git-row-main:focus,"
        " .zist-git-tool:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: -2px; }"
    ".zist-git-back:active, .zist-git-section-toggle:active, .zist-git-row-main:active,"
        " .zist-git-tool:active { background: var(--zist-pressed); }";

enum { FILE_ROW_LIMIT = 400, LIST_ROW_LIMIT = 200, OUTPUT_LINE_LIMIT = 4000, OUTPUT_LINE_LENGTH = 1200, NAME_LIMIT = 250 };

typedef enum {
    SECTION_CONFLICTS, SECTION_STAGED, SECTION_CHANGES, SECTION_SUBMODULES, SECTION_BRANCHES, SECTION_REMOTE_BRANCHES,
    SECTION_REMOTES, SECTION_STASHES, SECTION_HISTORY, SECTION_COUNT,
} Section;

typedef enum {
    ACT_NONE,
    ACT_DIFF, ACT_DIFF_STAGED, ACT_STAGE, ACT_UNSTAGE, ACT_DISCARD, ACT_OPEN, ACT_BLAME, ACT_OURS, ACT_THEIRS,
    ACT_SUB_ENTER, ACT_SUB_SHOW, ACT_SUB_INIT, ACT_SUB_UPDATE, ACT_SUB_SYNC, ACT_SUB_STAGE, ACT_SUB_DEINIT, ACT_SUB_REMOVE,
    ACT_SWITCH, ACT_DELETE_BRANCH, ACT_FORCE_DELETE,
    ACT_REMOTE_REMOVE,
    ACT_STASH_SHOW, ACT_STASH_APPLY, ACT_STASH_POP, ACT_STASH_DROP,
    ACT_COMMIT_SHOW,
    ACT_TOGGLE,
    ACT_REFRESH, ACT_FETCH, ACT_PULL, ACT_PULL_REBASE, ACT_PUSH, ACT_STAGE_ALL, ACT_UNSTAGE_ALL, ACT_DISCARD_ALL,
    ACT_NEW_BRANCH, ACT_ADD_REMOTE, ACT_STASH_SAVE, ACT_STASH_UNTRACKED, ACT_ADD_SUBMODULE, ACT_UPDATE_SUBMODULES,
    ACT_SYNC_SUBMODULES, ACT_INIT, ACT_CLONE, ACT_LEAVE, ACT_CANCEL, ACT_DISMISS, ACT_ABORT, ACT_CONTINUE, ACT_COMMIT,
    ACT_AMEND,
} Act;

/** A click or context-menu target. Owns a copy of its subject so a refresh cannot invalidate it. */
typedef struct Action {
    struct Action *next;
    Zist_GitView *view;
    Act act;
    const Act *menu;
    char text[];
} Action;

typedef enum {
    ASK_NONE, ASK_CONFIRM, ASK_BRANCH, ASK_STASH, ASK_REMOTE_NAME, ASK_REMOTE_URL, ASK_SUBMODULE_URL,
    ASK_SUBMODULE_PATH, ASK_CLONE_URL, ASK_CLONE_FOLDER, ASK_OPEN_CLONE,
} AskKind;

struct Zist_GitView {
    Ca_Instance *instance;
    Zist_Dialogs *dialogs;
    Zist_GitViewCallbacks callbacks;
    Zist_Git *git;
    Ca_Div *pane, *header, *commit_box, *list, *page, *page_tools, *page_body;
    Action *header_actions, *list_actions, *commit_actions;
    Zist_GitState last_state;
    bool collapsed[SECTION_COUNT];
    char *message;
    bool amend, commit_pending, stash_untracked;
    const char *notice;
    /* The open dialog: what it asks for, and the command it guards. */
    struct {
        AskKind kind;
        Zist_GitAction action;
        char *text, *extra;
        bool flag;
        size_t unsaved;
        uint64_t unsaved_revision;
    } ask;
    char *clone_path;
};

/* ---- Labels and menus ---- */

static const char *changed_menu[] = {"Show changes", "Open file", "Stage", "Discard changes…", "Blame"};
static const Act changed_acts[] = {ACT_DIFF, ACT_OPEN, ACT_STAGE, ACT_DISCARD, ACT_BLAME};
static const char *untracked_menu[] = {"Show file", "Open file", "Stage", "Delete file…"};
static const Act untracked_acts[] = {ACT_DIFF, ACT_OPEN, ACT_STAGE, ACT_DISCARD};
static const char *staged_menu[] = {"Show staged changes", "Open file", "Unstage"};
static const Act staged_acts[] = {ACT_DIFF_STAGED, ACT_OPEN, ACT_UNSTAGE};
static const char *conflict_menu[] = {"Show conflict", "Open file", "Keep ours…", "Keep theirs…", "Mark resolved"};
static const Act conflict_acts[] = {ACT_DIFF, ACT_OPEN, ACT_OURS, ACT_THEIRS, ACT_STAGE};
static const char *submodule_menu[] = {
    "Open as repository", "Show changes", "Update to recorded commit", "Stage checked-out commit", "Sync URL",
    "Deinitialize…", "Remove…",
};
static const Act submodule_acts[] = {
    ACT_SUB_ENTER, ACT_SUB_SHOW, ACT_SUB_UPDATE, ACT_SUB_STAGE, ACT_SUB_SYNC, ACT_SUB_DEINIT, ACT_SUB_REMOVE,
};
static const char *uninitialized_menu[] = {"Initialize and update", "Sync URL", "Remove…"};
static const Act uninitialized_acts[] = {ACT_SUB_INIT, ACT_SUB_SYNC, ACT_SUB_REMOVE};
static const char *branch_menu[] = {"Switch to branch", "Delete…", "Force delete…"};
static const Act branch_acts[] = {ACT_SWITCH, ACT_DELETE_BRANCH, ACT_FORCE_DELETE};
static const char *remote_branch_menu[] = {"Check out as a local branch"};
static const Act remote_branch_acts[] = {ACT_SWITCH};
static const char *remote_menu[] = {"Fetch all remotes", "Remove remote…"};
static const Act remote_acts[] = {ACT_FETCH, ACT_REMOTE_REMOVE};
static const char *stash_menu[] = {"Show", "Apply", "Pop…", "Drop…"};
static const Act stash_acts[] = {ACT_STASH_SHOW, ACT_STASH_APPLY, ACT_STASH_POP, ACT_STASH_DROP};
static const char *commit_menu[] = {"Show commit"};
static const Act commit_acts[] = {ACT_COMMIT_SHOW};
static const char *pull_menu[] = {"Pull (fast-forward only)", "Pull with rebase"};
static const Act pull_acts[] = {ACT_PULL, ACT_PULL_REBASE};
static const char *stash_add_menu[] = {"Stash tracked changes…", "Stash including untracked files…"};
static const Act stash_add_acts[] = {ACT_STASH_SAVE, ACT_STASH_UNTRACKED};
static const char *submodule_add_menu[] = {"Add submodule…", "Update all, recursively", "Sync all URLs"};
static const Act submodule_add_acts[] = {ACT_ADD_SUBMODULE, ACT_UPDATE_SUBMODULES, ACT_SYNC_SUBMODULES};
#define MENU_SIZE(items) ((int)(sizeof(items) / sizeof((items)[0])))

static void perform(Zist_GitView *view, Act act, const char *text);

/* ---- Helpers ---- */

/** Copy a string, or return NULL for NULL. */
static char *copy(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *result = malloc(size);
    if (result) memcpy(result, text, size);
    return result;
}

/** Return the last '/'-separated component of a path. */
static const char *basename_of(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    if (backslash > slash) slash = backslash;
    return slash && slash[1] ? slash + 1 : path;
}

/** Free a list of actions. */
static void free_actions(Action **list)
{
    while (*list) {
        Action *action = *list;
        *list = action->next;
        free(action);
    }
}

/** Allocate an action for the current layout. */
static Action *action(Zist_GitView *view, Action **list, Act act, const Act *menu, const char *text)
{
    size_t length = text ? strlen(text) : 0;
    Action *result = malloc(sizeof(*result) + length + 1);
    if (!result) return NULL;
    *result = (Action){.next = *list, .view = view, .act = act, .menu = menu};
    memcpy(result->text, text ? text : "", length + 1);
    *list = result;
    return result;
}

/** Run a clicked action. */
static void clicked(Ca_Button *button, void *context)
{
    (void)button;
    Action *target = context;
    perform(target->view, target->act, target->text);
}

/** Run a context-menu action. */
static void menu_selected(int item, void *context)
{
    Action *target = context;
    if (item >= 0) perform(target->view, target->menu[item], target->text);
}

/** Redraw what depends on the repository. */
static void invalidate(Zist_GitView *view)
{
    if (view->header) ca_div_invalidate(view->header);
    if (view->list) ca_div_invalidate(view->list);
    ca_instance_request_frame_after(view->instance, 0);
}

/** Draw an icon button with a tooltip and optional context menu. */
static Ca_Button *tool(Zist_GitView *view, Action **list, const char *icon, const char *tip, const char *style, Act act,
                       const char *text, const char **menu, const Act *acts, int menu_count)
{
    Action *target = action(view, list, act, acts, text);
    if (!target) return NULL;
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.text = icon, .style = style, .on_click = clicked, .click_data = target});
    ca_btn_end();
    if (tip) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = tip});
    if (menu) ca_context_menu(&(Ca_CtxMenuDesc){.items = menu, .item_count = menu_count, .on_select = menu_selected,
                                                .select_data = target});
    return button;
}

/** Draw a labeled button. */
static Ca_Button *button(Zist_GitView *view, Action **list, const char *label, const char *style, Act act)
{
    Action *target = action(view, list, act, NULL, NULL);
    if (!target) return NULL;
    Ca_Button *result = ca_btn_begin(&(Ca_BtnDesc){.text = label, .style = style, .on_click = clicked,
                                                   .click_data = target});
    ca_btn_end();
    return result;
}

/* ---- Dialogs ---- */

static const char *dialog_result(bool confirmed, const char *text, void *context);

/** Forget the open dialog's subject. */
static void clear_ask(Zist_GitView *view)
{
    free(view->ask.text);
    free(view->ask.extra);
    view->ask.text = view->ask.extra = NULL;
    view->ask.kind = ASK_NONE;
    view->ask.unsaved = 0;
    view->ask.unsaved_revision = 0;
}

/** Commit drafts belong to the repository in which they were written. */
static void clear_commit_draft(Zist_GitView *view)
{
    free(view->message);
    view->message = NULL;
    view->amend = false;
    view->commit_pending = false;
    if (view->commit_box) ca_div_invalidate(view->commit_box);
}

/** Show a dialog that belongs to the view, remembering what it is about. */
static bool ask(Zist_GitView *view, AskKind kind, const Zist_DialogDesc *desc)
{
    if (view->ask.kind != ASK_NONE) return false;
    view->ask.kind = kind;
    Zist_DialogDesc shown = *desc;
    shown.on_result = dialog_result;
    shown.context = view;
    if (!shown.cancel) shown.cancel = "Cancel";
    if (zist_dialog_show(view->dialogs, &shown)) return true;
    clear_ask(view);
    view->notice = "Could not open the dialog";
    invalidate(view);
    return false;
}

/** Submit a request, reporting a rejection in the pane. Returns the rejection, or NULL. */
static const char *send(Zist_GitView *view, Zist_GitAction action, const char *text, const char *extra, bool flag)
{
    const char *error = NULL;
    view->notice = NULL;
    if (!zist_git_request(view->git, &(Zist_GitRequest){.action = action, .text = text, .extra = extra, .flag = flag},
                          &error)) {
        view->notice = error;
        invalidate(view);
        return error ? error : "Git could not do that";
    }
    if (action == ZIST_GIT_COMMIT) view->commit_pending = true;
    return NULL;
}

/** Report whether a command can change files in the working tree. */
static bool changes_files(Zist_GitAction action)
{
    switch (action) {
    case ZIST_GIT_DISCARD: case ZIST_GIT_DISCARD_ALL: case ZIST_GIT_RESOLVE: case ZIST_GIT_ABORT: case ZIST_GIT_CONTINUE:
    case ZIST_GIT_PULL: case ZIST_GIT_SWITCH: case ZIST_GIT_STASH: case ZIST_GIT_STASH_APPLY: case ZIST_GIT_STASH_POP:
    case ZIST_GIT_SUBMODULE_UPDATE: case ZIST_GIT_SUBMODULE_UPDATE_ALL: case ZIST_GIT_SUBMODULE_DEINIT:
    case ZIST_GIT_SUBMODULE_REMOVE:
        return true;
    default:
        return false;
    }
}

/** Read a stable unsaved-file state before a command that can replace files. */
static bool unsaved_state(Zist_GitView *view, Zist_GitAction action, size_t *count, uint64_t *revision)
{
    *count = 0;
    *revision = 0;
    if (!changes_files(action)) return true;
    const char *root = zist_git_snapshot(view->git)->location.root;
    return root && view->callbacks.unsaved &&
           view->callbacks.unsaved(root, count, revision, view->callbacks.context);
}

/**
 * Submit a request, first asking for confirmation when it is destructive or when open files have unsaved edits
 * that Git might change underneath.
 */
static void guarded(Zist_GitView *view, Zist_GitAction action, const char *text, const char *extra, bool flag,
                    const Zist_DialogDesc *confirm)
{
    size_t unsaved = 0;
    uint64_t unsaved_revision = 0;
    if (!unsaved_state(view, action, &unsaved, &unsaved_revision)) {
        view->notice = "Could not check unsaved files. Try again.";
        invalidate(view);
        return;
    }
    if (!confirm && !unsaved) {
        send(view, action, text, extra, flag);
        return;
    }
    char detail[160] = "";
    if (unsaved) {
        snprintf(detail, sizeof(detail), unsaved == 1 ? "1 open file has unsaved edits. Save it first: if Git changes "
                 "it on disk, Zist will not save over the new version." : "%zu open files have unsaved edits. Save them "
                 "first: if Git changes them on disk, Zist will not save over the new versions.", unsaved);
    }
    Zist_DialogDesc desc = confirm ? *confirm : (Zist_DialogDesc){
        .title = "Unsaved files", .heading = "Continue with unsaved files?",
        .message = "This Git command can change files in the working tree.", .confirm = "Continue", .cancel = "Cancel",
    };
    if (!desc.cancel) desc.cancel = "Cancel";
    if (unsaved) desc.detail = detail;
    if (view->ask.kind != ASK_NONE) return;
    view->ask.action = action;
    view->ask.flag = flag;
    view->ask.unsaved = unsaved;
    view->ask.unsaved_revision = unsaved_revision;
    view->ask.text = copy(text);
    view->ask.extra = copy(extra);
    if ((text && !view->ask.text) || (extra && !view->ask.extra)) {
        clear_ask(view);
        return;
    }
    ask(view, ASK_CONFIRM, &desc);
}

/** Show a text prompt. */
static void prompt(Zist_GitView *view, AskKind kind, const char *title, const char *heading, const char *message,
                   const char *placeholder, const char *text, const char *confirm)
{
    ask(view, kind, &(Zist_DialogDesc){.title = title, .heading = heading, .message = message, .prompt = true,
                                       .placeholder = placeholder, .text = text, .confirm = confirm, .cancel = "Cancel",
                                       .max_length = 1024});
}

/** Apply a dialog's answer. A rejected entry keeps the prompt open with the reason. */
static const char *dialog_result(bool confirmed, const char *text, void *context)
{
    Zist_GitView *view = context;
    AskKind kind = view->ask.kind;
    if (!confirmed) {
        clear_ask(view);
        return NULL;
    }
    const char *error = NULL;
    switch (kind) {
    case ASK_CONFIRM: {
        size_t unsaved = 0;
        uint64_t unsaved_revision = 0;
        bool checked = unsaved_state(view, view->ask.action, &unsaved, &unsaved_revision);
        if (!checked || unsaved != view->ask.unsaved || unsaved_revision != view->ask.unsaved_revision) {
            clear_ask(view);
            view->notice = checked ? "Open files changed while the dialog was open. Review unsaved edits and try again." :
                                     "Could not check unsaved files. Try again.";
            invalidate(view);
            return NULL;
        }
        char *ask_text = view->ask.text, *ask_extra = view->ask.extra;
        view->ask.text = view->ask.extra = NULL;
        Zist_GitAction action = view->ask.action;
        bool flag = view->ask.flag;
        clear_ask(view);
        send(view, action, ask_text, ask_extra, flag);
        free(ask_text);
        free(ask_extra);
        return NULL;
    }
    case ASK_BRANCH:
        if ((error = send(view, ZIST_GIT_CREATE_BRANCH, text, NULL, false))) return error;
        break;
    case ASK_STASH: {
        bool untracked = view->stash_untracked;
        clear_ask(view);
        guarded(view, ZIST_GIT_STASH, text, NULL, untracked, NULL);
        return NULL;
    }
    case ASK_REMOTE_NAME:
        if (!text || !*text || text[0] == '-' || strpbrk(text, " \t/\\")) return "Enter a name without spaces or slashes";
        {
            char *name = copy(text);
            clear_ask(view);
            view->ask.text = name;
            char heading[NAME_LIMIT + 32];
            snprintf(heading, sizeof(heading), "URL for “%s”", name ? name : "");
            prompt(view, ASK_REMOTE_URL, "Add remote", heading, "A URL such as https://… or git@host:path, or a "
                   "local path.", "Remote URL", NULL, "Add remote");
            if (view->ask.kind != ASK_REMOTE_URL) free(name);
        }
        return NULL;
    case ASK_REMOTE_URL:
        if ((error = send(view, ZIST_GIT_REMOTE_ADD, view->ask.text, text, false))) return error;
        break;
    case ASK_SUBMODULE_URL:
        if (!text || !*text) return "Enter the URL of the repository to add";
        {
            char *url = copy(text);
            char *folder = url ? zist_git_clone_folder(url) : NULL;
            clear_ask(view);
            view->ask.text = url;
            prompt(view, ASK_SUBMODULE_PATH, "Add submodule", "Folder for the submodule",
                   "A path inside this repository. Git clones the submodule there and stages it.", "Folder",
                   folder, "Add submodule");
            if (view->ask.kind != ASK_SUBMODULE_PATH) free(url);
            free(folder);
        }
        return NULL;
    case ASK_SUBMODULE_PATH:
        if ((error = send(view, ZIST_GIT_SUBMODULE_ADD, view->ask.text, text, false))) return error;
        break;
    case ASK_CLONE_URL:
        if (!text || !*text) return "Enter the URL of the repository to clone";
        {
            char *url = copy(text);
            char *folder = url ? zist_git_clone_folder(url) : NULL;
            clear_ask(view);
            view->ask.text = url;
            prompt(view, ASK_CLONE_FOLDER, "Clone repository", "Folder for the clone",
                   "A new folder inside the project. Leave empty to clone into the project folder itself, which must "
                   "be empty.", "Folder name", folder, "Clone");
            if (view->ask.kind != ASK_CLONE_FOLDER) free(url);
            free(folder);
        }
        return NULL;
    case ASK_CLONE_FOLDER:
        if ((error = send(view, ZIST_GIT_CLONE, view->ask.text, text, false))) return error;
        break;
    case ASK_OPEN_CLONE:
        if (view->clone_path && view->callbacks.open_folder) {
            view->callbacks.open_folder(view->clone_path, view->callbacks.context);
        }
        break;
    case ASK_NONE:
        break;
    }
    clear_ask(view);
    return NULL;
}

/* ---- Actions ---- */

/** Ask before a destructive command, naming its subject. */
static void confirm(Zist_GitView *view, Zist_GitAction action, const char *text, bool flag, const char *title,
                    const char *pattern, const char *message, const char *label)
{
    char heading[NAME_LIMIT + 96];
    snprintf(heading, sizeof(heading), pattern, text ? basename_of(text) : "");
    guarded(view, action, text, NULL, flag, &(Zist_DialogDesc){
        .title = title, .heading = heading, .message = message, .confirm = label, .danger = true});
}

/** Open a repository file in the central workspace. */
static void open_file(Zist_GitView *view, const char *path)
{
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(view->git);
    if (snapshot->location.root && view->callbacks.open_file) {
        view->callbacks.open_file(snapshot->location.root, path, view->callbacks.context);
    }
}

/** Find a submodule by path. */
static const Zist_GitSubmodule *find_submodule(Zist_GitView *view, const char *path)
{
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(view->git);
    for (size_t i = 0; i < snapshot->submodule_count; ++i) {
        if (!strcmp(snapshot->submodules[i].path, path)) return &snapshot->submodules[i];
    }
    return NULL;
}

/** Commit the message in the commit box. */
static void commit(Zist_GitView *view)
{
    send(view, ZIST_GIT_COMMIT, view->message ? view->message : "", NULL, view->amend);
}

static void perform(Zist_GitView *view, Act act, const char *text)
{
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(view->git);
    switch (act) {
    case ACT_NONE:
        break;
    case ACT_DIFF:
        send(view, ZIST_GIT_SHOW_DIFF, text, NULL, false);
        break;
    case ACT_DIFF_STAGED:
        send(view, ZIST_GIT_SHOW_DIFF, text, NULL, true);
        break;
    case ACT_STAGE:
        send(view, ZIST_GIT_STAGE, text, NULL, false);
        break;
    case ACT_UNSTAGE:
        send(view, ZIST_GIT_UNSTAGE, text, NULL, false);
        break;
    case ACT_DISCARD: {
        const Zist_GitFile *file = zist_git_find_file(view->git, text);
        bool untracked = file && file->kind == ZIST_GIT_UNTRACKED;
        confirm(view, ZIST_GIT_DISCARD, text, false, untracked ? "Delete file" : "Discard changes",
                untracked ? "Delete “%s”?" : "Discard changes to “%s”?",
                untracked ? "This untracked file is not in Git, so it cannot be recovered." :
                "Its unstaged changes are lost. Staged changes are kept.", untracked ? "Delete" : "Discard");
        break;
    }
    case ACT_OPEN:
        open_file(view, text);
        break;
    case ACT_BLAME:
        send(view, ZIST_GIT_BLAME, text, NULL, false);
        break;
    case ACT_OURS:
    case ACT_THEIRS:
        confirm(view, ZIST_GIT_RESOLVE, text, act == ACT_THEIRS, "Resolve conflict",
                act == ACT_THEIRS ? "Keep their version of “%s”?" : "Keep our version of “%s”?",
                "This replaces the file's conflict content with the chosen version and stages it. Edits to the "
                "conflicted file will be lost.", act == ACT_THEIRS ? "Keep theirs" : "Keep ours");
        break;
    case ACT_SUB_ENTER: {
        const Zist_GitSubmodule *submodule = find_submodule(view, text);
        if (submodule && submodule->state == ZIST_GIT_SUBMODULE_UNINITIALIZED) {
            view->notice = "Initialize this submodule before opening it";
            invalidate(view);
        } else if (!zist_git_enter_submodule(view->git, text)) {
            view->notice = "Could not open this submodule";
            invalidate(view);
        } else {
            clear_commit_draft(view);
            view->notice = NULL;
        }
        break;
    }
    case ACT_SUB_SHOW:
        send(view, ZIST_GIT_SHOW_SUBMODULE, text, NULL, false);
        break;
    case ACT_SUB_INIT:
    case ACT_SUB_UPDATE: {
        const Zist_GitSubmodule *submodule = find_submodule(view, text);
        bool init = act == ACT_SUB_INIT || (submodule && submodule->state == ZIST_GIT_SUBMODULE_UNINITIALIZED);
        if (submodule && submodule->state == ZIST_GIT_SUBMODULE_CHANGED) {
            confirm(view, ZIST_GIT_SUBMODULE_UPDATE, text, init, "Update submodule",
                    "Check out the recorded commit in “%s”?",
                    "The submodule is on a different commit than this repository records. Updating checks out the "
                    "recorded commit and leaves its HEAD detached; commits on its branch are kept.", "Update");
        } else {
            guarded(view, ZIST_GIT_SUBMODULE_UPDATE, text, NULL, init, NULL);
        }
        break;
    }
    case ACT_SUB_SYNC:
        send(view, ZIST_GIT_SUBMODULE_SYNC, text, NULL, false);
        break;
    case ACT_SUB_STAGE: {
        const Zist_GitSubmodule *submodule = find_submodule(view, text);
        if (submodule && submodule->parent != ZIST_GIT_NO_PARENT) {
            view->notice = "Open the submodule that contains this one to stage it";
            invalidate(view);
        } else {
            send(view, ZIST_GIT_STAGE, text, NULL, false);
        }
        break;
    }
    case ACT_SUB_DEINIT:
        confirm(view, ZIST_GIT_SUBMODULE_DEINIT, text, false, "Deinitialize submodule", "Deinitialize “%s”?",
                "Its files are removed from the working tree and it stays registered, so you can initialize it again. "
                "Git refuses if it has local changes.", "Deinitialize");
        break;
    case ACT_SUB_REMOVE:
        confirm(view, ZIST_GIT_SUBMODULE_REMOVE, text, false, "Remove submodule", "Remove “%s” from this repository?",
                "Git deletes its folder and its .gitmodules entry and stages the removal. Git refuses if it has local "
                "changes.", "Remove");
        break;
    case ACT_SWITCH:
        guarded(view, ZIST_GIT_SWITCH, text, NULL, false, NULL);
        break;
    case ACT_DELETE_BRANCH:
        confirm(view, ZIST_GIT_DELETE_BRANCH, text, false, "Delete branch", "Delete branch “%s”?",
                "Git refuses if the branch has commits that are not merged.", "Delete");
        break;
    case ACT_FORCE_DELETE:
        confirm(view, ZIST_GIT_DELETE_BRANCH, text, true, "Force delete branch", "Force delete branch “%s”?",
                "Commits only on this branch become unreachable and are eventually lost.", "Force delete");
        break;
    case ACT_REMOTE_REMOVE:
        confirm(view, ZIST_GIT_REMOTE_REMOVE, text, false, "Remove remote", "Remove remote “%s”?",
                "Its remote-tracking branches are deleted from this repository. The remote itself is not changed.",
                "Remove");
        break;
    case ACT_STASH_SHOW:
        send(view, ZIST_GIT_SHOW_STASH, text, NULL, false);
        break;
    case ACT_STASH_APPLY:
        guarded(view, ZIST_GIT_STASH_APPLY, text, NULL, false, NULL);
        break;
    case ACT_STASH_POP:
        confirm(view, ZIST_GIT_STASH_POP, text, false, "Pop stash", "Apply and remove %s?",
                "Git applies the saved changes and removes the stash if they apply successfully.", "Pop stash");
        break;
    case ACT_STASH_DROP:
        confirm(view, ZIST_GIT_STASH_DROP, text, false, "Drop stash", "Drop %s?",
                "The stashed changes are deleted and cannot be recovered from Zist.", "Drop");
        break;
    case ACT_COMMIT_SHOW:
        send(view, ZIST_GIT_SHOW_COMMIT, text, NULL, false);
        break;
    case ACT_TOGGLE: {
        int section = atoi(text);
        if (section >= 0 && section < SECTION_COUNT) view->collapsed[section] = !view->collapsed[section];
        invalidate(view);
        break;
    }
    case ACT_REFRESH:
        view->notice = NULL;
        zist_git_refresh(view->git);
        invalidate(view);
        break;
    case ACT_FETCH:
        send(view, ZIST_GIT_FETCH, NULL, NULL, false);
        break;
    case ACT_PULL:
    case ACT_PULL_REBASE:
        guarded(view, ZIST_GIT_PULL, NULL, NULL, act == ACT_PULL_REBASE, NULL);
        break;
    case ACT_PUSH:
        send(view, ZIST_GIT_PUSH, NULL, NULL, false);
        break;
    case ACT_STAGE_ALL:
        send(view, ZIST_GIT_STAGE_ALL, NULL, NULL, false);
        break;
    case ACT_UNSTAGE_ALL:
        send(view, ZIST_GIT_UNSTAGE_ALL, NULL, NULL, false);
        break;
    case ACT_DISCARD_ALL: {
        size_t count = 0;
        for (size_t i = 0; i < snapshot->status.file_count; ++i) {
            const Zist_GitFile *file = &snapshot->status.files[i];
            if (file->kind == ZIST_GIT_UNTRACKED ||
                (file->kind != ZIST_GIT_UNMERGED && !file->submodule && file->unstaged != '.')) ++count;
        }
        char heading[96];
        snprintf(heading, sizeof(heading), count == 1 ? "Discard changes to 1 file?" : "Discard changes to %zu files?",
                 count);
        guarded(view, ZIST_GIT_DISCARD_ALL, NULL, NULL, false, &(Zist_DialogDesc){
            .title = "Discard all changes", .heading = heading,
            .message = "Unstaged changes are lost and untracked files are deleted. Staged changes are kept.",
            .confirm = "Discard all", .danger = true});
        break;
    }
    case ACT_NEW_BRANCH:
        prompt(view, ASK_BRANCH, "New branch", "New branch", "Created from the current commit and checked out. Your "
               "changes come with you.", "Branch name", NULL, "Create branch");
        break;
    case ACT_ADD_REMOTE:
        prompt(view, ASK_REMOTE_NAME, "Add remote", "Add a remote", "A short name for the remote repository.",
               "Remote name", snapshot->remote_count ? NULL : "origin", "Next");
        break;
    case ACT_STASH_SAVE:
    case ACT_STASH_UNTRACKED:
        view->stash_untracked = act == ACT_STASH_UNTRACKED;
        prompt(view, ASK_STASH, "Stash changes", view->stash_untracked ? "Stash changes and untracked files" :
               "Stash changes", "Your changes are saved and the working tree returns to the last commit. Add an "
               "optional message.", "Message (optional)", NULL, "Stash");
        break;
    case ACT_ADD_SUBMODULE:
        prompt(view, ASK_SUBMODULE_URL, "Add submodule", "Add a submodule", "The URL or path of the repository to add.",
               "Repository URL", NULL, "Next");
        break;
    case ACT_UPDATE_SUBMODULES:
        guarded(view, ZIST_GIT_SUBMODULE_UPDATE_ALL, NULL, NULL, false, NULL);
        break;
    case ACT_SYNC_SUBMODULES:
        send(view, ZIST_GIT_SUBMODULE_SYNC, NULL, NULL, false);
        break;
    case ACT_INIT:
        send(view, ZIST_GIT_INIT, NULL, NULL, false);
        break;
    case ACT_CLONE:
        prompt(view, ASK_CLONE_URL, "Clone repository", "Clone a repository", "The URL or path of the repository. "
               "Submodules are cloned too.", "Repository URL", NULL, "Next");
        break;
    case ACT_LEAVE:
        view->notice = NULL;
        zist_git_leave_submodule(view->git);
        clear_commit_draft(view);
        break;
    case ACT_CANCEL:
        zist_git_cancel(view->git);
        break;
    case ACT_DISMISS:
        view->notice = NULL;
        zist_git_dismiss(view->git);
        invalidate(view);
        break;
    case ACT_ABORT:
        guarded(view, ZIST_GIT_ABORT, NULL, NULL, false, &(Zist_DialogDesc){
            .title = "Abort", .heading = "Abort the operation in progress?",
            .message = "The branch returns to where it was before it started, and conflict resolutions are lost.",
            .confirm = "Abort", .danger = true});
        break;
    case ACT_CONTINUE:
        guarded(view, ZIST_GIT_CONTINUE, NULL, NULL, false, NULL);
        break;
    case ACT_COMMIT:
        commit(view);
        break;
    case ACT_AMEND:
        view->amend = !view->amend;
        if (view->commit_box) ca_div_invalidate(view->commit_box);
        break;
    }
}

/* ---- Pane ---- */

/** Describe HEAD: the branch, a detached commit, or an unborn branch. */
static void head_label(const Zist_GitStatus *status, char *label, size_t size)
{
    if (status->detached) snprintf(label, size, "detached at %.8s", status->oid ? status->oid : "?");
    else if (status->unborn) snprintf(label, size, "%s · no commits yet", status->branch ? status->branch : "?");
    else snprintf(label, size, "%s", status->branch ? status->branch : "?");
}

/** Draw a message strip with an optional dismiss button. */
static void banner(Zist_GitView *view, const char *text, const char *style, bool dismiss)
{
    ca_div_begin(&(Ca_DivDesc){.style = style});
    ca_text(&(Ca_TextDesc){.text = text, .wrap = true, .style = "zist-git-banner-text"});
    if (dismiss) tool(view, &view->header_actions, CA_ICON_NF_COD_CLOSE, "Dismiss", "zist-git-tool", ACT_DISMISS, NULL, NULL, NULL, 0);
    ca_div_end();
}

/** Return what an operation in progress is called. */
static const char *operation_name(Zist_GitOperation operation)
{
    switch (operation) {
    case ZIST_GIT_MERGING: return "Merge in progress. Resolve conflicts, stage them, then continue.";
    case ZIST_GIT_REBASING: return "Rebase in progress. Resolve conflicts, stage them, then continue.";
    case ZIST_GIT_APPLYING: return "Patch application in progress.";
    case ZIST_GIT_CHERRY_PICKING: return "Cherry-pick in progress. Resolve conflicts, stage them, then continue.";
    case ZIST_GIT_REVERTING: return "Revert in progress. Resolve conflicts, stage them, then continue.";
    case ZIST_GIT_BISECTING: return "Bisect in progress.";
    default: return NULL;
    }
}

/** Build the pane header: title, sync buttons, the repository and branch, and status messages. */
static void build_header(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GitView *view = context;
    Zist_Git *git = view->git;
    Zist_GitState state = zist_git_state(git);
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(git);
    free_actions(&view->header_actions);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-title-row"});
    ca_text(&(Ca_TextDesc){.text = "Source Control", .style = "zist-nav-title"});
    if (state == ZIST_GIT_STATE_READY) {
        tool(view, &view->header_actions, CA_ICON_NF_COD_CHECK, "Commit staged changes", "zist-button icon", ACT_COMMIT, NULL,
             NULL, NULL, 0);
        tool(view, &view->header_actions, CA_ICON_NF_COD_GIT_FETCH, "Fetch from all remotes", "zist-button icon", ACT_FETCH,
             NULL, NULL, NULL, 0);
        tool(view, &view->header_actions, CA_ICON_NF_COD_REPO_PULL, "Pull (fast-forward only). Right-click to rebase instead.",
             "zist-button icon", ACT_PULL, NULL, pull_menu, pull_acts, MENU_SIZE(pull_menu));
        tool(view, &view->header_actions, CA_ICON_NF_COD_REPO_PUSH, "Push", "zist-button icon", ACT_PUSH, NULL, NULL, NULL, 0);
    }
    tool(view, &view->header_actions, CA_ICON_NF_COD_REFRESH, "Refresh", "zist-button icon", ACT_REFRESH, NULL, NULL, NULL, 0);
    ca_div_end();

    size_t depth = 0;
    const char *const *trail = zist_git_trail(git, &depth);
    if (depth) {
        char label[NAME_LIMIT + 32];
        const char *parent = depth > 1 ? basename_of(trail[depth - 2]) : basename_of(zist_git_project(git));
        snprintf(label, sizeof(label), "%s  Back to %s", CA_ICON_NF_COD_ARROW_LEFT, parent);
        ca_div_begin(&(Ca_DivDesc){.style = "zist-git-repo"});
        Ca_Button *back = button(view, &view->header_actions, label, "zist-git-back", ACT_LEAVE);
        ca_tooltip_for_widget(back, &(Ca_TooltipDesc){.text = "Return to the repository that contains this submodule"});
        ca_div_end();
    }
    if (state == ZIST_GIT_STATE_READY) {
        const Zist_GitStatus *status = &snapshot->status;
        ca_div_begin(&(Ca_DivDesc){.style = "zist-git-repo"});
        ca_text(&(Ca_TextDesc){.text = depth ? CA_ICON_NF_COD_FILE_SUBMODULE : CA_ICON_NF_COD_REPO,
                               .style = "zist-git-icon"});
        Ca_Label *name = ca_text(&(Ca_TextDesc){.text = basename_of(snapshot->location.root),
                                                .style = "zist-git-repo-name"});
        ca_tooltip_for_widget(name, &(Ca_TooltipDesc){.text = snapshot->location.root});
        char head[NAME_LIMIT + 48];
        head_label(status, head, sizeof(head));
        Ca_Label *branch = ca_text(&(Ca_TextDesc){.text = head, .style = "zist-git-branch"});
        char upstream[NAME_LIMIT + 32];
        snprintf(upstream, sizeof(upstream), "%s", status->upstream ? status->upstream : "No upstream branch");
        ca_tooltip_for_widget(branch, &(Ca_TooltipDesc){.text = upstream});
        if (status->tracking && (status->ahead || status->behind)) {
            char sync[48];
            snprintf(sync, sizeof(sync), "↑%d ↓%d", status->ahead, status->behind);
            Ca_Label *counts = ca_text(&(Ca_TextDesc){.text = sync, .style = "zist-git-sync"});
            ca_tooltip_for_widget(counts, &(Ca_TooltipDesc){.text = "Commits to push ↑ and to pull ↓"});
        } else if (status->upstream && !status->tracking) {
            ca_text(&(Ca_TextDesc){.text = "upstream gone", .style = "zist-git-badge warn"});
        }
        if (snapshot->location.worktree) {
            Ca_Label *badge = ca_text(&(Ca_TextDesc){.text = "worktree", .style = "zist-git-badge muted"});
            ca_tooltip_for_widget(badge, &(Ca_TooltipDesc){.text = "A linked worktree that shares another checkout's "
                                                                   "repository"});
        }
        ca_div_end();
        if (snapshot->location.prefix && *snapshot->location.prefix && !depth) {
            char note[NAME_LIMIT * 2];
            snprintf(note, sizeof(note), "The project is the %s folder of this repository; paths are relative to its root.",
                     snapshot->location.prefix);
            ca_text(&(Ca_TextDesc){.text = note, .wrap = true, .style = "zist-git-detail"});
        }
    }

    bool cancellable = false;
    const char *activity = zist_git_activity(git, &cancellable);
    if (activity) {
        char label[160];
        snprintf(label, sizeof(label), "%s…", activity);
        ca_div_begin(&(Ca_DivDesc){.style = "zist-git-banner info"});
        ca_text(&(Ca_TextDesc){.text = label, .style = "zist-git-banner-text"});
        if (cancellable) button(view, &view->header_actions, "Cancel", "zist-button", ACT_CANCEL);
        ca_div_end();
    }
    bool failed = false;
    const char *message = zist_git_message(git, &failed);
    if (view->notice) banner(view, view->notice, "zist-git-banner error", true);
    else if (message && !activity) banner(view, message, failed ? "zist-git-banner error" : "zist-git-banner info", true);
    const char *problem = zist_git_problem(git);
    if (state == ZIST_GIT_STATE_READY && problem) banner(view, problem, "zist-git-banner", false);
    const char *operation = state == ZIST_GIT_STATE_READY ? operation_name(snapshot->operation) : NULL;
    if (operation) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-git-banner"});
        ca_text(&(Ca_TextDesc){.text = operation, .wrap = true, .style = "zist-git-banner-text"});
        if (snapshot->operation != ZIST_GIT_BISECTING) {
            button(view, &view->header_actions, "Continue", "zist-button primary", ACT_CONTINUE);
        }
        button(view, &view->header_actions, "Abort…", "zist-button danger", ACT_ABORT);
        ca_div_end();
    }
}

/** Retain the commit message as it is typed. */
static void message_changed(Ca_TextInput *input, void *context)
{
    Zist_GitView *view = context;
    free(view->message);
    view->message = copy(ca_input_text(input));
}

/** Build the commit message box, shown only for a ready repository. */
static void build_commit(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GitView *view = context;
    free_actions(&view->commit_actions);
    if (zist_git_state(view->git) != ZIST_GIT_STATE_READY) return;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-commit"});
    ca_reconcile_key("commit-message");
    ca_input(&(Ca_InputDesc){.text = view->message ? view->message : "", .multiline = true, .max_length = 16384,
        .placeholder = view->amend ? "Message (empty keeps the last commit's)" : "Commit message",
        .style = "zist-input zist-git-message", .on_change = message_changed, .change_data = view});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-commit-row"});
    Action *target = action(view, &view->commit_actions, ACT_COMMIT, NULL, NULL);
    if (target) {
        Ca_Button *commit_button = ca_btn_begin(&(Ca_BtnDesc){
            .text = view->amend ? CA_ICON_NF_COD_CHECK "  Amend" : CA_ICON_NF_COD_CHECK "  Commit",
            .style = "zist-button primary", .on_click = clicked, .click_data = target});
        ca_btn_end();
        ca_tooltip_for_widget(commit_button, &(Ca_TooltipDesc){.text = view->amend ?
            "Replace the last commit with the staged changes and this message" : "Commit the staged changes"});
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-grow"});
    ca_div_end();
    target = action(view, &view->commit_actions, ACT_AMEND, NULL, NULL);
    if (target) {
        Ca_Button *amend = ca_btn_begin(&(Ca_BtnDesc){.text = view->amend ? CA_ICON_NF_COD_CHECK "  Amend" : "Amend",
            .style = view->amend ? "zist-button primary" : "zist-button", .on_click = clicked, .click_data = target});
        ca_btn_end();
        ca_tooltip_for_widget(amend, &(Ca_TooltipDesc){.text = "Amend the last commit instead of creating a new one"});
    }
    ca_div_end();
    ca_div_end();
}

/** Draw a collapsible section heading with its tools. Returns whether the section is expanded. */
static bool section(Zist_GitView *view, Section id, const char *title, size_t count)
{
    char key[16], label[64];
    snprintf(key, sizeof(key), "%d", (int)id);
    snprintf(label, sizeof(label), "%s  %zu", title, count);
    ca_reconcile_key(title);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-section"});
    Action *target = action(view, &view->list_actions, ACT_TOGGLE, NULL, key);
    if (target) {
        ca_btn_begin(&(Ca_BtnDesc){.style = "zist-git-section-toggle", .on_click = clicked, .click_data = target});
        ca_text(&(Ca_TextDesc){.text = view->collapsed[id] ? CA_ICON_NF_COD_CHEVRON_RIGHT : CA_ICON_NF_COD_CHEVRON_DOWN,
                               .style = "zist-git-chevron"});
        ca_text(&(Ca_TextDesc){.text = label, .style = "zist-git-section-title"});
        ca_btn_end();
    }
    return !view->collapsed[id];
}

/** Draw a hint below a section. */
static void hint(const char *text)
{
    ca_text(&(Ca_TextDesc){.text = text, .wrap = true, .style = "zist-git-empty"});
}

/** Return the letter shown for a file. */
static char file_letter(const Zist_GitFile *file, bool staged)
{
    if (file->kind == ZIST_GIT_UNTRACKED) return 'U';
    if (file->kind == ZIST_GIT_UNMERGED) return '!';
    char letter = staged ? file->staged : file->unstaged;
    return letter == '.' ? ' ' : letter;
}

/** Draw one file row: status letter, name, folder, and inline tools. */
static void file_row(Zist_GitView *view, const Zist_GitFile *file, Section id)
{
    bool staged = id == SECTION_STAGED;
    bool untracked = file->kind == ZIST_GIT_UNTRACKED;
    const char **menu = id == SECTION_CONFLICTS ? conflict_menu : staged ? staged_menu : untracked ? untracked_menu : changed_menu;
    const Act *acts = id == SECTION_CONFLICTS ? conflict_acts : staged ? staged_acts : untracked ? untracked_acts : changed_acts;
    int count = id == SECTION_CONFLICTS ? MENU_SIZE(conflict_menu) : staged ? MENU_SIZE(staged_menu) :
                untracked ? MENU_SIZE(untracked_menu) : MENU_SIZE(changed_menu);
    Action *target = action(view, &view->list_actions, staged ? ACT_DIFF_STAGED : ACT_DIFF, acts, file->path);
    if (!target) return;
    char key[24 + 4096];
    snprintf(key, sizeof(key), "%d:%s", (int)id, file->path);
    ca_reconcile_key(key);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-row", .height = 24});
    Ca_Button *main = ca_btn_begin(&(Ca_BtnDesc){.style = "zist-git-row-main", .height = 24, .on_click = clicked,
                                                 .click_data = target});
    char letter[2] = {file_letter(file, staged), '\0'};
    char letter_style[32];
    snprintf(letter_style, sizeof(letter_style), "zist-git-status %c", letter[0] == '!' ? 'U' : letter[0]);
    ca_text(&(Ca_TextDesc){.text = letter, .style = letter_style});
    if (file->submodule) ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_FILE_SUBMODULE, .style = "zist-git-icon"});
    const char *name = basename_of(file->path);
    ca_text(&(Ca_TextDesc){.text = name, .style = "zist-git-name"});
    char folder[4096] = "";
    if (name != file->path) snprintf(folder, sizeof(folder), "%.*s", (int)(name - file->path - 1), file->path);
    if (file->original && staged) {
        char from[4200];
        snprintf(from, sizeof(from), "← %s", file->original);
        ca_text(&(Ca_TextDesc){.text = from, .style = "zist-git-dir"});
    } else {
        ca_text(&(Ca_TextDesc){.text = folder, .style = "zist-git-dir"});
    }
    ca_btn_end();
    ca_context_menu(&(Ca_CtxMenuDesc){.items = menu, .item_count = count, .on_select = menu_selected, .select_data = target});
    if (file->submodule && !staged) {
        char tip[160];
        snprintf(tip, sizeof(tip), "Submodule%s%s%s", file->submodule_commit ? " · new commit checked out" : "",
                 file->submodule_modified ? " · modified content" : "", file->submodule_untracked ? " · untracked content" : "");
        ca_tooltip_for_widget(main, &(Ca_TooltipDesc){.text = tip});
    } else {
        ca_tooltip_for_widget(main, &(Ca_TooltipDesc){.text = file->path});
    }
    if (id != SECTION_CONFLICTS) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_GO_TO_FILE, "Open file", "zist-git-tool", ACT_OPEN, file->path, NULL,
             NULL, 0);
    }
    if (staged) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_REMOVE, "Unstage", "zist-git-tool", ACT_UNSTAGE, file->path, NULL,
             NULL, 0);
    } else if (id == SECTION_CONFLICTS) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_GO_TO_FILE, "Open file to edit the conflict", "zist-git-tool",
             ACT_OPEN, file->path, NULL, NULL, 0);
        tool(view, &view->list_actions, CA_ICON_NF_COD_CHECK, "Mark resolved (stage)", "zist-git-tool", ACT_STAGE, file->path,
             NULL, NULL, 0);
    } else {
        if (!file->submodule) {
            tool(view, &view->list_actions, CA_ICON_NF_COD_DISCARD, untracked ? "Delete file" : "Discard changes",
                 "zist-git-tool", ACT_DISCARD, file->path, NULL, NULL, 0);
        }
        tool(view, &view->list_actions, CA_ICON_NF_COD_ADD, "Stage", "zist-git-tool", ACT_STAGE, file->path, NULL, NULL, 0);
    }
    ca_div_end();
}

/** Draw the files of one status section. */
static void file_section(Zist_GitView *view, Section id, const char *title)
{
    const Zist_GitStatus *status = &zist_git_snapshot(view->git)->status;
    size_t count = 0;
    for (size_t i = 0; i < status->file_count; ++i) {
        const Zist_GitFile *file = &status->files[i];
        bool member = id == SECTION_CONFLICTS ? file->kind == ZIST_GIT_UNMERGED :
                      id == SECTION_STAGED ? file->kind != ZIST_GIT_UNMERGED && file->kind != ZIST_GIT_UNTRACKED &&
                                             file->staged != '.' :
                      file->kind == ZIST_GIT_UNTRACKED || (file->kind != ZIST_GIT_UNMERGED && file->unstaged != '.');
        if (member) ++count;
    }
    if (id == SECTION_CONFLICTS && !count) return;
    bool open = section(view, id, title, count);
    if (id == SECTION_STAGED && count) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_REMOVE, "Unstage all", "zist-button icon", ACT_UNSTAGE_ALL, NULL, NULL,
             NULL, 0);
    } else if (id == SECTION_CHANGES && count) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_DISCARD, "Discard all changes", "zist-button icon", ACT_DISCARD_ALL,
             NULL, NULL, NULL, 0);
        tool(view, &view->list_actions, CA_ICON_NF_COD_ADD, "Stage all changes", "zist-button icon", ACT_STAGE_ALL, NULL, NULL,
             NULL, 0);
    }
    ca_div_end();
    if (!open) return;
    size_t shown = 0;
    for (size_t i = 0; i < status->file_count && shown < FILE_ROW_LIMIT; ++i) {
        const Zist_GitFile *file = &status->files[i];
        bool member = id == SECTION_CONFLICTS ? file->kind == ZIST_GIT_UNMERGED :
                      id == SECTION_STAGED ? file->kind != ZIST_GIT_UNMERGED && file->kind != ZIST_GIT_UNTRACKED &&
                                             file->staged != '.' :
                      file->kind == ZIST_GIT_UNTRACKED || (file->kind != ZIST_GIT_UNMERGED && file->unstaged != '.');
        if (!member) continue;
        file_row(view, file, id);
        ++shown;
    }
    if (count > shown) {
        char more[96];
        snprintf(more, sizeof(more), "and %zu more. Use Stage all, or a terminal, for the rest.", count - shown);
        hint(more);
    } else if (!count) {
        hint(id == SECTION_STAGED ? "Stage changes to include them in the next commit." : "No changes in the working tree.");
    }
}

/** Return the badge text and style for a submodule. */
static const char *submodule_badge(const Zist_GitSubmodule *submodule, const char **style)
{
    *style = "zist-git-badge warn";
    switch (submodule->state) {
    case ZIST_GIT_SUBMODULE_UNINITIALIZED:
        *style = "zist-git-badge muted";
        return "not initialized";
    case ZIST_GIT_SUBMODULE_CHANGED: return "new commit";
    case ZIST_GIT_SUBMODULE_CONFLICT:
        *style = "zist-git-badge danger";
        return "conflict";
    default:
        break;
    }
    if (submodule->modified) return "modified";
    if (submodule->untracked) return "untracked files";
    *style = "zist-git-badge";
    return "clean";
}

/** Draw one submodule: its path, state, branch, and recorded and checked-out commits. */
static void submodule_row(Zist_GitView *view, const Zist_GitSubmodule *submodule)
{
    bool initialized = submodule->state != ZIST_GIT_SUBMODULE_UNINITIALIZED;
    Action *target = action(view, &view->list_actions, initialized ? ACT_SUB_ENTER : ACT_SUB_INIT,
                            initialized ? submodule_acts : uninitialized_acts, submodule->path);
    if (!target) return;
    ca_reconcile_key(submodule->path);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-row", .height = 38});
    Ca_Button *main = ca_btn_begin(&(Ca_BtnDesc){.style = "zist-git-row-main", .height = 38, .on_click = clicked,
                                                 .click_data = target});
    if (submodule->depth) {
        ca_div_begin(&(Ca_DivDesc){.width = (float)(submodule->depth > 6 ? 6 : submodule->depth) * 12.0f});
        ca_div_end();
    }
    ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_FILE_SUBMODULE, .style = "zist-git-icon"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-text"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-line-row"});
    const char *relative = submodule->path;
    if (submodule->depth) relative = basename_of(submodule->path);
    ca_text(&(Ca_TextDesc){.text = relative, .style = "zist-git-name strong"});
    const char *style;
    const char *badge = submodule_badge(submodule, &style);
    ca_text(&(Ca_TextDesc){.text = badge, .style = style});
    ca_div_end();
    char detail[NAME_LIMIT + 96];
    const char *head = !initialized ? "" : submodule->branch ? submodule->branch : submodule->detached ? "detached" : "?";
    if (!initialized) {
        snprintf(detail, sizeof(detail), "records %.8s", submodule->recorded ? submodule->recorded : "?");
    } else if (submodule->state == ZIST_GIT_SUBMODULE_CHANGED) {
        snprintf(detail, sizeof(detail), "%s · at %.8s, records %.8s", head,
                 submodule->checked_out ? submodule->checked_out : "?", submodule->recorded ? submodule->recorded : "?");
    } else {
        snprintf(detail, sizeof(detail), "%s · %.8s%s%s%s", head, submodule->checked_out ? submodule->checked_out : "?",
                 submodule->describe ? " (" : "", submodule->describe ? submodule->describe : "",
                 submodule->describe ? ")" : "");
    }
    ca_text(&(Ca_TextDesc){.text = detail, .style = "zist-git-detail"});
    ca_div_end();
    ca_btn_end();
    ca_context_menu(&(Ca_CtxMenuDesc){.items = initialized ? submodule_menu : uninitialized_menu,
        .item_count = initialized ? MENU_SIZE(submodule_menu) : MENU_SIZE(uninitialized_menu),
        .on_select = menu_selected, .select_data = target});
    char tip[NAME_LIMIT * 4];
    snprintf(tip, sizeof(tip), "%s\n%s%s%s\n%s", submodule->path, submodule->url ? submodule->url : "No URL in .gitmodules",
             submodule->tracking_branch ? " · tracks " : "", submodule->tracking_branch ? submodule->tracking_branch : "",
             initialized ? "Click to open it as the selected repository. Right-click for more." :
             "Click to initialize and check it out. Right-click for more.");
    ca_tooltip_for_widget(main, &(Ca_TooltipDesc){.text = tip});
    if (initialized && submodule->state == ZIST_GIT_SUBMODULE_CHANGED) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_SYNC, "Update to the recorded commit", "zist-git-tool", ACT_SUB_UPDATE,
             submodule->path, NULL, NULL, 0);
    }
    if (!initialized) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_CLOUD_DOWNLOAD, "Initialize and update", "zist-git-tool", ACT_SUB_INIT,
             submodule->path, NULL, NULL, 0);
    } else {
        tool(view, &view->list_actions, CA_ICON_NF_COD_DIFF, "Show changes", "zist-git-tool", ACT_SUB_SHOW, submodule->path,
             NULL, NULL, 0);
    }
    ca_div_end();
}

/** Draw the submodule tree. */
static void submodule_section(Zist_GitView *view)
{
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(view->git);
    bool open = section(view, SECTION_SUBMODULES, "SUBMODULES", snapshot->submodule_count);
    tool(view, &view->list_actions, CA_ICON_NF_COD_ADD, "Add a submodule. Right-click to update or sync all.",
         "zist-button icon", ACT_ADD_SUBMODULE, NULL, submodule_add_menu, submodule_add_acts, MENU_SIZE(submodule_add_menu));
    if (snapshot->submodule_count) {
        tool(view, &view->list_actions, CA_ICON_NF_COD_SYNC, "Initialize and update every submodule, recursively",
             "zist-button icon", ACT_UPDATE_SUBMODULES, NULL, NULL, NULL, 0);
    }
    ca_div_end();
    if (!open) return;
    for (size_t i = 0; i < snapshot->submodule_count && i < LIST_ROW_LIMIT; ++i) submodule_row(view, &snapshot->submodules[i]);
    if (!snapshot->submodule_count) hint("No submodules. Add one to include another repository in this one.");
}

/** Draw a branch row. */
static void branch_row(Zist_GitView *view, const Zist_GitBranch *branch)
{
    Action *target = action(view, &view->list_actions, branch->current ? ACT_NONE : ACT_SWITCH,
                            branch->remote ? remote_branch_acts : branch_acts, branch->name);
    if (!target) return;
    ca_reconcile_key(branch->name);
    ca_div_begin(&(Ca_DivDesc){.style = branch->current ? "zist-git-row current" : "zist-git-row", .height = 24});
    Ca_Button *main = ca_btn_begin(&(Ca_BtnDesc){.style = "zist-git-row-main", .height = 24, .on_click = clicked,
                                                 .click_data = target});
    ca_text(&(Ca_TextDesc){.text = branch->remote ? CA_ICON_NF_COD_CLOUD : branch->current ? CA_ICON_NF_COD_CHECK :
                                   CA_ICON_NF_COD_GIT_COMMIT, .style = "zist-git-icon"});
    ca_text(&(Ca_TextDesc){.text = branch->name, .style = branch->current ? "zist-git-name strong" : "zist-git-name"});
    char detail[NAME_LIMIT + 32] = "";
    if (branch->track) snprintf(detail, sizeof(detail), "%s", branch->track);
    else if (branch->upstream) snprintf(detail, sizeof(detail), "→ %s", branch->upstream);
    ca_text(&(Ca_TextDesc){.text = detail, .style = "zist-git-dir"});
    ca_btn_end();
    ca_context_menu(&(Ca_CtxMenuDesc){.items = branch->remote ? remote_branch_menu : branch_menu,
        .item_count = branch->remote ? MENU_SIZE(remote_branch_menu) : MENU_SIZE(branch_menu),
        .on_select = menu_selected, .select_data = target});
    char tip[NAME_LIMIT * 3];
    snprintf(tip, sizeof(tip), "%s · %s%s", branch->oid ? branch->oid : "", branch->subject ? branch->subject : "",
             branch->current ? "" : branch->remote ? "\nClick to check it out as a local branch" : "\nClick to switch");
    ca_tooltip_for_widget(main, &(Ca_TooltipDesc){.text = tip});
    ca_div_end();
}

/** Draw local and remote branches. */
static void branch_sections(Zist_GitView *view)
{
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(view->git);
    size_t local = 0, remote = 0;
    for (size_t i = 0; i < snapshot->branch_count; ++i) {
        if (snapshot->branches[i].remote) ++remote;
        else ++local;
    }
    bool open = section(view, SECTION_BRANCHES, "BRANCHES", local);
    tool(view, &view->list_actions, CA_ICON_NF_COD_ADD, "New branch", "zist-button icon", ACT_NEW_BRANCH, NULL, NULL, NULL, 0);
    ca_div_end();
    if (open) {
        size_t shown = 0;
        for (size_t i = 0; i < snapshot->branch_count && shown < LIST_ROW_LIMIT; ++i) {
            if (snapshot->branches[i].remote) continue;
            branch_row(view, &snapshot->branches[i]);
            ++shown;
        }
        if (!local) hint(snapshot->status.unborn ? "Commit once to create the first branch." : "No local branches.");
    }
    if (!remote) return;
    open = section(view, SECTION_REMOTE_BRANCHES, "REMOTE BRANCHES", remote);
    ca_div_end();
    if (!open) return;
    size_t shown = 0;
    for (size_t i = 0; i < snapshot->branch_count && shown < LIST_ROW_LIMIT; ++i) {
        if (!snapshot->branches[i].remote) continue;
        branch_row(view, &snapshot->branches[i]);
        ++shown;
    }
}

/** Draw a two-line row: a title, a detail, and a click and menu target. */
static void detail_row(Zist_GitView *view, Act act, const Act *acts, const char **menu, int count, const char *subject,
                       const char *icon, const char *title, const char *detail, const char *tip)
{
    Action *target = action(view, &view->list_actions, act, acts, subject);
    if (!target) return;
    ca_reconcile_key(subject);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-git-row", .height = 38});
    Ca_Button *main = ca_btn_begin(&(Ca_BtnDesc){.style = "zist-git-row-main", .height = 38, .on_click = clicked,
                                                 .click_data = target});
    ca_text(&(Ca_TextDesc){.text = icon, .style = "zist-git-icon"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-text"});
    ca_text(&(Ca_TextDesc){.text = title, .style = "zist-git-name"});
    ca_text(&(Ca_TextDesc){.text = detail, .style = "zist-git-detail"});
    ca_div_end();
    ca_btn_end();
    ca_context_menu(&(Ca_CtxMenuDesc){.items = menu, .item_count = count, .on_select = menu_selected, .select_data = target});
    if (tip) ca_tooltip_for_widget(main, &(Ca_TooltipDesc){.text = tip});
    ca_div_end();
}

/** Draw remotes, stashes, and history. */
static void other_sections(Zist_GitView *view)
{
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(view->git);
    bool open = section(view, SECTION_REMOTES, "REMOTES", snapshot->remote_count);
    tool(view, &view->list_actions, CA_ICON_NF_COD_ADD, "Add remote", "zist-button icon", ACT_ADD_REMOTE, NULL, NULL, NULL, 0);
    ca_div_end();
    if (open) {
        for (size_t i = 0; i < snapshot->remote_count && i < LIST_ROW_LIMIT; ++i) {
            const Zist_GitRemote *remote = &snapshot->remotes[i];
            char tip[NAME_LIMIT * 6];
            snprintf(tip, sizeof(tip), "Fetch: %s\nPush: %s", remote->fetch_url ? remote->fetch_url : "",
                     remote->push_url ? remote->push_url : "");
            detail_row(view, ACT_NONE, remote_acts, remote_menu, MENU_SIZE(remote_menu), remote->name, CA_ICON_NF_COD_CLOUD,
                       remote->name, remote->fetch_url ? remote->fetch_url : "", tip);
        }
        if (!snapshot->remote_count) hint("No remotes. Add one to fetch, pull, and push.");
    }

    open = section(view, SECTION_STASHES, "STASHES", snapshot->stash_count);
    tool(view, &view->list_actions, CA_ICON_NF_COD_ARCHIVE, "Stash changes. Right-click to include untracked files.",
         "zist-button icon", ACT_STASH_SAVE, NULL, stash_add_menu, stash_add_acts, MENU_SIZE(stash_add_menu));
    ca_div_end();
    if (open) {
        for (size_t i = 0; i < snapshot->stash_count && i < LIST_ROW_LIMIT; ++i) {
            const Zist_GitStash *stash = &snapshot->stashes[i];
            char detail[NAME_LIMIT];
            snprintf(detail, sizeof(detail), "%s · %s", stash->ref, stash->date);
            detail_row(view, ACT_STASH_SHOW, stash_acts, stash_menu, MENU_SIZE(stash_menu), stash->ref,
                       CA_ICON_NF_COD_ARCHIVE, stash->message, detail, "Click to show. Right-click to apply, pop, or drop.");
        }
        if (!snapshot->stash_count) hint("No stashes.");
    }

    open = section(view, SECTION_HISTORY, "HISTORY", snapshot->commit_count);
    ca_div_end();
    if (open) {
        for (size_t i = 0; i < snapshot->commit_count && i < LIST_ROW_LIMIT; ++i) {
            const Zist_GitCommit *entry = &snapshot->commits[i];
            char detail[NAME_LIMIT * 2];
            snprintf(detail, sizeof(detail), "%s · %s · %s%s%s", entry->short_hash, entry->author, entry->date,
                     entry->refs ? " · " : "", entry->refs ? entry->refs : "");
            detail_row(view, ACT_COMMIT_SHOW, commit_acts, commit_menu, MENU_SIZE(commit_menu), entry->hash,
                       CA_ICON_NF_COD_GIT_COMMIT, entry->subject, detail, NULL);
        }
        if (!snapshot->commit_count) hint("No commits yet.");
    }
}

/** Build the scrolling list: changes, submodules, branches, remotes, stashes, and history; or a state message. */
static void build_list(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GitView *view = context;
    free_actions(&view->list_actions);
    Zist_GitState state = zist_git_state(view->git);
    if (state != ZIST_GIT_STATE_READY) {
        const char *problem = zist_git_problem(view->git);
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-state"});
        const char *text = state == ZIST_GIT_STATE_LOADING ? "Reading the repository…" :
                           problem ? problem : "This repository could not be read.";
        ca_text(&(Ca_TextDesc){.text = text, .wrap = true, .style = "zist-git-state-text"});
        ca_div_begin(&(Ca_DivDesc){.style = "zist-git-actions"});
        if (state == ZIST_GIT_STATE_NOT_REPOSITORY) {
            button(view, &view->list_actions, CA_ICON_NF_COD_REPO "  Initialize repository", "zist-button primary", ACT_INIT);
            button(view, &view->list_actions, CA_ICON_NF_COD_REPO_CLONE "  Clone…", "zist-button", ACT_CLONE);
        } else if (state != ZIST_GIT_STATE_LOADING) {
            button(view, &view->list_actions, CA_ICON_NF_COD_REFRESH "  Try again", "zist-button", ACT_REFRESH);
        }
        ca_div_end();
        ca_div_end();
        return;
    }
    file_section(view, SECTION_CONFLICTS, "MERGE CONFLICTS");
    file_section(view, SECTION_STAGED, "STAGED CHANGES");
    file_section(view, SECTION_CHANGES, "CHANGES");
    submodule_section(view);
    branch_sections(view);
    other_sections(view);
}

/** Build the pane's three parts in its mount div. */
static void build_pane(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GitView *view = context;
    free_actions(&view->header_actions);
    free_actions(&view->list_actions);
    free_actions(&view->commit_actions);
    view->header = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-header"});
    ca_div_end();
    view->commit_box = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .inline_style = "width: 100%; flex-shrink: 0;"});
    ca_div_end();
    view->list = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-list zist-scroll"});
    ca_div_end();
    if (view->header) ca_div_set_builder(view->header, build_header, view);
    if (view->commit_box) ca_div_set_builder(view->commit_box, build_commit, view);
    if (view->list) ca_div_set_builder(view->list, build_list, view);
}

/* ---- Output page ---- */

/** Return the style of an output line by its diff role. */
static const char *line_style(const char *line, size_t length, bool *in_header)
{
    if (length >= 5 && !memcmp(line, "diff ", 5)) {
        *in_header = true;
        return "zist-git-out meta";
    }
    if (length >= 7 && !memcmp(line, "commit ", 7)) {
        *in_header = false;
        return "zist-git-out commit";
    }
    if (length >= 2 && !memcmp(line, "@@", 2)) {
        *in_header = false;
        return "zist-git-out hunk";
    }
    if (*in_header) return "zist-git-out meta";
    if (length && line[0] == '+') return "zist-git-out add";
    if (length && line[0] == '-') return "zist-git-out del";
    return "zist-git-out";
}

/** Draw the output text line by line, colored like a diff. */
static void build_page_body(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GitView *view = context;
    const Zist_GitOutput *output = zist_git_output(view->git);
    if (output->loading) {
        ca_text(&(Ca_TextDesc){.text = "Loading…", .style = "zist-git-out note"});
        return;
    }
    if (!output->text || !*output->text) {
        ca_text(&(Ca_TextDesc){.text = "Choose a file, commit, or stash in Source Control to see it here.",
                               .wrap = true, .style = "zist-git-out note"});
        return;
    }
    if (output->failed) {
        ca_text(&(Ca_TextDesc){.text = output->text, .wrap = true, .style = "zist-git-out del"});
        return;
    }
    bool header = false;
    size_t lines = 0;
    char *buffer = malloc(OUTPUT_LINE_LENGTH + 8);
    if (!buffer) return;
    const char *cursor = output->text, *end = output->text + output->length;
    while (cursor < end && lines < OUTPUT_LINE_LIMIT) {
        const char *newline = memchr(cursor, '\n', (size_t)(end - cursor));
        size_t length = newline ? (size_t)(newline - cursor) : (size_t)(end - cursor);
        size_t shown = length;
        if (shown > OUTPUT_LINE_LENGTH) {
            /* Cut on a character boundary so the line stays valid UTF-8. */
            shown = OUTPUT_LINE_LENGTH;
            while (shown && ((unsigned char)cursor[shown] & 0xC0) == 0x80) --shown;
        }
        memcpy(buffer, cursor, shown);
        if (shown < length) {
            memcpy(buffer + shown, "…", 3);
            shown += 3;
        }
        buffer[shown] = '\0';
        const char *style = line_style(cursor, length, &header);
        if (header && length >= 3 && (!memcmp(cursor, "+++", 3))) header = false;
        ca_text(&(Ca_TextDesc){.text = shown ? buffer : " ", .style = style});
        ++lines;
        cursor = newline ? newline + 1 : end;
    }
    free(buffer);
    if (cursor < end || output->truncated) {
        ca_text(&(Ca_TextDesc){.text = "The output is longer than Zist shows. Use a terminal for the rest.",
                               .wrap = true, .style = "zist-git-out note"});
    }
}

/** Draw the page's title bar. */
static void build_page_tools(Ca_Div *div, void *context)
{
    (void)div;
    Zist_GitView *view = context;
    const Zist_GitOutput *output = zist_git_output(view->git);
    char title[NAME_LIMIT * 2];
    snprintf(title, sizeof(title), "%s%s", output->title ? output->title : "Git", output->loading ? "  ·  loading" : "");
    ca_text(&(Ca_TextDesc){.text = title, .style = "zist-git-page-title"});
}

/* ---- Controller notifications ---- */

/** Redraw after the controller changes, and clear the commit box after a successful commit. */
static void git_changed(void *context)
{
    Zist_GitView *view = context;
    if (view->commit_pending && !zist_git_activity(view->git, NULL)) {
        view->commit_pending = false;
        bool failed = false;
        zist_git_message(view->git, &failed);
        if (!failed) {
            free(view->message);
            view->message = NULL;
            view->amend = false;
        }
        if (view->commit_box) ca_div_invalidate(view->commit_box);
    }
    Zist_GitState state = zist_git_state(view->git);
    if (state != view->last_state && view->commit_box) ca_div_invalidate(view->commit_box);
    view->last_state = state;
    invalidate(view);
}

/** Reload files the editor shows after Git changed the working tree. */
static void worktree_changed(const char *root, void *context)
{
    Zist_GitView *view = context;
    if (view->callbacks.files_changed) view->callbacks.files_changed(root, view->callbacks.context);
}

/** Show a diff, commit, or blame as it loads and when it arrives. */
static void output_ready(void *context)
{
    Zist_GitView *view = context;
    if (view->page_tools) ca_div_invalidate(view->page_tools);
    if (view->page_body) ca_div_invalidate(view->page_body);
    if (zist_git_output(view->git)->loading && view->callbacks.show_output) {
        view->callbacks.show_output(view->callbacks.context);
    }
    ca_instance_request_frame_after(view->instance, 0);
}

/** Offer to open a repository cloned into a new folder. */
static void cloned(const char *path, void *context)
{
    Zist_GitView *view = context;
    free(view->clone_path);
    view->clone_path = copy(path);
    if (!view->clone_path || !view->callbacks.open_folder) return;
    ask(view, ASK_OPEN_CLONE, &(Zist_DialogDesc){.title = "Clone finished", .heading = "Open the cloned repository?",
        .message = "It was cloned into a folder inside this project. Open it as the project to work in it.",
        .detail = path, .confirm = "Open", .cancel = "Stay here"});
}

/* ---- Public ---- */

Zist_GitView *zist_git_view_create(Ca_Instance *instance, Zist_Dialogs *dialogs, const Zist_GitViewCallbacks *callbacks)
{
    Zist_GitView *view = calloc(1, sizeof(*view));
    if (!view) return NULL;
    view->instance = instance;
    view->dialogs = dialogs;
    view->callbacks = *callbacks;
    view->collapsed[SECTION_REMOTE_BRANCHES] = true;
    view->git = zist_git_create(&(Zist_GitCallbacks){.changed = git_changed, .worktree_changed = worktree_changed,
                                                     .output_ready = output_ready, .cloned = cloned, .context = view});
    if (!view->git) {
        free(view);
        return NULL;
    }
    return view;
}

void zist_git_view_set_project(Zist_GitView *view, const char *root)
{
    const char *previous = zist_git_project(view->git);
    if (root && (!previous || strcmp(previous, root))) {
        clear_commit_draft(view);
        clear_ask(view);
        free(view->clone_path);
        view->clone_path = NULL;
    }
    view->notice = NULL;
    zist_git_set_project(view->git, root);
}

void zist_git_view_mount_pane(Zist_GitView *view, bool mount)
{
    view->pane = view->header = view->commit_box = view->list = NULL;
    if (!mount) return;
    view->pane = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-pane"});
    ca_div_end();
    if (view->pane) ca_div_set_builder(view->pane, build_pane, view);
}

Ca_Div *zist_git_view_mount_page(Zist_GitView *view)
{
    view->page = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-page"});
    view->page_tools = ca_div_begin(&(Ca_DivDesc){.style = "zist-git-page-tools"});
    ca_div_end();
    view->page_body = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-git-page-body zist-scroll"});
    ca_div_end();
    ca_div_end();
    if (!view->page || !view->page_tools || !view->page_body ||
        !ca_div_set_builder(view->page_tools, build_page_tools, view) ||
        !ca_div_set_builder(view->page_body, build_page_body, view)) return NULL;
    return view->page;
}

void zist_git_view_refresh(Zist_GitView *view)
{
    zist_git_refresh(view->git);
}

bool zist_git_view_tick(Zist_GitView *view, bool visible)
{
    return zist_git_tick(view->git, visible && view->pane);
}

void zist_git_view_destroy(Zist_GitView *view)
{
    if (!view) return;
    zist_git_destroy(view->git);
    free_actions(&view->header_actions);
    free_actions(&view->list_actions);
    free_actions(&view->commit_actions);
    clear_ask(view);
    free(view->message);
    free(view->clone_path);
    free(view);
}
