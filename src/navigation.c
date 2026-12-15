#include "navigation.h"
#include "dialog.h"
#include "project.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <causality_config.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

const char zist_navigation_css[] =
    /* Rail: a peach control strip of square keys; the current page's key is pressed in (inset bevel and left bar). */
    ".zist-nav-rail { width: 40px; padding: 6px 0px; gap: 4px; flex-shrink: 0; align-items: center; overflow: hidden;"
        " background: var(--zist-surface); border-width: 0px; border-right-width: 2px; border-right-color: var(--zist-ink); }"
    ".zist-rail-tab { width: 30px; height: 30px; padding: 0px; flex-shrink: 0; justify-content: center; align-items: center;"
        " border-radius: 2px; background: transparent; color: var(--zist-dim); border-width: 1px; border-color: transparent;"
        " transition: color 120ms ease, background-color 120ms ease; }"
    ".zist-rail-tab:hover { background: var(--zist-bg); color: var(--zist-text); border-color: var(--zist-ink); }"
    ".zist-rail-tab:active { background: var(--zist-pressed); }"
    ".zist-rail-tab.active { background: var(--zist-selected); color: var(--zist-select-ink); border-color: var(--zist-bevel-hi);"
        " border-top-color: var(--zist-ink); border-left-width: 3px; border-left-color: var(--zist-select-ink); }"
    ".zist-rail-icon { font-size: 15px; }"
    ".zist-rail-spacer { flex-grow: 1; }"
    /* Sidebar: a cream window framed in ink, with a lavender title strip. */
    ".zist-nav-pane { min-width: 0px; min-height: 0px; overflow: hidden; background: var(--zist-bg);"
        " border-width: 0px; border-right-width: 2px; border-right-color: var(--zist-ink); }"
    ".zist-nav-header { width: 100%; padding: 6px 8px 7px 12px; gap: 1px; flex-shrink: 0; overflow: hidden;"
        " background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink); }"
    ".zist-nav-heading { width: 100%; height: 26px; gap: 6px; align-items: center; }"
    ".zist-nav-title { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 11px; font-weight: bold; letter-spacing: 1px; }"
    ".zist-project-name { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-dim); font-size: 11px; }"
    ".zist-nav-context { height: 20px; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; padding: 0px; gap: 5px; align-items: center; justify-content: start;"
        " border-width: 0px; background: transparent; color: var(--zist-dim); font-size: 11px; }"
    ".zist-nav-context:hover { color: var(--zist-select-ink); }"
    ".zist-nav-actions { min-width: 0px; gap: 4px; align-items: center; flex-wrap: wrap; }"
    ".zist-nav-list { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; padding: 4px 0px 6px 0px; overflow-y: auto; overflow-x: hidden; }"
    ".zist-nav-row { width: 100%; height: 24px; flex-shrink: 0; gap: 6px; padding: 0px 10px; align-items: center; justify-content: start; border-radius: 0px; overflow: hidden; background: transparent; border-width: 0px; border-left-width: 3px; border-left-color: transparent; transition: background-color 100ms ease; }"
    ".zist-nav-row:hover { background: var(--zist-hover); }"
    ".zist-nav-row.selected { background: var(--zist-selected); border-left-color: var(--zist-select-ink); }"
    ".zist-nav-chevron { width: 12px; flex-shrink: 0; color: var(--zist-muted); font-size: 11px; }"
    ".zist-nav-icon { width: 16px; flex-shrink: 0; color: var(--zist-muted); font-size: 13px; }"
    ".zist-nav-icon.folder { color: var(--zist-folder); }"
    ".zist-nav-icon.active { color: var(--zist-accent); font-size: 9px; }"
    ".zist-nav-name { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-dim); font-size: 12px; }"
    ".zist-nav-row.selected .zist-nav-name { color: var(--zist-select-ink); }"
    ".zist-nav-hint { padding: 4px 12px 6px 12px; color: var(--zist-muted); font-size: 11px; }"
    ".zist-nav-footer { width: 100%; padding: 5px 12px 7px 12px; flex-shrink: 0; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-dim); font-size: 10px;"
        " background: var(--zist-raised); border-width: 0px; border-top-width: 2px; border-top-color: var(--zist-ink); }"
    ".zist-nav-status { padding-top: 4px; color: var(--zist-warn); font-size: 11px; }"
    ".zist-nav-details { padding: 10px; gap: 6px; flex-shrink: 0; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-raised); overflow: hidden;"
        " shadow-color: var(--zist-ink); shadow-offset-x: 3px; shadow-offset-y: 3px; shadow-blur: 0px; }"
    ".zist-nav-path { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".zist-nav-buttons { gap: 6px; align-items: center; justify-content: end; }"
    ".zist-nav-search { padding: 8px 10px 6px 10px; flex-shrink: 0; }"
    ".zist-nav-section { width: 100%; height: 26px; flex-shrink: 0; gap: 4px; padding: 4px 8px 0px 12px; align-items: center; }"
    ".zist-nav-section-title { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-dim); font-size: 10px; font-weight: bold; letter-spacing: 1px; }"
    ".zist-nav-create { width: 100%; padding: 2px 10px 6px 10px; gap: 4px; flex-shrink: 0; }"
    ".zist-nav-create-hint { padding-left: 4px; color: var(--zist-muted); font-size: 10px; }"
    ".zist-flow-row { width: 100%; height: 40px; flex-shrink: 0; gap: 8px; padding: 0px 10px; align-items: center; justify-content: start; border-radius: 0px; overflow: hidden; background: transparent; border-width: 0px; border-left-width: 3px; border-left-color: transparent; transition: background-color 100ms ease; }"
    ".zist-flow-row:hover { background: var(--zist-hover); }"
    ".zist-flow-row.selected { background: var(--zist-selected); border-left-color: var(--zist-select-ink); }"
    ".zist-flow-text { flex-grow: 1; min-width: 0px; gap: 2px; overflow: hidden; }"
    ".zist-flow-name { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-dim); font-size: 12px; }"
    ".zist-flow-row.selected .zist-flow-name { color: var(--zist-select-ink); }"
    ".zist-flow-name.active { color: var(--zist-text); font-weight: bold; }"
    ".zist-flow-summary { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".zist-flow-badge { flex-shrink: 0; padding: 0px 5px; border-width: 1px; border-color: var(--zist-accent); border-radius: 2px; background: var(--zist-accent-soft); color: var(--zist-accent); font-size: 10px; font-weight: bold; }"
    ".zist-flow-title { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 13px; font-weight: bold; }"
    ".zist-flow-detail { color: var(--zist-dim); font-size: 11px; }"
    ".zist-flow-spacer { flex-grow: 1; }"
    ".zist-flow-card { width: 100%; padding: 6px 13px 11px 10px; flex-shrink: 0; }";

typedef enum { TAB_FILES, TAB_FLOWS, TAB_LIBRARY, TAB_SESSIONS, TAB_SOURCE_CONTROL, TAB_COUNT } Tab;
typedef enum { ASK_NONE, ASK_NEW_FLOW, ASK_RENAME_FLOW, ASK_TRASH_FLOW, ASK_TRASH_DOCUMENT } AskKind;

static const char *const tab_titles[] = {"Project", "Flows", "Library", "Sessions", "Source Control"};
static const char *const tab_tips[] = {
    "Project files", "Flows: switch, create, and manage", "Library: the active flow's instructions and skills",
#ifdef __APPLE__
    "Sessions: this project's conversations (⌘3)",
    "Source control: changes, branches, and submodules (⇧⌘G)",
#else
    "Sessions: this project's conversations (Ctrl+3)",
    "Source control: changes, branches, and submodules (Ctrl+Shift+G)",
#endif
};
static const char *const tab_icons[] = {
    CA_ICON_NF_COD_FILES, CA_ICON_NF_COD_LAYERS, CA_ICON_NF_COD_LIBRARY, CA_ICON_NF_COD_HISTORY,
    CA_ICON_NF_COD_SOURCE_CONTROL,
};
_Static_assert(sizeof(tab_titles) / sizeof(tab_titles[0]) == TAB_COUNT, "Every tab needs a title");
_Static_assert(sizeof(tab_tips) / sizeof(tab_tips[0]) == TAB_COUNT, "Every tab needs a tooltip");
_Static_assert(sizeof(tab_icons) / sizeof(tab_icons[0]) == TAB_COUNT, "Every tab needs an icon");

static const char *flow_menu[] = {"Use this flow", "Open graph", "Rename…", "Duplicate", "Export…", "Move to trash…"};
enum { FLOW_MENU_USE, FLOW_MENU_GRAPH, FLOW_MENU_RENAME, FLOW_MENU_DUPLICATE, FLOW_MENU_EXPORT, FLOW_MENU_TRASH, FLOW_MENU_COUNT };
static const char *document_menu[] = {"Open", "Add to graph", "Move to trash…"};
enum { DOCUMENT_MENU_OPEN, DOCUMENT_MENU_ADD, DOCUMENT_MENU_TRASH, DOCUMENT_MENU_COUNT };

/** A file tree or library row's click and context-menu target; paths are borrowed from the current catalog. */
typedef struct RowAction {
    struct RowAction *next;
    Zist_Navigation *navigation;
    Zist_ProjectEntry *entry;
    const char *path, *name;
    int tab;
    bool skill;
} RowAction;

/** A flow list row's click target; owns a copy of the name so catalog rescans cannot invalidate it. */
typedef struct FlowRow {
    struct FlowRow *next;
    Zist_Navigation *navigation;
    char name[];
} FlowRow;

/** One Library section's New button target. */
struct SectionAction {
    Zist_Navigation *navigation;
    Zist_DocumentKind kind;
};

struct Zist_Navigation {
    Ca_Instance *instance;
    Zist_Dialogs *dialogs;
    Ca_FileBrowser *picker;
    Ca_Div *pane, *flow_list, *flow_card;
    Ca_Button *tabs[TAB_COUNT], *collapse;
    Zist_Project project, library;
    Zist_FlowStore *flows;
    Ca_DynArray instructions, skills;
    Zist_NavigationCallbacks callbacks;
    Tab tab;
    bool collapsed, refreshing, closed, focus_search;
    char *pending_root;
    const char *status;
    struct TabAction { Zist_Navigation *navigation; Tab tab; } tab_actions[TAB_COUNT];
    struct SectionAction sections[2];
    char *selected[TAB_COUNT];
    RowAction *rows;
    FlowRow *flow_rows;
    struct Create {
        bool active;
        Zist_DocumentKind kind;
        char *name;
        Ca_TextInput *input;
    } create;
    /** The open dialog's subject; one dialog of the Inspector's at a time. */
    struct Ask {
        AskKind kind;
        Zist_DocumentKind document;
        char *path, *name;
    } ask;
    char *query, *flow_selected, *transfer;
    Ca_TextInput *search;
};

/** Copy a string into navigation-owned storage. */
static char *own_text(const char *text)
{
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Replace an owned string field with a copy of text, or NULL. Returns false only on allocation failure. */
static bool replace_text(char **field, const char *text)
{
    char *copy = text ? own_text(text) : NULL;
    if (text && !copy) return false;
    free(*field);
    *field = copy;
    return true;
}

/** Redraw the pane, if mounted. */
static void invalidate(Zist_Navigation *navigation)
{
    if (navigation->pane) ca_div_invalidate(navigation->pane);
}

/** Close the inline New instruction or New skill field. */
static void clear_create(Zist_Navigation *navigation)
{
    free(navigation->create.name);
    navigation->create = (struct Create){0};
}

/** Forget the subject of the dialog that was open. */
static void clear_ask(Zist_Navigation *navigation)
{
    free(navigation->ask.path);
    free(navigation->ask.name);
    navigation->ask = (struct Ask){0};
}

/** Release callbacks owned by the previous layout of the active pane. */
static void clear_rows(Zist_Navigation *navigation)
{
    while (navigation->rows) {
        RowAction *row = navigation->rows;
        navigation->rows = row->next;
        free(row);
    }
}

/** Release callbacks owned by the previous layout of the flow list. */
static void clear_flow_rows(Zist_Navigation *navigation)
{
    while (navigation->flow_rows) {
        FlowRow *row = navigation->flow_rows;
        navigation->flow_rows = row->next;
        free(row);
    }
}

/** Point the Library at the active flow's folder and list its documents. */
static void load_library(Zist_Navigation *navigation)
{
    free(navigation->library.root);
    navigation->library.root = zist_flows_directory(navigation->flows, zist_flows_active(navigation->flows));
    if (!navigation->library.root) {
        zist_project_clear_documents(&navigation->instructions);
        zist_project_clear_documents(&navigation->skills);
        return;
    }
    bool listed = zist_project_list_documents(&navigation->library, ZIST_INSTRUCTION, &navigation->instructions);
    listed = zist_project_list_documents(&navigation->library, ZIST_SKILL, &navigation->skills) && listed;
    if (!listed) navigation->status = "Could not read this flow's library";
}

/** Keep selections, forms, and the Library in step with catalog changes. */
static void catalog_event(const Zist_FlowEvent *event, void *context)
{
    Zist_Navigation *navigation = context;
    switch (event->type) {
    case ZIST_FLOWS_CHANGED:
        if (navigation->flow_selected && !zist_flows_find(navigation->flows, navigation->flow_selected)) {
            replace_text(&navigation->flow_selected, NULL);
        }
        if (navigation->flow_list) ca_div_invalidate(navigation->flow_list);
        if (navigation->flow_card) ca_div_invalidate(navigation->flow_card);
        return;
    case ZIST_FLOWS_RENAMED:
        if (navigation->flow_selected && !strcmp(navigation->flow_selected, event->previous)) {
            replace_text(&navigation->flow_selected, event->name);
        }
        if (!strcmp(zist_flows_active(navigation->flows), event->name)) load_library(navigation);
        break;
    case ZIST_FLOWS_ACTIVATED:
        replace_text(&navigation->selected[TAB_LIBRARY], NULL);
        clear_create(navigation);
        load_library(navigation);
        break;
    default:
        return;
    }
    invalidate(navigation);
}

/** Apply the rail's active state and visibility to the Inspector pane. */
static void update_rail(Zist_Navigation *navigation)
{
    for (size_t i = 0; i < TAB_COUNT; ++i) {
        ca_set_style(navigation->tabs[i], !navigation->collapsed && i == (size_t)navigation->tab ?
                     "zist-rail-tab active" : "zist-rail-tab");
    }
    ca_set_hidden(navigation->pane, navigation->collapsed);
    ca_set_text(navigation->collapse, navigation->collapsed ?
                CA_ICON_NF_COD_LAYOUT_SIDEBAR_LEFT_OFF : CA_ICON_NF_COD_LAYOUT_SIDEBAR_LEFT);
}

/** Show a tab, expanding the pane. */
static void open_tab(Zist_Navigation *navigation, Tab tab)
{
    navigation->collapsed = false;
    navigation->tab = tab;
    navigation->status = NULL;
    update_rail(navigation);
    invalidate(navigation);
}

/** Switch to a tab or collapse the pane when its already-active tab is clicked. */
static void select_tab(Ca_Button *button, void *context)
{
    (void)button;
    const struct TabAction *action = context;
    Zist_Navigation *navigation = action->navigation;
    if (navigation->tab == action->tab && !navigation->collapsed) {
        zist_navigation_toggle(navigation);
        return;
    }
    open_tab(navigation, action->tab);
}

/** Toggle the Inspector pane from its rail button. */
static void toggle_pane(Ca_Button *button, void *context)
{
    (void)button;
    zist_navigation_toggle(context);
}

/** Jump from the Library header to the flow switcher. */
static void show_flows_clicked(Ca_Button *button, void *context)
{
    (void)button;
    zist_navigation_command(context, ZIST_NAV_SHOW_FLOWS);
}

/** Defer a project switch until the pane's next layout, outside UI input dispatch. */
static void folder_chosen(const char *const *paths, size_t count, void *context)
{
    Zist_Navigation *navigation = context;
    if (navigation->closed || count == 0) return;
    char *path = own_text(paths[0]);
    if (path) {
        free(navigation->pending_root);
        navigation->pending_root = path;
    } else {
        navigation->status = "Could not open folder";
    }
    invalidate(navigation);
}

/** Open Causality's folder chooser starting at the current project root. */
static void choose_folder(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    if (!navigation->picker) navigation->picker = ca_file_browser_create(navigation->instance);
    if (!navigation->picker || !ca_file_browser_show(navigation->picker, &(Ca_FileBrowserDesc){
        .mode = CA_FILE_BROWSER_SELECT_FOLDER, .title = "Open project folder", .confirm_label = "Open folder",
        .initial_path = navigation->project.root, .on_confirm = folder_chosen, .user_data = navigation,
    })) {
        navigation->status = "Could not open the folder picker";
        invalidate(navigation);
    }
}

/** Queue a refresh of the project tree, flow catalog, and Library on the next layout. */
static void refresh_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    navigation->refreshing = true;
    invalidate(navigation);
}

/** Select a file or Library row and open it in the central workspace. */
static void open_row(RowAction *row)
{
    Zist_Navigation *navigation = row->navigation;
    replace_text(&navigation->selected[row->tab], row->path);
    const char *root = row->tab == TAB_LIBRARY ? navigation->library.root : navigation->project.root;
    if (root) navigation->callbacks.open_file(root, row->path, navigation->callbacks.context);
}

/** Expand a folder or open the clicked file. */
static void select_row(Ca_Button *button, void *context)
{
    (void)button;
    RowAction *row = context;
    Zist_Navigation *navigation = row->navigation;
    if (row->tab != (int)navigation->tab) return;
    navigation->status = NULL;
    if (row->entry && row->entry->kind == ZIST_DIRECTORY) {
        if (row->entry->expanded) row->entry->expanded = false;
        else zist_project_expand(&navigation->project, row->entry);
    } else {
        open_row(row);
    }
    invalidate(navigation);
}

static bool ask_user(Zist_Navigation *navigation, AskKind kind, const char *name, const char *path,
                     Zist_DocumentKind document);
static const char *dialog_result(bool confirmed, const char *text, void *context);

/** Run a Library row's context-menu action. */
static void document_menu_selected(int item, void *context)
{
    RowAction *row = context;
    Zist_Navigation *navigation = row->navigation;
    if (item == DOCUMENT_MENU_OPEN) {
        open_row(row);
    } else if (item == DOCUMENT_MENU_ADD) {
        bool added = navigation->callbacks.add_document(row->name, row->path, row->skill, navigation->callbacks.context);
        navigation->status = added ? NULL : "Could not add this document to the graph";
    } else if (item == DOCUMENT_MENU_TRASH) {
        clear_create(navigation);
        navigation->status = NULL;
        ask_user(navigation, ASK_TRASH_DOCUMENT, row->name, row->path, row->skill ? ZIST_SKILL : ZIST_INSTRUCTION);
    }
    invalidate(navigation);
}

/** Open the inline name field for a new Library document of kind. */
static void start_create(Zist_Navigation *navigation, Zist_DocumentKind kind)
{
    clear_create(navigation);
    navigation->create = (struct Create){.active = true, .kind = kind};
    open_tab(navigation, TAB_LIBRARY);
}

/** Open the inline name field from a section's New button. */
static void create_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const struct SectionAction *section = context;
    start_create(section->navigation, section->kind);
}

/** Retain the new document's name as it is typed. */
static void create_changed(Ca_TextInput *input, void *context)
{
    Zist_Navigation *navigation = context;
    replace_text(&navigation->create.name, ca_input_text(input));
}

/** Create the named document in the active flow, then open it in the central editor. */
static void submit_create(Zist_Navigation *navigation)
{
    if (!navigation->create.active || !navigation->library.root) return;
    const char *name = navigation->create.name ? navigation->create.name : "";
    size_t size = strlen(name) + 4;
    char *content = malloc(size);
    if (!content) return;
    snprintf(content, size, "# %s\n", name);
    const char *error;
    char *path = zist_project_save_document(&navigation->library, navigation->create.kind, NULL, name, NULL,
                                            content, &error);
    free(content);
    navigation->status = error;
    if (path) {
        clear_create(navigation);
        load_library(navigation);
        free(navigation->selected[TAB_LIBRARY]);
        navigation->selected[TAB_LIBRARY] = path;
        navigation->callbacks.open_file(navigation->library.root, path, navigation->callbacks.context);
    }
    invalidate(navigation);
}

/** Draw one file tree or Library row with an optional disclosure chevron; Library rows get a context menu. */
static void draw_row(Zist_Navigation *navigation, const RowAction *source, const char *chevron,
                     const char *icon, const char *icon_style, unsigned depth)
{
    RowAction *row = malloc(sizeof(*row));
    if (!row) return;
    *row = *source;
    row->next = navigation->rows;
    row->navigation = navigation;
    row->tab = (int)navigation->tab;
    navigation->rows = row;
    const char *selected = navigation->selected[navigation->tab];
    ca_reconcile_key(row->path);
    ca_btn_begin(&(Ca_BtnDesc){.height = 24, .style = selected && !strcmp(selected, row->path) ?
        "zist-nav-row selected" : "zist-nav-row", .on_click = select_row, .click_data = row});
    if (depth) {
        ca_div_begin(&(Ca_DivDesc){.width = (float)(depth > 12 ? 12 : depth) * 12.0f});
        ca_div_end();
    }
    if (chevron) ca_text(&(Ca_TextDesc){.text = chevron, .style = "zist-nav-chevron"});
    ca_text(&(Ca_TextDesc){.text = icon, .style = icon_style});
    ca_text(&(Ca_TextDesc){.text = row->name, .style = "zist-nav-name"});
    ca_btn_end();
    if (row->tab == TAB_LIBRARY) {
        ca_context_menu(&(Ca_CtxMenuDesc){.items = document_menu, .item_count = DOCUMENT_MENU_COUNT,
                                          .on_select = document_menu_selected, .select_data = row});
    }
}

/** Draw only expanded file tree branches, including unreadable-directory feedback. */
static void draw_tree(Zist_Navigation *navigation, Zist_ProjectEntry *directory, unsigned depth)
{
    Zist_ProjectEntry **children = directory->children.data;
    for (size_t i = 0; i < directory->children.count; ++i) {
        Zist_ProjectEntry *entry = children[i];
        bool folder = entry->kind == ZIST_DIRECTORY;
        const char *chevron = folder ? entry->expanded ? CA_ICON_NF_COD_CHEVRON_DOWN : CA_ICON_NF_COD_CHEVRON_RIGHT : "";
        const char *icon = CA_ICON_NF_COD_FILE;
        if (folder) icon = entry->expanded ? CA_ICON_NF_COD_FOLDER_OPENED : CA_ICON_NF_COD_FOLDER;
        else if (entry->kind == ZIST_LINK) icon = CA_ICON_NF_COD_FILE_SYMLINK_FILE;
        else if (zist_project_is_markdown(entry->name)) icon = CA_ICON_NF_COD_MARKDOWN;
        draw_row(navigation, &(RowAction){.entry = entry, .path = entry->path, .name = entry->name}, chevron, icon,
                 folder ? "zist-nav-icon folder" : "zist-nav-icon", depth);
        if (entry->expanded) {
            if (entry->unreadable) ca_text(&(Ca_TextDesc){.text = "Folder unavailable", .style = "zist-nav-hint"});
            else draw_tree(navigation, entry, depth + 1);
        }
    }
}

/** Draw an icon button with a tooltip. */
static void icon_button(const char *icon, const char *tip, const char *style, Ca_ClickFn click, void *context)
{
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.text = icon, .style = style, .on_click = click, .click_data = context});
    ca_btn_end();
    ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = tip});
}

/** Draw one Library section: its heading with a New button, the inline name field, and its documents. */
static void draw_section(Zist_Navigation *navigation, Zist_DocumentKind kind)
{
    bool skill = kind == ZIST_SKILL;
    bool creating = navigation->create.active && navigation->create.kind == kind;
    const Ca_DynArray *catalog = skill ? &navigation->skills : &navigation->instructions;
    struct SectionAction *section = &navigation->sections[skill];
    *section = (struct SectionAction){.navigation = navigation, .kind = kind};
    char heading[48];
    snprintf(heading, sizeof(heading), "%s  %zu", skill ? "SKILLS" : "INSTRUCTIONS", catalog->count);
    ca_reconcile_key(skill ? "skills" : "instructions");
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-section"});
    ca_text(&(Ca_TextDesc){.text = heading, .style = "zist-nav-section-title"});
    icon_button(CA_ICON_NF_COD_ADD, skill ? "New skill" : "New instruction", "zist-button icon",
                create_clicked, section);
    ca_div_end();
    if (creating) {
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-create"});
        navigation->create.input = ca_input(&(Ca_InputDesc){
            .text = navigation->create.name ? navigation->create.name : "",
            .placeholder = skill ? "Skill name" : "Instruction name", .height = 26,
            .max_length = ZIST_DOCUMENT_NAME_LIMIT, .style = "zist-input",
            .on_change = create_changed, .change_data = navigation,
        });
        if (navigation->create.input) ca_input_focus(navigation->create.input);
        ca_text(&(Ca_TextDesc){.text = "Enter creates  ·  Esc cancels", .style = "zist-nav-create-hint"});
        ca_div_end();
    }
    const Zist_ProjectDocument *documents = catalog->data;
    for (size_t i = 0; i < catalog->count; ++i) {
        draw_row(navigation, &(RowAction){.path = documents[i].path, .name = documents[i].name, .skill = skill},
                 NULL, skill ? CA_ICON_NF_COD_SPARKLE : CA_ICON_NF_COD_BOOK, "zist-nav-icon", 0);
    }
    if (!catalog->count && !creating) {
        ca_text(&(Ca_TextDesc){.text = skill ? "Reusable procedures. Wire a skill into an agent's Skills input." :
                               "Rules and context. Wire an instruction into an agent's Instructions input.",
                               .wrap = true, .style = "zist-nav-hint"});
    }
}

/** Draw the Library tab: the active flow's instructions and skills. */
static void draw_library(Zist_Navigation *navigation)
{
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-list zist-scroll"});
    draw_section(navigation, ZIST_INSTRUCTION);
    draw_section(navigation, ZIST_SKILL);
    ca_div_end();
    if (navigation->instructions.count || navigation->skills.count) {
        ca_text(&(Ca_TextDesc){.text = "Right-click to add to graph or trash", .style = "zist-nav-footer"});
    }
}

/** Return the flow the details card describes: the selection, else the active flow. */
static const Zist_FlowInfo *shown_flow(const Zist_Navigation *navigation)
{
    const Zist_FlowInfo *info = zist_flows_find(navigation->flows, navigation->flow_selected);
    return info ? info : zist_flows_find(navigation->flows, zist_flows_active(navigation->flows));
}

/** Report whether haystack contains needle, ignoring ASCII case. */
static bool contains_folded(const char *haystack, const char *needle)
{
    size_t length = strlen(needle);
    if (!length) return true;
    for (; *haystack; ++haystack) {
        size_t i = 0;
        while (i < length && haystack[i]) {
            unsigned char a = (unsigned char)haystack[i], b = (unsigned char)needle[i];
            if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
            if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
            if (a != b) break;
            ++i;
        }
        if (i == length) return true;
    }
    return false;
}

/** Make a flow active, reporting failure in the pane. */
static bool activate_flow(Zist_Navigation *navigation, const char *name)
{
    const char *error;
    if (zist_flows_activate(navigation->flows, name, &error)) return true;
    navigation->status = error;
    invalidate(navigation);
    return false;
}

/** Select a flow by name for the details card. */
static bool select_flow(Zist_Navigation *navigation, const char *name)
{
    if (navigation->flow_selected && !strcmp(navigation->flow_selected, name)) return true;
    if (!replace_text(&navigation->flow_selected, name)) return false;
    navigation->status = NULL;
    return true;
}

/** Select a flow row. */
static void flow_row_clicked(Ca_Button *button, void *context)
{
    (void)button;
    FlowRow *row = context;
    if (select_flow(row->navigation, row->name)) invalidate(row->navigation);
}

/** Store the search text and filter the list without rebuilding the search field. */
static void search_changed(Ca_TextInput *input, void *context)
{
    Zist_Navigation *navigation = context;
    replace_text(&navigation->query, ca_input_text(input));
    if (navigation->flow_list) ca_div_invalidate(navigation->flow_list);
}

/** Show a dialog about a flow or Library document. Returns false when another Inspector dialog is open. */
static bool ask_user(Zist_Navigation *navigation, AskKind kind, const char *name, const char *path,
                     Zist_DocumentKind document)
{
    if (navigation->ask.kind != ASK_NONE) return false;
    char heading[ZIST_DOCUMENT_NAME_LIMIT + 48];
    Zist_DialogDesc desc = {.confirm = "OK", .cancel = "Cancel", .on_result = dialog_result, .context = navigation};
    switch (kind) {
    case ASK_NEW_FLOW:
        desc.title = "New flow";
        desc.heading = "New flow";
        desc.message = "Starts as Chat → one agent, with its own instructions and skills.";
        desc.confirm = "Create";
        desc.prompt = true;
        desc.placeholder = "Flow name";
        desc.max_length = ZIST_FLOW_NAME_LIMIT;
        break;
    case ASK_RENAME_FLOW:
        snprintf(heading, sizeof(heading), "Rename “%s”", name);
        desc.title = "Rename flow";
        desc.heading = heading;
        desc.message = "The flow's folder and graph file are renamed with it.";
        desc.confirm = "Rename";
        desc.prompt = true;
        desc.text = name;
        desc.placeholder = "Flow name";
        desc.max_length = ZIST_FLOW_NAME_LIMIT;
        break;
    case ASK_TRASH_FLOW:
        snprintf(heading, sizeof(heading), "Move “%s” to the trash?", name);
        desc.title = "Move flow to trash";
        desc.heading = heading;
        desc.message = "Its graph, instructions, and skills move to ~/.zist/trash, where you can restore them.";
        desc.confirm = "Move to trash";
        desc.danger = true;
        break;
    case ASK_TRASH_DOCUMENT:
        snprintf(heading, sizeof(heading), "Move “%s” to the trash?", name);
        desc.title = document == ZIST_SKILL ? "Move skill to trash" : "Move instruction to trash";
        desc.heading = heading;
        desc.message = "It moves to ~/.zist/trash. Graph nodes that use it are skipped until you remove them.";
        desc.confirm = "Move to trash";
        desc.danger = true;
        break;
    case ASK_NONE:
        return false;
    }
    navigation->ask = (struct Ask){.kind = kind, .document = document, .name = name ? own_text(name) : NULL,
                                   .path = path ? own_text(path) : NULL};
    if ((name && !navigation->ask.name) || (path && !navigation->ask.path) || !zist_dialog_show(navigation->dialogs, &desc)) {
        clear_ask(navigation);
        navigation->status = "Could not open the dialog";
        return false;
    }
    return true;
}

/** Apply the dialog's answer. A rejected name keeps the prompt open and shows the reason. */
static const char *dialog_result(bool confirmed, const char *text, void *context)
{
    Zist_Navigation *navigation = context;
    const char *error = NULL;
    if (confirmed) {
        switch (navigation->ask.kind) {
        case ASK_NEW_FLOW: {
            char *created = zist_flows_add(navigation->flows, text, &error);
            if (!created) return error;
            free(navigation->flow_selected);
            navigation->flow_selected = created;
            if (activate_flow(navigation, created)) navigation->callbacks.show_graph(navigation->callbacks.context);
            break;
        }
        case ASK_RENAME_FLOW:
            if (!zist_flows_rename(navigation->flows, navigation->ask.name, text, &error)) return error;
            break;
        case ASK_TRASH_FLOW:
            if (zist_flows_remove(navigation->flows, navigation->ask.name, &error)) {
                if (navigation->flow_selected && !strcmp(navigation->flow_selected, navigation->ask.name)) {
                    replace_text(&navigation->flow_selected, NULL);
                }
            }
            navigation->status = error;
            break;
        case ASK_TRASH_DOCUMENT:
            if (navigation->library.root &&
                zist_flows_trash_document(navigation->flows, zist_flows_active(navigation->flows),
                                          navigation->ask.document, navigation->ask.path, &error)) {
                navigation->callbacks.document_removed(navigation->library.root, navigation->ask.path,
                                                       navigation->callbacks.context);
                const char *selected = navigation->selected[TAB_LIBRARY];
                if (selected && !strcmp(selected, navigation->ask.path)) {
                    replace_text(&navigation->selected[TAB_LIBRARY], NULL);
                }
                load_library(navigation);
            }
            navigation->status = error;
            break;
        case ASK_NONE:
            break;
        }
    }
    clear_ask(navigation);
    invalidate(navigation);
    return NULL;
}

/** Open the New flow prompt. */
static void new_flow_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    open_tab(navigation, TAB_FLOWS);
    ask_user(navigation, ASK_NEW_FLOW, NULL, NULL, ZIST_INSTRUCTION);
}

/** Open the Rename prompt for the shown flow. */
static void rename_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    const Zist_FlowInfo *info = shown_flow(navigation);
    if (info) ask_user(navigation, ASK_RENAME_FLOW, info->name, NULL, ZIST_INSTRUCTION);
}

/** Open the trash confirmation for the shown flow. */
static void delete_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    const Zist_FlowInfo *info = shown_flow(navigation);
    if (info) ask_user(navigation, ASK_TRASH_FLOW, info->name, NULL, ZIST_INSTRUCTION);
}

/** Copy the shown flow and select the copy. */
static void duplicate_flow(Zist_Navigation *navigation)
{
    const Zist_FlowInfo *info = shown_flow(navigation);
    if (!info) return;
    const char *error;
    char *copy = zist_flows_duplicate(navigation->flows, info->name, &error);
    if (copy) {
        free(navigation->flow_selected);
        navigation->flow_selected = copy;
    }
    open_tab(navigation, TAB_FLOWS);
    navigation->status = copy ? NULL : error;
}

/** Copy the shown flow from its card. */
static void duplicate_clicked(Ca_Button *button, void *context)
{
    (void)button;
    duplicate_flow(context);
}

/** Make the shown flow active. */
static void use_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    const Zist_FlowInfo *info = shown_flow(navigation);
    if (info && activate_flow(navigation, info->name)) invalidate(navigation);
}

/** Make the shown flow active and bring its graph into view. */
static void graph_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    const Zist_FlowInfo *info = shown_flow(navigation);
    if (info && activate_flow(navigation, info->name)) navigation->callbacks.show_graph(navigation->callbacks.context);
}

/** Export the flow named by the pending transfer into the chosen folder. */
static void export_folder_chosen(const char *const *paths, size_t count, void *context)
{
    Zist_Navigation *navigation = context;
    if (navigation->closed || count == 0 || !navigation->transfer) return;
    const char *error;
    char *exported = zist_flows_export(navigation->flows, navigation->transfer, paths[0], &error);
    if (exported) {
        char message[ZIST_FLOW_NAME_LIMIT + 32];
        snprintf(message, sizeof(message), "Exported “%s”", navigation->transfer);
        zist_dialog_show(navigation->dialogs, &(Zist_DialogDesc){
            .title = "Export flow", .heading = message,
            .message = "The flow was saved as one compressed .zf file. Share it, then import it on any machine.",
            .detail = exported, .confirm = "OK"});
        navigation->status = NULL;
    } else {
        navigation->status = error;
    }
    free(exported);
    replace_text(&navigation->transfer, NULL);
    invalidate(navigation);
}

/** Import the flow file the user chose and select it. */
static void import_file_chosen(const char *const *paths, size_t count, void *context)
{
    Zist_Navigation *navigation = context;
    if (navigation->closed || count == 0) return;
    const char *error;
    char *name = zist_flows_import(navigation->flows, paths[0], &error);
    if (name) {
        free(navigation->flow_selected);
        navigation->flow_selected = name;
        navigation->status = NULL;
    } else {
        navigation->status = error;
        zist_dialog_show(navigation->dialogs, &(Zist_DialogDesc){
            .title = "Import flow", .heading = "Could not import this flow", .message = error,
            .detail = paths[0], .confirm = "OK"});
    }
    invalidate(navigation);
}

/** Open the folder chooser for a flow transfer, starting at the user's home or the last project. */
static bool choose_transfer_folder(Zist_Navigation *navigation, const char *title, const char *confirm,
                                   Ca_FileBrowserFn chosen)
{
    if (!navigation->picker) navigation->picker = ca_file_browser_create(navigation->instance);
    return navigation->picker && ca_file_browser_show(navigation->picker, &(Ca_FileBrowserDesc){
        .mode = CA_FILE_BROWSER_SELECT_FOLDER, .title = title, .confirm_label = confirm,
        .initial_path = navigation->project.root, .on_confirm = chosen, .user_data = navigation,
    });
}

/** Choose a folder to export the shown flow into. */
static void export_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    const Zist_FlowInfo *info = shown_flow(navigation);
    if (!info || !replace_text(&navigation->transfer, info->name)) return;
    if (!choose_transfer_folder(navigation, "Export flow: choose where to save the .zf file", "Save here", export_folder_chosen)) {
        navigation->status = "Could not open the folder picker";
        invalidate(navigation);
    }
}

/** Choose the .zf file of a flow to import. */
static void import_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    static const char *const extensions[] = {"zf"};
    static const Ca_FileFilter filters[] = {{"Zist flow (.zf)", extensions, 1}, {"All files", NULL, 0}};
    if (!navigation->picker) navigation->picker = ca_file_browser_create(navigation->instance);
    if (!navigation->picker || !ca_file_browser_show(navigation->picker, &(Ca_FileBrowserDesc){
            .mode = CA_FILE_BROWSER_OPEN_FILES, .title = "Import flow", .confirm_label = "Import",
            .initial_path = navigation->project.root, .filters = filters, .filter_count = 2,
            .on_confirm = import_file_chosen, .user_data = navigation})) {
        navigation->status = "Could not open the file picker";
        invalidate(navigation);
    }
}

/** Run a flow row's context-menu action on that flow. */
static void flow_menu_selected(int item, void *context)
{
    FlowRow *row = context;
    Zist_Navigation *navigation = row->navigation;
    if (!select_flow(navigation, row->name)) return;
    switch (item) {
    case FLOW_MENU_USE: use_clicked(NULL, navigation); break;
    case FLOW_MENU_GRAPH: graph_clicked(NULL, navigation); break;
    case FLOW_MENU_RENAME: rename_clicked(NULL, navigation); break;
    case FLOW_MENU_DUPLICATE: duplicate_flow(navigation); break;
    case FLOW_MENU_EXPORT: export_clicked(NULL, navigation); break;
    case FLOW_MENU_TRASH: delete_clicked(NULL, navigation); break;
    default: break;
    }
    invalidate(navigation);
}

/** Draw the filtered flow rows, each with a context menu. */
static void build_flow_list(Ca_Div *div, void *context)
{
    (void)div;
    Zist_Navigation *navigation = context;
    clear_flow_rows(navigation);
    size_t count;
    const Zist_FlowInfo *flows = zist_flows_list(navigation->flows, &count);
    const char *active = zist_flows_active(navigation->flows);
    const Zist_FlowInfo *shown = shown_flow(navigation);
    const char *query = navigation->query ? navigation->query : "";
    size_t visible = 0;
    for (size_t i = 0; i < count; ++i) {
        const Zist_FlowInfo *info = &flows[i];
        if (!contains_folded(info->name, query) && !contains_folded(info->summary, query)) continue;
        size_t length = strlen(info->name) + 1;
        FlowRow *row = malloc(sizeof(*row) + length);
        if (!row) break;
        row->next = navigation->flow_rows;
        row->navigation = navigation;
        memcpy(row->name, info->name, length);
        navigation->flow_rows = row;
        ++visible;
        bool is_active = !strcmp(info->name, active);
        ca_reconcile_key(info->name);
        ca_btn_begin(&(Ca_BtnDesc){.height = 44, .style = info == shown ? "zist-flow-row selected" : "zist-flow-row",
            .on_click = flow_row_clicked, .click_data = row});
        ca_text(&(Ca_TextDesc){.text = is_active ? CA_ICON_NF_COD_CIRCLE_LARGE_FILLED : CA_ICON_NF_COD_LAYERS,
                               .style = is_active ? "zist-nav-icon active" : "zist-nav-icon"});
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-flow-text"});
        ca_text(&(Ca_TextDesc){.text = info->name, .style = is_active ? "zist-flow-name active" : "zist-flow-name"});
        ca_text(&(Ca_TextDesc){.text = info->summary, .style = "zist-flow-summary"});
        ca_div_end();
        ca_btn_end();
        ca_context_menu(&(Ca_CtxMenuDesc){.items = flow_menu, .item_count = FLOW_MENU_COUNT,
                                          .on_select = flow_menu_selected, .select_data = row});
    }
    if (!visible) {
        ca_text(&(Ca_TextDesc){.text = count ? "No flows match your search" : "No flows yet",
                               .wrap = true, .style = "zist-nav-hint"});
    }
}

/** Count a flow's Library documents for its details card. */
static void count_library(const Zist_Navigation *navigation, const char *name, size_t *instructions, size_t *skills)
{
    *instructions = *skills = 0;
    Zist_Project library = {.root = zist_flows_directory(navigation->flows, name)};
    if (!library.root) return;
    Ca_DynArray documents;
    ca_dyn_array_init(&documents, sizeof(Zist_ProjectDocument));
    if (zist_project_list_documents(&library, ZIST_INSTRUCTION, &documents)) *instructions = documents.count;
    if (zist_project_list_documents(&library, ZIST_SKILL, &documents)) *skills = documents.count;
    zist_project_clear_documents(&documents);
    ca_dyn_array_destroy(&documents);
    free(library.root);
}

/** Draw the shown flow's details and actions, or its Rename or trash form. */
static void build_flow_card(Ca_Div *div, void *context)
{
    (void)div;
    Zist_Navigation *navigation = context;
    const Zist_FlowInfo *info = shown_flow(navigation);
    if (!info) return;
    bool is_active = !strcmp(info->name, zist_flows_active(navigation->flows));
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-details"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-heading"});
    ca_text(&(Ca_TextDesc){.text = info->name, .style = "zist-flow-title"});
    if (is_active) ca_text(&(Ca_TextDesc){.text = "Active", .style = "zist-flow-badge"});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = info->summary, .wrap = true, .style = "zist-flow-detail"});
    size_t instructions, skills;
    count_library(navigation, info->name, &instructions, &skills);
    char counts[96];
    snprintf(counts, sizeof(counts), "%zu %s  ·  %zu %s", instructions,
             instructions == 1 ? "instruction" : "instructions", skills, skills == 1 ? "skill" : "skills");
    ca_text(&(Ca_TextDesc){.text = counts, .style = "zist-nav-path"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-actions"});
    if (!is_active) {
        Ca_Button *use = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_CHECK "  Use",
            .style = "zist-button primary", .on_click = use_clicked, .click_data = navigation});
        ca_btn_end();
        ca_tooltip_for_widget(use, &(Ca_TooltipDesc){.text = "Send chat messages through this flow"});
    }
    ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_TYPE_HIERARCHY "  Graph",
        .style = is_active ? "zist-button primary" : "zist-button", .on_click = graph_clicked,
        .click_data = navigation});
    ca_btn_end();
    ca_div_begin(&(Ca_DivDesc){.style = "zist-flow-spacer"});
    ca_div_end();
    icon_button(CA_ICON_NF_COD_EDIT, "Rename", "zist-button icon", rename_clicked, navigation);
    icon_button(CA_ICON_NF_COD_COPY, "Duplicate", "zist-button icon", duplicate_clicked, navigation);
    icon_button(CA_ICON_NF_COD_EXPORT, "Export as a .zf file", "zist-button icon", export_clicked, navigation);
    icon_button(CA_ICON_NF_COD_TRASH, "Move to trash", "zist-button icon danger", delete_clicked, navigation);
    ca_div_end();
    ca_div_end();
}

/** Draw the Flows tab: search, the list, and the details card. */
static void draw_flows(Zist_Navigation *navigation)
{
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-search"});
    navigation->search = ca_input(&(Ca_InputDesc){.text = navigation->query ? navigation->query : "",
        .placeholder = CA_ICON_NF_COD_SEARCH "  Search flows", .height = 26, .max_length = 128, .style = "zist-input",
        .on_change = search_changed, .change_data = navigation});
    ca_div_end();
    if (navigation->focus_search && navigation->search) ca_input_focus(navigation->search);
    navigation->focus_search = false;
    navigation->flow_list = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-list zist-scroll"});
    ca_div_end();
    navigation->flow_card = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-flow-card"});
    ca_div_end();
    if (navigation->flow_list) ca_div_set_builder(navigation->flow_list, build_flow_list, navigation);
    if (navigation->flow_card) ca_div_set_builder(navigation->flow_card, build_flow_card, navigation);
}

/** Apply a queued project switch and refresh on the next layout, outside input dispatch. */
static void apply_pending(Zist_Navigation *navigation)
{
    if (navigation->pending_root) {
        if (zist_project_open(&navigation->project, navigation->pending_root)) {
            replace_text(&navigation->selected[TAB_FILES], NULL);
            navigation->status = NULL;
            navigation->callbacks.project_changed(navigation->project.root, navigation->callbacks.context);
        } else {
            navigation->status = "Could not open this folder";
        }
        free(navigation->pending_root);
        navigation->pending_root = NULL;
    }
    if (navigation->refreshing) {
        navigation->refreshing = false;
        bool refreshed = zist_project_refresh(&navigation->project) && zist_flows_refresh(navigation->flows);
        navigation->status = refreshed ? NULL : "Could not refresh";
        load_library(navigation);
    }
}

/** Draw the pane header: title, tab actions, and the project or flow it belongs to. */
static void draw_header(Zist_Navigation *navigation)
{
    Tab tab = navigation->tab;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-header"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-heading"});
    ca_text(&(Ca_TextDesc){.text = tab_titles[tab], .style = "zist-nav-title"});
    if (tab == TAB_FLOWS) {
        icon_button(CA_ICON_NF_COD_ADD, "New flow", "zist-button icon", new_flow_clicked, navigation);
        icon_button(CA_ICON_NF_COD_FOLDER_OPENED, "Import a flow from a .zf file", "zist-button icon", import_clicked,
                    navigation);
    }
    icon_button(CA_ICON_NF_COD_REFRESH, "Refresh", "zist-button icon", refresh_clicked, navigation);
    if (tab == TAB_FILES) {
        icon_button(CA_ICON_NF_COD_FOLDER_OPENED, "Open project folder", "zist-button icon", choose_folder, navigation);
    }
    ca_div_end();
    if (tab == TAB_FILES) {
        const char *name = zist_project_basename(navigation->project.root);
        Ca_Label *root = ca_text(&(Ca_TextDesc){.text = *name ? name : navigation->project.root,
                                                .style = "zist-project-name"});
        ca_tooltip_for_widget(root, &(Ca_TooltipDesc){.text = navigation->project.root});
    } else if (tab == TAB_FLOWS) {
        Ca_Label *root = ca_text(&(Ca_TextDesc){.text = "Shared across projects · ~/.zist/flows",
                                                .style = "zist-project-name"});
        ca_tooltip_for_widget(root, &(Ca_TooltipDesc){.text = zist_flows_root(navigation->flows)});
    } else {
        char label[ZIST_FLOW_NAME_LIMIT + 16];
        snprintf(label, sizeof(label), "%s  %s", CA_ICON_NF_COD_LAYERS, zist_flows_active(navigation->flows));
        ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-actions"});
        Ca_Button *flow = ca_btn_begin(&(Ca_BtnDesc){.text = label, .style = "zist-nav-context",
            .on_click = show_flows_clicked, .click_data = navigation});
        ca_btn_end();
        ca_div_end();
        ca_tooltip_for_widget(flow, &(Ca_TooltipDesc){.text = "The active flow's library. Click to switch flows."});
    }
    if (navigation->status) {
        ca_text(&(Ca_TextDesc){.text = navigation->status, .wrap = true, .style = "zist-nav-status"});
    }
    ca_div_end();
}

/** Rebuild only the Inspector pane after navigation or filesystem changes. */
static void build_pane(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_Navigation *navigation = context;
    clear_rows(navigation);
    navigation->search = NULL;
    navigation->flow_list = NULL;
    navigation->flow_card = NULL;
    navigation->create.input = NULL;
    if (navigation->callbacks.source_control) navigation->callbacks.source_control(false, navigation->callbacks.context);
    if (navigation->callbacks.sessions) navigation->callbacks.sessions(false, false, navigation->callbacks.context);
    apply_pending(navigation);
    ca_reconcile_key(tab_titles[navigation->tab]);
    if (navigation->tab == TAB_SOURCE_CONTROL) {
        if (navigation->status) ca_text(&(Ca_TextDesc){.text = navigation->status, .wrap = true, .style = "zist-nav-status"});
        if (navigation->callbacks.source_control) navigation->callbacks.source_control(true, navigation->callbacks.context);
        return;
    }
    if (navigation->tab == TAB_SESSIONS) {
        if (navigation->callbacks.sessions) {
            navigation->callbacks.sessions(true, navigation->focus_search, navigation->callbacks.context);
        }
        navigation->focus_search = false;
        return;
    }
    draw_header(navigation);
    if (navigation->tab == TAB_FLOWS) {
        draw_flows(navigation);
    } else if (navigation->tab == TAB_LIBRARY) {
        draw_library(navigation);
    } else {
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-list zist-scroll"});
        draw_tree(navigation, navigation->project.tree, 0);
        if (!navigation->project.tree->children.count) {
            ca_text(&(Ca_TextDesc){.text = "This folder is empty", .style = "zist-nav-hint"});
        }
        ca_div_end();
    }
}

Zist_Navigation *zist_navigation_create(Ca_Instance *instance, Zist_Dialogs *dialogs, const char *directory,
                                        Zist_FlowStore *flows, const Zist_NavigationCallbacks *callbacks)
{
    Zist_Navigation *navigation = calloc(1, sizeof(*navigation));
    if (!navigation) return NULL;
    navigation->instance = instance;
    navigation->dialogs = dialogs;
    navigation->flows = flows;
    navigation->callbacks = *callbacks;
    ca_dyn_array_init(&navigation->instructions, sizeof(Zist_ProjectDocument));
    ca_dyn_array_init(&navigation->skills, sizeof(Zist_ProjectDocument));
    if (!zist_project_open(&navigation->project, directory) || !zist_flows_observe(flows, catalog_event, navigation)) {
        zist_navigation_destroy(navigation);
        return NULL;
    }
    load_library(navigation);
    return navigation;
}

/** Open the settings page from the rail's gear. */
static void settings_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    if (navigation->callbacks.show_settings) navigation->callbacks.show_settings(navigation->callbacks.context);
}

void zist_navigation_mount_rail(Zist_Navigation *navigation)
{
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-rail"});
    for (size_t i = 0; i < TAB_COUNT; ++i) {
        navigation->tab_actions[i] = (struct TabAction){.navigation = navigation, .tab = (Tab)i};
        navigation->tabs[i] = ca_btn_begin(&(Ca_BtnDesc){
            .style = i == (size_t)navigation->tab ? "zist-rail-tab active" : "zist-rail-tab",
            .on_click = select_tab, .click_data = &navigation->tab_actions[i]});
        ca_text(&(Ca_TextDesc){.text = tab_icons[i], .style = "zist-rail-icon"});
        ca_btn_end();
        ca_tooltip_for_widget(navigation->tabs[i], &(Ca_TooltipDesc){.text = tab_tips[i]});
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-rail-spacer"});
    ca_div_end();
    Ca_Button *settings = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_SETTINGS_GEAR,
        .style = "zist-rail-tab", .on_click = settings_clicked, .click_data = navigation});
    ca_btn_end();
#ifdef __APPLE__
    ca_tooltip_for_widget(settings, &(Ca_TooltipDesc){.text = "Settings (⌘,)"});
#else
    ca_tooltip_for_widget(settings, &(Ca_TooltipDesc){.text = "Settings (Ctrl+,)"});
#endif
    navigation->collapse = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_LAYOUT_SIDEBAR_LEFT,
        .style = "zist-rail-tab", .on_click = toggle_pane, .click_data = navigation});
    ca_btn_end();
#ifdef __APPLE__
    ca_tooltip_for_widget(navigation->collapse, &(Ca_TooltipDesc){.text = "Toggle sidebar (⌘B)"});
#else
    ca_tooltip_for_widget(navigation->collapse, &(Ca_TooltipDesc){.text = "Toggle sidebar (Ctrl+B)"});
#endif
    ca_div_end();
}

bool zist_navigation_mount_pane(Zist_Navigation *navigation)
{
    navigation->pane = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-pane"});
    ca_div_end();
    return ca_div_set_builder(navigation->pane, build_pane, navigation) != NULL;
}

void zist_navigation_toggle(Zist_Navigation *navigation)
{
    if (!navigation || !navigation->pane) return;
    navigation->collapsed = !navigation->collapsed;
    update_rail(navigation);
    if (!navigation->collapsed) invalidate(navigation);
}

void zist_navigation_command(Zist_Navigation *navigation, Zist_NavigationCommand command)
{
    if (!navigation || !navigation->pane) return;
    switch (command) {
    case ZIST_NAV_SHOW_FILES:
        open_tab(navigation, TAB_FILES);
        break;
    case ZIST_NAV_SHOW_FLOWS:
        navigation->focus_search = true;
        open_tab(navigation, TAB_FLOWS);
        break;
    case ZIST_NAV_SHOW_LIBRARY:
        open_tab(navigation, TAB_LIBRARY);
        break;
    case ZIST_NAV_SHOW_SOURCE_CONTROL:
        open_tab(navigation, TAB_SOURCE_CONTROL);
        break;
    case ZIST_NAV_SHOW_SESSIONS:
        navigation->focus_search = true;
        open_tab(navigation, TAB_SESSIONS);
        break;
    case ZIST_NAV_NEW_FLOW:
        new_flow_clicked(NULL, navigation);
        break;
    case ZIST_NAV_RENAME_FLOW:
    case ZIST_NAV_DUPLICATE_FLOW:
    case ZIST_NAV_EXPORT_FLOW:
    case ZIST_NAV_TRASH_FLOW:
        if (!replace_text(&navigation->flow_selected, zist_flows_active(navigation->flows))) return;
        open_tab(navigation, TAB_FLOWS);
        if (command == ZIST_NAV_RENAME_FLOW) rename_clicked(NULL, navigation);
        else if (command == ZIST_NAV_TRASH_FLOW) delete_clicked(NULL, navigation);
        else if (command == ZIST_NAV_EXPORT_FLOW) export_clicked(NULL, navigation);
        else duplicate_flow(navigation);
        break;
    case ZIST_NAV_IMPORT_FLOW:
        open_tab(navigation, TAB_FLOWS);
        import_clicked(NULL, navigation);
        break;
    case ZIST_NAV_NEW_INSTRUCTION:
        start_create(navigation, ZIST_INSTRUCTION);
        break;
    case ZIST_NAV_NEW_SKILL:
        start_create(navigation, ZIST_SKILL);
        break;
    case ZIST_NAV_OPEN_FOLDER:
        open_tab(navigation, TAB_FILES);
        choose_folder(NULL, navigation);
        break;
    case ZIST_NAV_REFRESH:
        refresh_clicked(NULL, navigation);
        break;
    }
}

bool zist_navigation_key(Zist_Navigation *navigation, const Ca_Event *event)
{
    if (!navigation || event->key.mods) return false;
    bool enter = event->key.key == CA_KEY_ENTER, escape = event->key.key == CA_KEY_ESCAPE;
    if (!enter && !escape) return false;
    if (navigation->create.active && navigation->create.input && ca_input_is_focused(navigation->create.input)) {
        if (enter) {
            submit_create(navigation);
        } else {
            clear_create(navigation);
            navigation->status = NULL;
            invalidate(navigation);
        }
        return true;
    }
    return false;
}

bool zist_navigation_source_control_visible(const Zist_Navigation *navigation)
{
    return navigation && !navigation->collapsed && navigation->tab == TAB_SOURCE_CONTROL;
}

void zist_navigation_open_folder(Zist_Navigation *navigation, const char *path)
{
    if (!navigation || !path || !replace_text(&navigation->pending_root, path)) return;
    invalidate(navigation);
}

const char *zist_navigation_root(const Zist_Navigation *navigation)
{
    return navigation->project.root;
}

bool zist_navigation_is_editing(const Zist_Navigation *navigation)
{
    return navigation && navigation->create.active;
}

void zist_navigation_close_picker(Zist_Navigation *navigation)
{
    if (!navigation) return;
    navigation->closed = true;
    ca_file_browser_destroy(navigation->picker);
    navigation->picker = NULL;
}

void zist_navigation_destroy(Zist_Navigation *navigation)
{
    if (!navigation) return;
    clear_rows(navigation);
    clear_flow_rows(navigation);
    for (size_t i = 0; i < TAB_COUNT; ++i) free(navigation->selected[i]);
    clear_create(navigation);
    clear_ask(navigation);
    free(navigation->transfer);
    free(navigation->pending_root);
    free(navigation->query);
    free(navigation->flow_selected);
    zist_project_clear_documents(&navigation->instructions);
    zist_project_clear_documents(&navigation->skills);
    ca_dyn_array_destroy(&navigation->instructions);
    ca_dyn_array_destroy(&navigation->skills);
    free(navigation->library.root);
    zist_project_destroy(&navigation->project);
    free(navigation);
}
