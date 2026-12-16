#include "file_workspace.h"
#include "markdown.h"
#include "document_editor.h"
#include "project.h"
#include "theme.h"
#include "unsaved_revision.h"

#include <ca_icons.h>
#include <ca_webview.h>
#include <uv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char zist_file_workspace_css[] =
    ".zist-ws-tabs { width: 100%; height: 32px; flex-shrink: 0; gap: 3px; align-items: end; padding: 0px 6px; overflow-x: auto; overflow-y: hidden; background: var(--zist-surface); }"
    ".zist-ws-tab { height: 27px; padding: 0px 6px 0px 4px; gap: 2px; align-items: center; flex-shrink: 0; border-width: 1px; border-color: var(--zist-ink); border-bottom-width: 2px; background: var(--zist-raised); transition: background-color 120ms ease; }"
    ".zist-ws-tab:hover { background: var(--zist-hover); }"
    ".zist-ws-tab.active { height: 29px; background: var(--zist-selected); border-bottom-color: var(--zist-select-ink); }"
    ".zist-ws-tab-btn { max-width: 168px; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; height: 24px; padding: 0px 6px; border-width: 0px; border-radius: 0px; background: transparent; color: var(--zist-text); font-size: 12px; }"
    ".zist-ws-tab.active .zist-ws-tab-btn { color: var(--zist-select-ink); font-weight: bold; }"
    ".zist-ws-tab-close { width: 18px; height: 18px; padding: 0px; justify-content: center; border-width: 1px; border-radius: 2px; background: transparent; color: var(--zist-muted); font-size: 11px; }"
    ".zist-ws-tab-close:hover { background: var(--zist-bg); border-color: var(--zist-ink); color: var(--zist-text); }"
    ".zist-ws-dirty { color: var(--zist-warn); flex-shrink: 0; font-size: 10px; }"
    ".zist-ws-file { width: 100%; flex-grow: 1; flex-basis: 0px; min-height: 0px; overflow: hidden;"
        " background: var(--zist-bg); }"
    ".zist-ws-tools { width: 100%; height: 32px; flex-shrink: 0; padding: 0px 8px 0px 14px; gap: 4px; align-items: center; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink); }"
    ".zist-ws-path { flex-grow: 1; flex-basis: 1px; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; font-size: 11px; color: var(--zist-text); }"
    ".zist-ws-alert { width: 100%; padding: 5px 10px; gap: 6px; align-items: center; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); border-left-width: 3px; border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-ws-alert-text { flex-grow: 1; flex-shrink: 1; min-width: 0px; color: var(--zist-warn); font-size: 12px; }"
    ".zist-ws-header { width: 100%; flex-shrink: 0; }"
    ".zist-ws-body { position: absolute; top: 32px; bottom: 0px; left: 0px; right: 0px; overflow: hidden; }"
    ".zist-ws-input { width: 100%; height: 100%; min-width: 0px; min-height: 0px; padding: 12px 18px;"
        " border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); border-radius: 0px; background: var(--zist-field); color: var(--zist-text);"
        " font-size: 14px; }"
    ".zist-ws-scroll { width: 100%; height: 100%; min-width: 0px; min-height: 0px;"
        " padding: 18px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-bg); overflow-y: auto; overflow-x: hidden; }"
    ".zist-ws-source-text { width: 100%; font-size: 14px; color: var(--zist-text); }"
    ".zist-ws-tab-btn:active, .zist-ws-tab-close:active { background: var(--zist-pressed); }"
    ".zist-ws-tab-btn:focus, .zist-ws-tab-close:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: -2px; }"
    ".zist-ws-input:focus { border-color: var(--zist-select-ink); }"
    ".zist-ws-alert-icon { flex-shrink: 0; color: var(--zist-warn); font-size: 12px; }";

typedef struct FileTab FileTab;

struct FileTab {
    Zist_FileWorkspace *workspace;
    FileTab *retired_next;
    char *root, *path, *canonical, *original, *content;
    const char *note, *status;
    uint32_t id;
    bool editor_loaded;
    bool markdown, editable, dirty, crlf;
};

struct Zist_FileWorkspace {
    Ca_Instance *instance;
    Ca_Window *window;
    Ca_Div *tabs, *files, *header, *body, *alerts, *editor_page;
    struct PinnedPage {
        Zist_FileWorkspace *workspace;
        Zist_WorkspacePage page;
        size_t index;
    } pages[ZIST_WORKSPACE_PAGE_LIMIT];
    size_t page_count, page, return_page;
    int style_width, style_font, style_line;
    Zist_Style theme_style;
    Zist_Theme theme;
    Zist_WorkspaceFileFn add_file;
    void *add_context;
    Ca_Label *active_tab_label;
    Ca_Button *save_button;
    Ca_DynArray open_tabs;
    FileTab *active;
    FileTab *retired;
    Zist_Dialogs *dialogs;
    uint32_t next_id, last_editor_id, pending_window, asking_id;
    uint64_t startup_deadline, close_deadline;
    Zist_UnsavedRevisions unsaved_revisions;
    bool asking, force_close, editor_started, editor_failed, close_verified;
    Zist_Markdown markdown;
    Zist_DocumentEditor *document_editor;
};

static void refresh_editor(Zist_FileWorkspace *workspace);
static void document_event(Zist_DocumentEvent event, uint32_t id, const char *text, bool wiki, void *context);

/** Allocate a caller-owned copy of path or document text. */
static char *copy_text(const char *text)
{
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Release a file tab and its current and last-saved contents. */
static void free_tab(FileTab *tab)
{
    free(tab->root);
    free(tab->path);
    free(tab->canonical);
    free(tab->original);
    free(tab->content);
    free(tab);
}

/** Show the active pinned page or the file page, leaving the others mounted but hidden. */
static void show_active(Zist_FileWorkspace *workspace)
{
    for (size_t i = 0; i < workspace->page_count; ++i) {
        ca_set_hidden(workspace->pages[i].page.div, workspace->active || i != workspace->page);
    }
    ca_set_hidden(workspace->files, workspace->active == NULL);
}

/** Refresh the file page without rebuilding the pinned pages. */
static void activate(Zist_FileWorkspace *workspace, FileTab *tab)
{
    if (workspace->active == tab) return;
    workspace->active = tab;
    workspace->alerts = NULL;
    workspace->save_button = NULL;
    workspace->active_tab_label = NULL;
    show_active(workspace);
    refresh_editor(workspace);
    ca_div_invalidate(workspace->tabs);
    ca_div_invalidate(workspace->header);
    ca_div_invalidate(workspace->body);
}

/** Return the editor's LF representation and detect a uniform CRLF source. */
static char *editable_text(const char *original, bool *crlf)
{
    char *text = copy_text(original);
    if (!text) return NULL;
    bool windows = false, other = false;
    char *out = text;
    for (const char *p = original; *p; ++p) {
        if (*p == '\r') {
            if (p[1] == '\n') {
                windows = true;
                ++p;
            } else other = true;
            *out++ = '\n';
        } else {
            if (*p == '\n') other = true;
            *out++ = *p;
        }
    }
    *out = '\0';
    *crlf = windows && !other;
    return text;
}

/** Encode edited line endings using the original CRLF convention when applicable. */
static char *disk_text(const FileTab *tab)
{
    if (!tab->crlf) return copy_text(tab->content);
    size_t length = strlen(tab->content);
    char *text = malloc(length * 2 + 1);
    if (!text) return NULL;
    char *out = text;
    for (const char *p = tab->content; *p; ++p) {
        if (*p == '\n') *out++ = '\r';
        *out++ = *p;
    }
    *out = '\0';
    return text;
}

/** Compare the editable LF buffer with the on-disk text, ignoring line ending style. */
static bool unchanged(const FileTab *tab)
{
    const char *edit = tab->content;
    for (const char *saved = tab->original; *saved; ++saved, ++edit) {
        char c = *saved;
        if (c == '\r') {
            c = '\n';
            if (saved[1] == '\n') ++saved;
        }
        if (*edit != c) return false;
    }
    return !*edit;
}

/** Load the current on-disk contents into a clean tab. */
static bool load_file(FileTab *tab, const Zist_Project *project)
{
    const char *note;
    char *original = zist_project_read_file(project, tab->path, &note);
    bool editable = tab->canonical && original && strlen(original) <= ZIST_DOCUMENT_LIMIT;
    if (original && !editable && !note) note = "Read only · editor limit is 16 KiB";
    bool same_note = note == tab->note || (note && tab->note && !strcmp(note, tab->note));
    if (tab->original && original && !strcmp(tab->original, original) &&
        same_note && tab->editable == editable) {
        free(original);
        return false;
    }
    free(tab->original);
    free(tab->content);
    tab->original = original;
    tab->content = editable ? editable_text(original, &tab->crlf) : NULL;
    tab->editable = tab->content != NULL;
    tab->note = editable && !tab->editable ? "Could not open the editor for this file" : note;
    tab->status = NULL;
    return true;
}

/** Open a resolved file or a tab explaining why it cannot be shown. */
static bool open_file(Zist_FileWorkspace *workspace, const char *root, const char *path, bool require_file)
{
    Zist_Project project = {.root = (char *)root};
    char *canonical = zist_project_resolve_file(&project, path);
    if (require_file && !canonical) return false;
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        FileTab *tab = tabs[i];
        if (!strcmp(tab->root, root) && (!strcmp(tab->path, path) ||
            (canonical && tab->canonical && !strcmp(tab->canonical, canonical)))) {
            if (!tab->dirty && !tab->editor_loaded) {
                free(tab->canonical);
                tab->canonical = canonical;
                if (load_file(tab, &project) && workspace->active == tab) {
                    refresh_editor(workspace);
                    ca_div_invalidate(workspace->header);
                    ca_div_invalidate(workspace->body);
                }
            } else free(canonical);
            activate(workspace, tab);
            return true;
        }
    }
    FileTab *tab = calloc(1, sizeof(*tab));
    if (!tab) {
        free(canonical);
        return false;
    }
    tab->workspace = workspace;
    tab->id = ++workspace->next_id;
    tab->root = copy_text(root);
    tab->path = copy_text(path);
    tab->canonical = canonical;
    tab->markdown = zist_project_is_markdown(path);
    if (!tab->root || !tab->path) {
        free_tab(tab);
        return false;
    }
    load_file(tab, &project);
    if (!ca_dyn_array_push(&workspace->open_tabs, &tab)) {
        free_tab(tab);
        return false;
    }
    activate(workspace, tab);
    return true;
}

void zist_file_workspace_open(Zist_FileWorkspace *workspace, const char *root, const char *path)
{
    open_file(workspace, root, path, false);
}

/** Report an operation status in the current page's alert strip. */
static void update_alerts(Zist_FileWorkspace *workspace)
{
    if (workspace->alerts) ca_div_invalidate(workspace->alerts);
}

/** Resolve a relative Markdown target into a project-relative path and its basename offset. */
static char *link_path(const FileTab *tab, const char *target, size_t *parent)
{
    const char *end = strpbrk(target, "#?");
    size_t size = end ? (size_t)(end - target) : strlen(target);
    if (!size || strcspn(target, ":") < size || target[0] == '/' || target[0] == '\\') return NULL;

    *parent = (size_t)(zist_project_basename(tab->path) - tab->path);
    char *relative = malloc(*parent + size + 4);
    if (!relative) return NULL;
    memcpy(relative, tab->path, *parent);
    char *name = relative + *parent;
    size_t written = 0;
    for (size_t i = 0; i < size; ++i) {
        unsigned value;
        if (target[i] == '%' && i + 2 < size &&
            strspn(target + i + 1, "0123456789abcdefABCDEF") >= 2 &&
            sscanf(target + i + 1, "%2x", &value) == 1) {
            if (!value || value == ':') {
                free(relative);
                return NULL;
            }
            name[written++] = (char)value;
            i += 2;
        } else name[written++] = target[i];
    }
    name[written] = '\0';
    if (name[0] == '/' || name[0] == '\\') {
        free(relative);
        return NULL;
    }
    return relative;
}

/** Open a Markdown link within its current project. */
static void follow_link(const char *target, bool wiki, void *context)
{
    Zist_FileWorkspace *workspace = context;
    FileTab *tab = workspace->active;
    if (!tab || !*target || target[0] == '#') return;
    size_t parent;
    char *relative = link_path(tab, target, &parent);
    if (!relative) {
        tab->status = "This link points outside the project";
        update_alerts(workspace);
        return;
    }
    char *name = relative + parent;
    bool opened = open_file(workspace, tab->root, relative, true) ||
                  (wiki && parent && open_file(workspace, tab->root, name, true));
    if (!opened && wiki) {
        memcpy(name + strlen(name), ".md", 4);
        opened = open_file(workspace, tab->root, relative, true) ||
                 (parent && open_file(workspace, tab->root, name, true));
    }
    if (!opened) {
        tab->status = "No matching file in this project";
        update_alerts(workspace);
    }
    free(relative);
}

/** Return a supported, project-local image to the note that requested it. */
static void serve_image(FileTab *tab, const char *target, bool wiki)
{
    size_t parent;
    char *relative = link_path(tab, target, &parent);
    Zist_Project project = {.root = tab->root};
    char *uri = relative ? zist_project_image_uri(&project, relative) : NULL;
    if (!uri && relative && wiki && parent) uri = zist_project_image_uri(&project, relative + parent);
    zist_document_editor_image(tab->workspace->document_editor, tab->id, target, wiki, uri);
    free(uri);
    free(relative);
}

/** Draw the Markdown or plain-text document from the current buffer. */
static void build_preview(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_FileWorkspace *workspace = context;
    const FileTab *tab = workspace->active;
    if (!tab) return;
    const char *text = tab->editable ? tab->content : tab->original;
    if (tab->markdown && text) zist_markdown_draw(&workspace->markdown, text);
    else if (text && *text) {
        Ca_Label *label = ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-ws-source-text"});
        if (label) ca_set_text(label, text);
    }
}

/** Update the dirty indicator and Save control without remounting the text input. */
static void update_dirty(Zist_FileWorkspace *workspace)
{
    if (workspace->active_tab_label)
        ca_set_text(workspace->active_tab_label, workspace->active->dirty ? "●" : "");
    zist_button_set_enabled(workspace->save_button, "zist-button primary", workspace->active->dirty);
}

/** Update the status and controls after a file's source buffer changes. */
static void record_change(FileTab *tab)
{
    Zist_FileWorkspace *workspace = tab->workspace;
    bool clear_alert = tab->status != NULL;
    zist_unsaved_revisions_changed(&workspace->unsaved_revisions, tab->canonical);
    tab->dirty = !unchanged(tab);
    tab->status = NULL;
    if (workspace->active == tab) {
        update_dirty(workspace);
        if (clear_alert) update_alerts(workspace);
    } else ca_div_invalidate(workspace->tabs);
}

/** Retain the changed text from the plain-text source input. */
static void content_changed(Ca_TextInput *input, void *context)
{
    FileTab *tab = context;
    Zist_FileWorkspace *workspace = tab->workspace;
    if (workspace->active != tab) return;
    char *copy = copy_text(ca_input_text(input));
    if (!copy) {
        tab->status = "Could not retain this edit";
        ca_set_text(input, tab->content);
        update_alerts(workspace);
        return;
    }
    free(tab->content);
    tab->content = copy;
    record_change(tab);
}

/** Save an edited text buffer after checking for changes on disk. */
static void save_tab(FileTab *tab)
{
    if (!tab || !tab->editable || !tab->dirty) return;
    Zist_FileWorkspace *workspace = tab->workspace;
    char *encoded = disk_text(tab);
    if (!encoded || strlen(encoded) > ZIST_DOCUMENT_LIMIT) {
        free(encoded);
        tab->status = "Could not save within the 16 KiB editor limit";
    } else {
        Zist_Project project = {.root = tab->root};
        if (zist_project_save_file(&project, tab->path, tab->canonical, tab->original, encoded, &tab->status)) {
            free(tab->original);
            tab->original = encoded;
            tab->dirty = false;
            zist_unsaved_revisions_changed(&workspace->unsaved_revisions, tab->canonical);
            tab->note = NULL;
        } else free(encoded);
    }
    if (workspace->active == tab) {
        update_dirty(workspace);
        update_alerts(workspace);
    } else ca_div_invalidate(workspace->tabs);
}

/** Save the active file, using a current browser snapshot when applicable. */
static void save_file(Ca_Button *button, void *context)
{
    (void)button;
    Zist_FileWorkspace *workspace = context;
    FileTab *tab = workspace->active;
    if (!tab) return;
    if (tab->editor_loaded && !workspace->editor_failed &&
        zist_document_editor_snapshot(workspace->document_editor, tab->id, ZIST_DOC_SAVE))
        return;
    save_tab(tab);
}

/** Close the given tab and pick an adjacent remaining tab if it was active. */
static void remove_tab(FileTab *tab)
{
    Zist_FileWorkspace *workspace = tab->workspace;
    FileTab **tabs = workspace->open_tabs.data;
    size_t index = 0;
    while (index < workspace->open_tabs.count && tabs[index] != tab) ++index;
    if (index == workspace->open_tabs.count) return;
    if (tab->dirty) zist_unsaved_revisions_changed(&workspace->unsaved_revisions, tab->canonical);
    if (workspace->active == tab) {
        FileTab *next = index + 1 < workspace->open_tabs.count ? tabs[index + 1] :
                        index > 0 ? tabs[index - 1] : NULL;
        activate(workspace, next);
    }
    ca_dyn_array_erase(&workspace->open_tabs, index, 1);
    if (tab->editor_loaded) zist_document_editor_drop(workspace->document_editor, tab->id);
    tab->retired_next = workspace->retired;
    workspace->retired = tab;
    ca_div_invalidate(workspace->tabs);
}

void zist_file_workspace_forget(Zist_FileWorkspace *workspace, const char *root, const char *path)
{
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        if (!strcmp(tabs[i]->root, root) && !strcmp(tabs[i]->path, path)) {
            remove_tab(tabs[i]);
            return;
        }
    }
}

static FileTab *find_tab_by_id(const Zist_FileWorkspace *workspace, uint32_t id);

/** Apply the answer to "Discard changes?": close the tab, or keep editing. */
static const char *discard_answered(bool confirmed, const char *text, void *context)
{
    (void)text;
    Zist_FileWorkspace *workspace = context;
    workspace->asking = false;
    FileTab *tab = confirmed ? find_tab_by_id(workspace, workspace->asking_id) : NULL;
    if (tab) remove_tab(tab);
    return NULL;
}

/** Apply the answer to "Close with unsaved changes?": close the window without saving, or stay. */
static const char *quit_answered(bool confirmed, const char *text, void *context)
{
    (void)text;
    Zist_FileWorkspace *workspace = context;
    workspace->asking = false;
    if (confirmed) {
        workspace->force_close = true;
        ca_window_close(workspace->window);
    }
    return NULL;
}

/** Ask whether to throw away a dirty tab's edits. */
static void ask_discard(FileTab *tab)
{
    Zist_FileWorkspace *workspace = tab->workspace;
    activate(workspace, tab);
    if (workspace->asking) return;
    char heading[ZIST_WORKSPACE_TITLE_LIMIT];
    snprintf(heading, sizeof(heading), "Discard changes to “%s”?", zist_project_basename(tab->path));
    workspace->asking = zist_dialog_show(workspace->dialogs, &(Zist_DialogDesc){
        .title = "Unsaved changes", .heading = heading,
        .message = "Your edits to this file have not been saved and will be lost.",
        .confirm = "Discard and close", .cancel = "Keep editing", .danger = true,
        .on_result = discard_answered, .context = workspace});
    workspace->asking_id = tab->id;
}

/** Ask whether to close the window although some files have unsaved edits. */
static void ask_quit(Zist_FileWorkspace *workspace)
{
    if (workspace->asking) return;
    FileTab **tabs = workspace->open_tabs.data;
    size_t dirty = 0;
    char names[ZIST_WORKSPACE_TITLE_LIMIT] = "";
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        if (!tabs[i]->dirty) continue;
        size_t used = strlen(names);
        if (dirty < 4 && used < sizeof(names) - 2) {
            snprintf(names + used, sizeof(names) - used, "%s%s", dirty ? ", " : "", zist_project_basename(tabs[i]->path));
        }
        ++dirty;
    }
    char heading[64];
    snprintf(heading, sizeof(heading), dirty == 1 ? "1 file has unsaved changes" : "%zu files have unsaved changes", dirty);
    workspace->asking = zist_dialog_show(workspace->dialogs, &(Zist_DialogDesc){
        .title = "Unsaved changes", .heading = heading, .message = names,
        .detail = "Closing now discards these edits.",
        .confirm = "Discard and close", .cancel = "Keep editing", .danger = true,
        .on_result = quit_answered, .context = workspace});
}

/** Close a synchronized tab, or ask before discarding its edits. */
static void close_synced_tab(FileTab *tab)
{
    if (!tab->dirty) {
        remove_tab(tab);
        return;
    }
    ask_discard(tab);
}

/** Check the latest browser text before closing a seemingly clean tab. */
static void close_tab(Ca_Button *button, void *context)
{
    (void)button;
    FileTab *tab = context;
    if (tab->editable && !tab->dirty && tab->editor_loaded && !tab->workspace->editor_failed &&
        zist_document_editor_snapshot(tab->workspace->document_editor, tab->id, ZIST_DOC_CLOSE_TAB)) return;
    close_synced_tab(tab);
}

/** Show a file status. */
static void build_alerts(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_FileWorkspace *workspace = context;
    const FileTab *tab = workspace->active;
    if (!tab) return;
    const char *status = tab->status ? tab->status : tab->note;
    if (!status) return;
    ca_div_begin(&(Ca_DivDesc){.style = "zist-ws-alert"});
    ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_INFO, .style = "zist-ws-alert-icon"});
    ca_text(&(Ca_TextDesc){.text = status, .wrap = true, .style = "zist-ws-alert-text"});
    ca_div_end();
}

/** Offer the open file to the graph as a Document node. */
static void add_open_file(Ca_Button *button, void *context)
{
    (void)button;
    Zist_FileWorkspace *workspace = context;
    FileTab *tab = workspace->active;
    if (!tab || !workspace->add_file) return;
    tab->status = workspace->add_file(tab->root, tab->path, workspace->add_context) ?
                  "Added to the graph as a Document node" : "Only files in the open project can be added to its graph";
    update_alerts(workspace);
}

/** Build the active file's controls and status strip. */
static void build_header(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_FileWorkspace *workspace = context;
    FileTab *tab = workspace->active;
    workspace->alerts = NULL;
    workspace->save_button = NULL;
    if (!tab) return;
    ca_div_begin(&(Ca_DivDesc){.style = "zist-ws-tools"});
    ca_text(&(Ca_TextDesc){.text = tab->path, .style = "zist-ws-path"});
    if (workspace->add_file) {
        Ca_Button *add = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_ADD "  Add to graph",
            .style = "zist-button", .on_click = add_open_file, .click_data = workspace});
        ca_btn_end();
        ca_tooltip_for_widget(add, &(Ca_TooltipDesc){.text = "Use this file as context in the workflow"});
    }
    if (tab->editable) {
        workspace->save_button = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_SAVE "  Save",
            .style = tab->dirty ? "zist-button primary" : "zist-button primary disabled", .disabled = !tab->dirty,
            .on_click = save_file, .click_data = workspace});
        ca_btn_end();
#ifdef __APPLE__
        ca_tooltip_for_widget(workspace->save_button, &(Ca_TooltipDesc){.text = "Save (⌘S)"});
#else
        ca_tooltip_for_widget(workspace->save_button, &(Ca_TooltipDesc){.text = "Save (Ctrl+S)"});
#endif
    }
    ca_div_end();
    workspace->alerts = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .inline_style = "flex-shrink: 0;"});
    ca_div_end();
    if (workspace->alerts) ca_div_set_builder(workspace->alerts, build_alerts, workspace);
}

/** Build continuous native text editing or the read-only file viewer. */
static void build_file(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_FileWorkspace *workspace = context;
    FileTab *tab = workspace->active;
    zist_markdown_clear(&workspace->markdown);
    if (!tab || !tab->original) return;
    if (tab->editable) {
        ca_reconcile_key(tab->canonical);
        ca_input(&(Ca_InputDesc){.text = tab->content, .multiline = true, .max_length = ZIST_DOCUMENT_LIMIT,
            .style = "zist-ws-input", .on_change = content_changed, .change_data = tab});
    } else {
        ca_reconcile_key(tab->canonical ? tab->canonical : tab->path);
        Ca_Div *view = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-ws-scroll zist-scroll"});
        ca_div_end();
        if (view) ca_div_set_builder(view, build_preview, workspace);
    }
}

/** Fall back to the native text editor when the embedded surface is unavailable. */
static void editor_failed(Zist_FileWorkspace *workspace)
{
    workspace->editor_failed = true;
    workspace->startup_deadline = 0;
    workspace->pending_window = 0;
    if (workspace->active && workspace->active->original) {
        ca_div_invalidate(workspace->header);
        ca_div_invalidate(workspace->body);
    }
    refresh_editor(workspace);
}

/** Load the isolated editing page on first use and keep it mounted across tab changes. */
static void build_editor_page(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_FileWorkspace *workspace = context;
    if (!zist_document_editor_mount(workspace->document_editor)) editor_failed(workspace);
}

/** Display the shared editor for text files and retain the native fallback. */
static void refresh_editor(Zist_FileWorkspace *workspace)
{
    FileTab *tab = workspace->active;
    bool show = tab && tab->original && !workspace->editor_failed;
    if (show && !workspace->editor_started) {
        workspace->editor_started = true;
        workspace->startup_deadline = uv_hrtime() + 5000000000ULL;
        ca_instance_request_frame_after(workspace->instance, 5);
        if (!ca_div_set_builder(workspace->editor_page, build_editor_page, workspace))
            editor_failed(workspace);
        show = !workspace->editor_failed;
    }
    if (tab && tab->editable && workspace->editor_failed && !tab->status)
        tab->status = "Using the native plain-text editor";
    ca_set_hidden(workspace->editor_page, !show);
    ca_set_hidden(workspace->body, show);
    if (show && zist_document_editor_ready(workspace->document_editor)) {
        if (zist_document_editor_open(workspace->document_editor, tab->id,
                                      zist_project_basename(tab->path),
                                      tab->editable ? tab->content : tab->original, tab->markdown, !tab->editable)) {
            tab->editor_loaded = true;
            if (tab->editable) workspace->last_editor_id = tab->id;
        } else editor_failed(workspace);
    }
}

/** Match a browser document ID to an open native file tab. */
static FileTab *find_tab_by_id(const Zist_FileWorkspace *workspace, uint32_t id)
{
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        if (tabs[i]->id == id) return tabs[i];
    }
    return NULL;
}

/** Reconcile a browser edit, link, or action with its owning file tab. */
static void document_event(Zist_DocumentEvent event, uint32_t id, const char *text, bool wiki, void *context)
{
    Zist_FileWorkspace *workspace = context;
    if (workspace->editor_failed) return;
    if (event == ZIST_DOC_FAILED) {
        editor_failed(workspace);
        return;
    }
    if (event == ZIST_DOC_READY) {
        workspace->startup_deadline = 0;
        if (workspace->style_width) {
            zist_document_editor_set_style(workspace->document_editor, workspace->style_width, workspace->style_font,
                                           workspace->style_line);
        }
        zist_document_editor_set_theme(workspace->document_editor, workspace->theme_style, workspace->theme);
        refresh_editor(workspace);
        return;
    }
    FileTab *tab = find_tab_by_id(workspace, id);
    if (!tab || !tab->editor_loaded) return;
    if (event == ZIST_DOC_LINK) {
        if (tab->markdown && workspace->active == tab) follow_link(text, wiki, workspace);
        return;
    }
    if (event == ZIST_DOC_IMAGE) {
        if (tab->markdown) serve_image(tab, text, wiki);
        return;
    }
    if (!tab->editable) {
        if (event == ZIST_DOC_CLOSE_TAB) close_synced_tab(tab);
        return;
    }
    if (strcmp(tab->content, text)) {
        char *content = copy_text(text);
        if (!content) {
            tab->status = "Could not retain this edit";
            if (workspace->active == tab) update_alerts(workspace);
            return;
        }
        free(tab->content);
        tab->content = content;
        record_change(tab);
    }
    if (event == ZIST_DOC_SAVE) save_tab(tab);
    if (event == ZIST_DOC_CLOSE_TAB) close_synced_tab(tab);
    if (event == ZIST_DOC_CLOSE_WINDOW && workspace->pending_window == id) {
        workspace->pending_window = 0;
        workspace->close_verified = true;
        ca_window_close(workspace->window);
    }
}

/** Fit the file body to the space below its measured controls. */
static void resize_file_body(void *context)
{
    Zist_FileWorkspace *workspace = context;
    ca_signal_get(ca_div_size_signal(workspace->files));
    ca_signal_get(ca_div_size_signal(workspace->header));
    float width = ca_div_get_layout_width(workspace->files);
    float height = ca_div_get_layout_height(workspace->files);
    float top = ca_div_get_layout_height(workspace->header);
    if (width > 0 && height > top) {
        ca_div_set_absolute_rect(workspace->body, 0, top, width, height - top);
        ca_div_set_absolute_rect(workspace->editor_page, 0, top, width, height - top);
    }
}

/** Activate the clicked open file. */
static void show_file(Ca_Button *button, void *context)
{
    (void)button;
    FileTab *tab = context;
    activate(tab->workspace, tab);
}

/** Switch to the clicked pinned page. */
static void show_pinned(Ca_Button *button, void *context)
{
    (void)button;
    const struct PinnedPage *pinned = context;
    zist_file_workspace_show_page(pinned->workspace, pinned->index);
}

/** Close a transient page's tab and go back to the page that was open before it. */
static void close_pinned(Ca_Button *button, void *context)
{
    (void)button;
    const struct PinnedPage *pinned = context;
    zist_file_workspace_show_page(pinned->workspace, pinned->workspace->return_page);
}

/** Build the pinned page tabs and one tab for each open file. */
static void build_tabs(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_FileWorkspace *workspace = context;
    while (workspace->retired) {
        FileTab *tab = workspace->retired;
        workspace->retired = tab->retired_next;
        free_tab(tab);
    }
    workspace->active_tab_label = NULL;
    for (size_t i = 0; i < workspace->page_count; ++i) {
        bool active = !workspace->active && workspace->page == i;
        bool transient = workspace->pages[i].page.transient;
        if (transient && !active) continue;
        ca_div_begin(&(Ca_DivDesc){.style = active ? "zist-ws-tab active" : "zist-ws-tab"});
        ca_btn_begin(&(Ca_BtnDesc){.text = workspace->pages[i].page.label, .style = "zist-ws-tab-btn",
            .on_click = show_pinned, .click_data = &workspace->pages[i]});
        ca_btn_end();
        if (transient) {
            ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_CLOSE, .style = "zist-button flat zist-ws-tab-close",
                .on_click = close_pinned, .click_data = &workspace->pages[i]});
            ca_btn_end();
        }
        ca_div_end();
    }
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        FileTab *tab = tabs[i];
        bool active = tab == workspace->active;
        ca_div_begin(&(Ca_DivDesc){.style = active ? "zist-ws-tab active" : "zist-ws-tab"});
        Ca_Button *tab_button = ca_btn_begin(&(Ca_BtnDesc){
            .text = zist_project_basename(tab->path), .style = "zist-ws-tab-btn",
            .on_click = show_file, .click_data = tab});
        ca_btn_end();
        ca_tooltip_for_widget(tab_button, &(Ca_TooltipDesc){.text = tab->canonical ? tab->canonical : tab->path});
        Ca_Label *dirty = ca_text(&(Ca_TextDesc){.text = tab->dirty ? "●" : "", .style = "zist-ws-dirty"});
        if (active) workspace->active_tab_label = dirty;
        Ca_Button *close = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_CLOSE, .style = "zist-button flat zist-ws-tab-close",
            .on_click = close_tab, .click_data = tab});
        ca_btn_end();
#ifdef __APPLE__
        ca_tooltip_for_widget(close, &(Ca_TooltipDesc){.text = "Close (⌘W)"});
#else
        ca_tooltip_for_widget(close, &(Ca_TooltipDesc){.text = "Close (Ctrl+W)"});
#endif
        ca_div_end();
    }
}

Zist_FileWorkspace *zist_file_workspace_mount(Ca_Instance *instance, Ca_Window *window, Zist_Dialogs *dialogs,
                                              const Zist_WorkspacePage *pages, size_t page_count, Ca_Div *tabs,
                                              Zist_WorkspaceFileFn add_file, void *add_context)
{
    if (!tabs || !page_count || page_count > ZIST_WORKSPACE_PAGE_LIMIT) return NULL;
    for (size_t i = 0; i < page_count; ++i) {
        if (!pages[i].div || !pages[i].label) return NULL;
    }
    Zist_FileWorkspace *workspace = calloc(1, sizeof(*workspace));
    if (!workspace) return NULL;
    for (size_t i = 0; i < page_count; ++i) {
        workspace->pages[i] = (struct PinnedPage){.workspace = workspace, .page = pages[i], .index = i};
    }
    workspace->page_count = page_count;
    workspace->add_file = add_file;
    workspace->add_context = add_context;
    ca_dyn_array_init(&workspace->open_tabs, sizeof(FileTab *));
    workspace->instance = instance;
    workspace->window = window;
    workspace->dialogs = dialogs;
    workspace->editor_failed = !ca_webview_supported();
    workspace->document_editor = zist_document_editor_create(window, document_event, workspace);
    if (!workspace->document_editor) {
        zist_file_workspace_destroy(workspace);
        return NULL;
    }
    workspace->tabs = tabs;
    workspace->markdown = (Zist_Markdown){.window = window, .open = follow_link, .context = workspace};
    workspace->files = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-ws-file", .hidden = true});
    workspace->header = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-ws-header"});
    ca_div_end();
    workspace->body = ca_div_begin(&(Ca_DivDesc){.style = "zist-ws-body"});
    ca_div_end();
    workspace->editor_page = ca_div_begin(&(Ca_DivDesc){.style = "zist-ws-body", .hidden = true});
    ca_div_end();
    ca_div_end();
    if (!workspace->files || !workspace->header || !workspace->body || !workspace->editor_page ||
        !ca_div_set_builder(workspace->header, build_header, workspace) ||
        !ca_div_set_builder(workspace->body, build_file, workspace) ||
        !ca_div_set_builder(tabs, build_tabs, workspace)) {
        zist_file_workspace_destroy(workspace);
        return NULL;
    }
    ca_effect(instance, resize_file_body, workspace);
    show_active(workspace);
    return workspace;
}

bool zist_file_workspace_unsaved(Zist_FileWorkspace *workspace, const char *directory, size_t *count, uint64_t *revision)
{
    if (!workspace || !directory || !count || !revision ||
        !zist_unsaved_revisions_watch(&workspace->unsaved_revisions, directory, revision)) return false;
    *count = 0;
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        const FileTab *tab = tabs[i];
        if (tab->dirty && zist_unsaved_path_within(directory, tab->canonical ? tab->canonical : tab->root)) ++*count;
    }
    return true;
}

void zist_file_workspace_reload(Zist_FileWorkspace *workspace)
{
    if (!workspace) return;
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        FileTab *tab = tabs[i];
        if (tab->dirty) continue;
        Zist_Project project = {.root = tab->root};
        char *canonical = zist_project_resolve_file(&project, tab->path);
        free(tab->canonical);
        tab->canonical = canonical;
        if (!load_file(tab, &project)) continue;
        /* The embedded editor restores a document's previous state when reopened, so forget it first. */
        if (tab->editor_loaded) {
            zist_document_editor_drop(workspace->document_editor, tab->id);
            tab->editor_loaded = false;
        }
        if (workspace->active == tab) {
            refresh_editor(workspace);
            ca_div_invalidate(workspace->header);
            ca_div_invalidate(workspace->body);
        }
    }
    ca_div_invalidate(workspace->tabs);
}

int zist_file_workspace_page(const Zist_FileWorkspace *workspace)
{
    return workspace->active ? -1 : (int)workspace->page;
}

void zist_file_workspace_show_page(Zist_FileWorkspace *workspace, size_t index)
{
    if (index >= workspace->page_count) return;
    bool changed = workspace->page != index;
    if (!workspace->pages[index].page.transient) workspace->return_page = index;
    workspace->page = index;
    if (workspace->active) {
        activate(workspace, NULL);
    } else if (changed) {
        show_active(workspace);
        ca_div_invalidate(workspace->tabs);
    }
}

void zist_file_workspace_set_style(Zist_FileWorkspace *workspace, int width, int font, int line_percent)
{
    workspace->style_width = width;
    workspace->style_font = font;
    workspace->style_line = line_percent;
    zist_document_editor_set_style(workspace->document_editor, width, font, line_percent);
}

void zist_file_workspace_set_theme(Zist_FileWorkspace *workspace, Zist_Style style, Zist_Theme theme)
{
    workspace->theme_style = style;
    workspace->theme = theme;
    zist_document_editor_set_theme(workspace->document_editor, style, theme);
}

void zist_file_workspace_key(Zist_FileWorkspace *workspace, const Ca_Event *event)
{
#ifdef __APPLE__
    const int primary = CA_MOD_SUPER;
#else
    const int primary = CA_MOD_CONTROL;
#endif
    FileTab *tab = workspace->active;
    if (!tab || event->key.action != CA_PRESS) return;
    if (!(event->key.mods & primary)) return;
    if (event->key.key == CA_KEY_S) save_file(NULL, workspace);
    if (event->key.key == CA_KEY_W) close_tab(NULL, tab);
}

void zist_file_workspace_tick(Zist_FileWorkspace *workspace)
{
    uint64_t now = uv_hrtime();
    if (workspace->startup_deadline && now >= workspace->startup_deadline) editor_failed(workspace);
    if (workspace->pending_window && now >= workspace->close_deadline) {
        workspace->pending_window = 0;
        if (workspace->active) {
            workspace->active->status = "The editor is still syncing";
            update_alerts(workspace);
        }
    }
}

bool zist_file_workspace_can_close(Zist_FileWorkspace *workspace)
{
    if (!workspace) return true;
    if (workspace->force_close) return true;
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) {
        if (tabs[i]->dirty) {
            workspace->close_verified = false;
            ask_quit(workspace);
            return false;
        }
    }
    if (workspace->close_verified) {
        workspace->close_verified = false;
        return true;
    }
    if (workspace->pending_window) return false;
    FileTab *active = find_tab_by_id(workspace, workspace->last_editor_id);
    if (active && active->editor_loaded && !workspace->editor_failed &&
        zist_document_editor_snapshot(workspace->document_editor, active->id, ZIST_DOC_CLOSE_WINDOW)) {
        workspace->pending_window = active->id;
        workspace->close_deadline = uv_hrtime() + 2000000000ULL;
        ca_instance_request_frame_after(workspace->instance, 2);
        return false;
    }
    return true;
}

void zist_file_workspace_destroy(Zist_FileWorkspace *workspace)
{
    if (!workspace) return;
    zist_unsaved_revisions_clear(&workspace->unsaved_revisions);
    zist_document_editor_destroy(workspace->document_editor);
    zist_markdown_clear(&workspace->markdown);
    FileTab **tabs = workspace->open_tabs.data;
    for (size_t i = 0; i < workspace->open_tabs.count; ++i) free_tab(tabs[i]);
    while (workspace->retired) {
        FileTab *tab = workspace->retired;
        workspace->retired = tab->retired_next;
        free_tab(tab);
    }
    ca_dyn_array_destroy(&workspace->open_tabs);
    free(workspace);
}
