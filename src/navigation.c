#include "navigation.h"
#include "project.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <causality_config.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

_Static_assert(ZIST_DOCUMENT_LIMIT < CA_INPUT_TEXT_MAX, "Zist documents must fit the Causality editor");

const char zist_navigation_css[] =
    ".zist-nav-rail { width: 44px; padding: 8px 6px; gap: 4px; flex-shrink: 0;"
        " overflow: hidden; background: var(--zist-surface); }"
    ".zist-rail-tab { width: 32px; height: 32px; padding: 0px; flex-shrink: 0;"
        " justify-content: center; align-items: center; border-width: 0px; border-radius: 6px;"
        " background: transparent; color: var(--zist-muted);"
        " transition: background-color 120ms ease, color 120ms ease; }"
    ".zist-rail-tab:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".zist-rail-tab.active { background: var(--zist-selected); color: var(--zist-accent); }"
    ".zist-rail-icon { font-size: 16px; }"
    ".zist-rail-spacer { flex-grow: 1; }"
    ".zist-nav-pane { min-width: 0px; min-height: 0px; overflow: hidden; background: var(--zist-surface); }"
    ".zist-nav-header { width: 100%; padding: 10px 8px 6px 14px; gap: 2px; flex-shrink: 0; overflow: hidden; }"
    ".zist-nav-heading { width: 100%; height: 26px; gap: 2px; align-items: center; }"
    ".zist-nav-title { flex-grow: 1; min-width: 0px; color: var(--zist-text); font-size: 13px; font-weight: bold; }"
    ".zist-project-name { color: var(--zist-muted); font-size: 11px; }"
    ".zist-nav-actions { gap: 4px; align-items: center; }"
    ".zist-nav-list { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; padding: 2px 6px 8px 6px;"
        " overflow-y: auto; overflow-x: hidden; }"
    ".zist-nav-row { width: 100%; height: 26px; flex-shrink: 0; gap: 6px; padding: 0px 8px;"
        " align-items: center; justify-content: start; border-width: 0px; border-radius: 5px; overflow: hidden;"
        " background: transparent; transition: background-color 100ms ease; }"
    ".zist-nav-row:hover { background: var(--zist-hover); }"
    ".zist-nav-row.selected { background: var(--zist-selected); }"
    ".zist-nav-chevron { width: 12px; flex-shrink: 0; color: var(--zist-faint); font-size: 11px; }"
    ".zist-nav-icon { width: 16px; flex-shrink: 0; color: var(--zist-muted); font-size: 13px; }"
    ".zist-nav-icon.folder { color: #7fae98; }"
    ".zist-nav-name { min-width: 0px; color: var(--zist-dim); font-size: 12px; }"
    ".zist-nav-row.selected .zist-nav-name { color: var(--zist-text); }"
    ".zist-nav-hint { padding: 6px 14px; color: var(--zist-muted); font-size: 11px; }"
    ".zist-nav-status { padding-top: 4px; color: var(--zist-warn); font-size: 11px; }"
    ".zist-nav-details { margin: 0px 8px 8px 8px; padding: 10px; gap: 8px; flex-shrink: 0;"
        " border-radius: 7px; background: var(--zist-raised); overflow: hidden; }"
    ".zist-nav-path { color: var(--zist-muted); font-size: 11px; }"
    ".zist-nav-edit { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px;"
        " overflow: hidden; padding: 4px 8px 10px 8px; gap: 8px; }"
    ".zist-nav-body { flex-grow: 1; flex-basis: 1px; min-height: 48px; }"
    ".zist-nav-buttons { gap: 4px; align-items: center; justify-content: end; }";

typedef enum { TAB_FILES, TAB_INSTRUCTIONS, TAB_SKILLS, TAB_COUNT } Tab;

static const char *const tab_titles[] = {"Files", "Instructions", "Skills"};
static const char *const tab_icons[] = {CA_ICON_NF_COD_FILES, CA_ICON_NF_COD_BOOK, CA_ICON_NF_COD_CHIP};

typedef struct RowAction {
    struct RowAction *next;
    Zist_Navigation *navigation;
    Zist_ProjectEntry *entry;
    const char *path, *name;
    Tab tab;
} RowAction;

struct Zist_Navigation {
    Ca_Instance *instance;
    Ca_FileBrowser *picker;
    Ca_Div *pane;
    Ca_Button *tabs[TAB_COUNT], *collapse;
    Zist_Project project;
    Zist_DocumentNodeFn add_node;
    Zist_OpenFileFn open_file;
    void *context;
    Tab tab;
    bool collapsed, refreshing, closed;
    char *pending_root;
    const char *status;
    struct TabAction { Zist_Navigation *navigation; Tab tab; } tab_actions[TAB_COUNT];
    struct Selection { char *path, *name; } selected[TAB_COUNT];
    RowAction *rows;
    struct Draft {
        bool active;
        Tab tab;
        char *path, *name, *content, *original;
        Ca_TextInput *name_input, *content_input;
    } draft;
};

/** Copy a selection or queued project path into navigation-owned storage. */
static char *copy_selection(const char *text)
{
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Return the managed document kind corresponding to one library tab. */
static Zist_DocumentKind document_kind(Tab tab)
{
    return tab == TAB_SKILLS ? ZIST_SKILL : ZIST_INSTRUCTION;
}

/** Dispose of a finished or explicitly cancelled draft. */
static void clear_draft(Zist_Navigation *navigation)
{
    free(navigation->draft.path);
    free(navigation->draft.name);
    free(navigation->draft.content);
    free(navigation->draft.original);
    navigation->draft = (struct Draft){0};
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

/** Clear the active document selections after changing project roots. */
static void clear_selections(Zist_Navigation *navigation)
{
    for (size_t i = 0; i < TAB_COUNT; ++i) {
        free(navigation->selected[i].path);
        free(navigation->selected[i].name);
        navigation->selected[i] = (struct Selection){0};
    }
}

/** Apply the rail's active state and visibility to the inspector pane. */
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

/** Switch to a tab or collapse the pane when its already-active tab is clicked. */
static void select_tab(Ca_Button *button, void *context)
{
    (void)button;
    const struct TabAction *action = context;
    Zist_Navigation *navigation = action->navigation;
    navigation->collapsed = navigation->tab == action->tab && !navigation->collapsed;
    navigation->tab = action->tab;
    navigation->status = NULL;
    update_rail(navigation);
    if (!navigation->collapsed) ca_div_invalidate(navigation->pane);
}

/** Toggle the Inspector pane from its rail button. */
static void toggle_pane(Ca_Button *button, void *context)
{
    (void)button;
    zist_navigation_toggle(context);
}

/** Defer a project switch until the pane's next layout, outside UI input dispatch. */
static void folder_chosen(const char *const *paths, size_t count, void *context)
{
    Zist_Navigation *navigation = context;
    if (navigation->closed || navigation->draft.active || count == 0) return;
    char *path = copy_selection(paths[0]);
    if (path) {
        free(navigation->pending_root);
        navigation->pending_root = path;
    } else {
        navigation->status = "Could not open folder";
    }
    ca_div_invalidate(navigation->pane);
}

/** Open Causality's folder chooser starting at the current project root. */
static void choose_folder(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    if (navigation->draft.active) return;
    if (!navigation->picker) navigation->picker = ca_file_browser_create(navigation->instance);
    if (!navigation->picker || !ca_file_browser_show(navigation->picker, &(Ca_FileBrowserDesc){
        .mode = CA_FILE_BROWSER_SELECT_FOLDER, .title = "Open project folder", .confirm_label = "Open folder",
        .initial_path = navigation->project.root, .on_confirm = folder_chosen, .user_data = navigation,
    })) {
        navigation->status = "Could not open the folder picker";
        ca_div_invalidate(navigation->pane);
    }
}

/** Queue a project refresh while preserving the current file and expanded folders. */
static void refresh_project(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    navigation->refreshing = true;
    ca_div_invalidate(navigation->pane);
}

/** Expand a folder or open the selected file in the central workspace. */
static void select_row(Ca_Button *button, void *context)
{
    (void)button;
    RowAction *row = context;
    Zist_Navigation *navigation = row->navigation;
    if (row->tab != navigation->tab) return;
    navigation->status = NULL;
    if (row->entry && row->entry->kind == ZIST_DIRECTORY) {
        if (row->entry->expanded) row->entry->expanded = false;
        else zist_project_expand(&navigation->project, row->entry);
    } else {
        char *path = copy_selection(row->path);
        char *name = copy_selection(row->name);
        if (path && name) {
            struct Selection *selection = &navigation->selected[navigation->tab];
            free(selection->path);
            free(selection->name);
            *selection = (struct Selection){.path = path, .name = name};
        } else {
            free(path);
            free(name);
        }
        navigation->open_file(navigation->project.root, row->path, navigation->context);
    }
    ca_div_invalidate(navigation->pane);
}

/** Add the selected Zist library document to the graph. */
static void add_selected(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    if (navigation->tab == TAB_FILES) return;
    const struct Selection *selection = &navigation->selected[navigation->tab];
    if (!selection->path) return;
    Zist_DocumentKind kind = document_kind(navigation->tab);
    const char *note;
    char *content = zist_project_read_document(&navigation->project, kind, selection->path, &note);
    char *absolute = content ? zist_project_resolve_file(&navigation->project, selection->path) : NULL;
    bool skill = kind == ZIST_SKILL;
    if (!absolute || !navigation->add_node(selection->name, absolute, skill, navigation->context)) {
        navigation->status = content ? "Could not add this document" : note;
    } else {
        navigation->status = skill ? "Skill node added" : "Instruction node added";
    }
    free(content);
    free(absolute);
    ca_div_invalidate(navigation->pane);
}

/** Start an empty Zist-authored document in the selected library. */
static void create_document(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    if (navigation->tab == TAB_FILES || navigation->draft.active) return;
    navigation->draft = (struct Draft){.active = true, .tab = navigation->tab};
    navigation->status = NULL;
    ca_div_invalidate(navigation->pane);
}

/** Open an existing library document for editing and remember its saved contents. */
static void edit_document(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    if (navigation->tab == TAB_FILES || navigation->draft.active) return;
    const struct Selection *selection = &navigation->selected[navigation->tab];
    const char *note = NULL;
    char *original = selection->path ?
        zist_project_read_document(&navigation->project, document_kind(navigation->tab), selection->path, &note) : NULL;
    char *path = original ? copy_selection(selection->path) : NULL;
    char *content = original ? copy_selection(original) : NULL;
    if (content && path) {
        navigation->draft = (struct Draft){.active = true, .tab = navigation->tab,
            .path = path, .content = content, .original = original};
        navigation->status = NULL;
    } else {
        free(original);
        free(path);
        free(content);
        navigation->status = note ? note : "Could not open the document";
    }
    ca_div_invalidate(navigation->pane);
}

/** Retain in-progress text through tab switches and pane rebuilds. */
static void draft_changed(Ca_TextInput *input, void *context)
{
    char **field = context;
    char *copy = copy_selection(ca_input_text(input));
    if (copy) {
        free(*field);
        *field = copy;
    }
}

/** Save the current draft and select the resulting document. */
static void save_document(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    struct Draft *draft = &navigation->draft;
    if (!draft->active || draft->tab != navigation->tab || !draft->content_input) return;
    const char *name = draft->name_input ? ca_input_text(draft->name_input) : "";
    const char *content = ca_input_text(draft->content_input);
    const char *error;
    char *path = zist_project_save_document(&navigation->project, document_kind(draft->tab),
                                            draft->path, name, draft->original, content, &error);
    if (path) {
        struct Selection *selection = &navigation->selected[navigation->tab];
        if (!draft->path) {
            free(selection->path);
            free(selection->name);
            selection->path = path;
            selection->name = copy_selection(name);
            if (!selection->name) {
                free(selection->path);
                *selection = (struct Selection){0};
            }
        } else {
            free(path);
        }
        clear_draft(navigation);
        navigation->refreshing = true;
    }
    navigation->status = error;
    ca_div_invalidate(navigation->pane);
}

/** Explicitly discard the open draft. */
static void cancel_document(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    clear_draft(navigation);
    navigation->status = NULL;
    ca_div_invalidate(navigation->pane);
}

/** Show the multiline Markdown editor for the draft's owning tab. */
static void draw_editor(Zist_Navigation *navigation)
{
    struct Draft *draft = &navigation->draft;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-edit"});
    if (draft->path) {
        ca_text(&(Ca_TextDesc){.text = zist_project_basename(draft->path), .wrap = true, .style = "zist-nav-path"});
    } else {
        draft->name_input = ca_input(&(Ca_InputDesc){
            .text = draft->name, .placeholder = draft->tab == TAB_SKILLS ? "Skill name" : "Instruction name",
            .height = 30, .max_length = ZIST_DOCUMENT_NAME_LIMIT, .style = "zist-input",
            .on_change = draft_changed, .change_data = &draft->name,
        });
    }
    draft->content_input = ca_input(&(Ca_InputDesc){
        .text = draft->content, .placeholder = "Write Markdown…", .multiline = true,
        .max_length = ZIST_DOCUMENT_LIMIT, .style = "zist-input zist-nav-body",
        .on_change = draft_changed, .change_data = &draft->content,
    });
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-buttons"});
    ca_btn_begin(&(Ca_BtnDesc){.text = "Cancel", .style = "zist-button",
        .on_click = cancel_document, .click_data = navigation});
    ca_btn_end();
    ca_btn_begin(&(Ca_BtnDesc){.text = "Save", .style = "zist-button primary",
        .on_click = save_document, .click_data = navigation});
    ca_btn_end();
    ca_div_end();
    ca_div_end();
}

/** Draw one file tree or document catalog row with an optional disclosure chevron. */
static void draw_row(Zist_Navigation *navigation, Zist_ProjectEntry *entry, const char *path,
                     const char *name, const char *chevron, const char *icon, const char *icon_style, unsigned depth)
{
    RowAction *row = malloc(sizeof(*row));
    if (!row) return;
    *row = (RowAction){.next = navigation->rows, .navigation = navigation, .entry = entry,
                       .path = path, .name = name, .tab = navigation->tab};
    navigation->rows = row;
    const char *selected = navigation->selected[navigation->tab].path;
    ca_btn_begin(&(Ca_BtnDesc){.height = 26, .style = selected && !strcmp(selected, path) ?
        "zist-nav-row selected" : "zist-nav-row", .on_click = select_row, .click_data = row});
    if (depth) {
        ca_div_begin(&(Ca_DivDesc){.width = (float)(depth > 12 ? 12 : depth) * 12.0f});
        ca_div_end();
    }
    if (chevron) ca_text(&(Ca_TextDesc){.text = chevron, .style = "zist-nav-chevron"});
    ca_text(&(Ca_TextDesc){.text = icon, .style = icon_style});
    ca_text(&(Ca_TextDesc){.text = name, .style = "zist-nav-name"});
    ca_btn_end();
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
        draw_row(navigation, entry, entry->path, entry->name, chevron, icon,
                 folder ? "zist-nav-icon folder" : "zist-nav-icon", depth);
        if (entry->expanded) {
            if (entry->unreadable) ca_text(&(Ca_TextDesc){.text = "Folder unavailable", .style = "zist-nav-hint"});
            else draw_tree(navigation, entry, depth + 1);
        }
    }
}

/** Draw the selected library document's path and actions. */
static void draw_document_actions(Zist_Navigation *navigation)
{
    const struct Selection *selection = &navigation->selected[navigation->tab];
    if (!selection->path || navigation->tab == TAB_FILES) return;
    const char *note;
    char *content = zist_project_read_document(&navigation->project, document_kind(navigation->tab), selection->path, &note);
    bool available = content != NULL;
    free(content);
    bool skill = navigation->tab == TAB_SKILLS;

    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-details"});
    ca_text(&(Ca_TextDesc){.text = selection->path, .wrap = true, .style = "zist-nav-path"});
    if (note) ca_text(&(Ca_TextDesc){.text = note, .wrap = true, .style = "zist-nav-status"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-actions"});
    Ca_Button *add = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_ADD "  Add to graph",
        .style = "zist-button primary", .on_click = add_selected, .click_data = navigation,
        .disabled = !available});
    ca_btn_end();
    ca_tooltip_for_widget(add, &(Ca_TooltipDesc){.text = skill ? "Add a Skill node linked to this file" :
                                                 "Add a Markdown node linked to this file"});
    ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_EDIT "  Edit", .style = "zist-button",
        .on_click = edit_document, .click_data = navigation, .disabled = !available || navigation->draft.active});
    ca_btn_end();
    ca_div_end();
    ca_div_end();
}

/** Rebuild only the Inspector pane after navigation or filesystem changes. */
static void build_pane(Ca_Div *pane, void *context)
{
    (void)pane;
    Zist_Navigation *navigation = context;
    clear_rows(navigation);
    navigation->draft.name_input = NULL;
    navigation->draft.content_input = NULL;
    if (navigation->pending_root) {
        if (navigation->draft.active) {
            navigation->status = "Save or cancel the draft before changing projects";
        } else if (zist_project_open(&navigation->project, navigation->pending_root)) {
            clear_selections(navigation);
            navigation->status = NULL;
        } else {
            navigation->status = "Could not open this folder";
        }
        free(navigation->pending_root);
        navigation->pending_root = NULL;
    }
    if (navigation->refreshing) {
        navigation->refreshing = false;
        navigation->status = zist_project_refresh(&navigation->project) ? NULL : "Could not refresh project";
    }

    const char *name = zist_project_basename(navigation->project.root);
    bool library = navigation->tab != TAB_FILES;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-header"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-heading"});
    ca_text(&(Ca_TextDesc){.text = tab_titles[navigation->tab], .style = "zist-nav-title"});
    if (library) {
        Ca_Button *create = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_NEW_FILE, .style = "zist-button icon",
            .on_click = create_document, .click_data = navigation, .disabled = navigation->draft.active});
        ca_btn_end();
        ca_tooltip_for_widget(create, &(Ca_TooltipDesc){
            .text = navigation->tab == TAB_SKILLS ? "New skill" : "New instruction"});
    }
    Ca_Button *refresh = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_REFRESH, .style = "zist-button icon",
        .on_click = refresh_project, .click_data = navigation});
    ca_btn_end();
    ca_tooltip_for_widget(refresh, &(Ca_TooltipDesc){.text = "Refresh"});
    Ca_Button *open = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_FOLDER_OPENED, .style = "zist-button icon",
        .on_click = choose_folder, .click_data = navigation, .disabled = navigation->draft.active});
    ca_btn_end();
    ca_tooltip_for_widget(open, &(Ca_TooltipDesc){.text = "Open project folder"});
    ca_div_end();
    Ca_Label *root = ca_text(&(Ca_TextDesc){.text = *name ? name : navigation->project.root,
                                            .style = "zist-project-name"});
    ca_tooltip_for_widget(root, &(Ca_TooltipDesc){.text = navigation->project.root});
    if (navigation->status) {
        ca_text(&(Ca_TextDesc){.text = navigation->status, .wrap = true, .style = "zist-nav-status"});
    }
    ca_div_end();

    if (navigation->draft.active && navigation->draft.tab == navigation->tab) {
        draw_editor(navigation);
        return;
    }

    ca_reconcile_key(tab_titles[navigation->tab]);
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-list zist-scroll"});
    if (navigation->tab == TAB_FILES) {
        draw_tree(navigation, navigation->project.tree, 0);
        if (!navigation->project.tree->children.count) {
            ca_text(&(Ca_TextDesc){.text = "This folder is empty", .style = "zist-nav-hint"});
        }
    } else {
        bool skills = navigation->tab == TAB_SKILLS;
        const Ca_DynArray *catalog = skills ? &navigation->project.skills : &navigation->project.instructions;
        const Zist_ProjectDocument *documents = catalog->data;
        for (size_t i = 0; i < catalog->count; ++i) {
            draw_row(navigation, NULL, documents[i].path, documents[i].name, NULL,
                     skills ? tab_icons[TAB_SKILLS] : tab_icons[TAB_INSTRUCTIONS], "zist-nav-icon", 0);
        }
        if (!catalog->count) {
            ca_text(&(Ca_TextDesc){.text = skills ?
                "No skills yet. Create one with the new file button to reuse its Markdown in the graph." :
                "No instructions yet. Create one with the new file button to use it in the graph.",
                .wrap = true, .style = "zist-nav-hint"});
        }
    }
    ca_div_end();
    draw_document_actions(navigation);
}

Zist_Navigation *zist_navigation_create(Ca_Instance *instance, const char *directory,
                                        Zist_DocumentNodeFn add_node, Zist_OpenFileFn open_file, void *context)
{
    Zist_Navigation *navigation = calloc(1, sizeof(*navigation));
    if (!navigation) return NULL;
    navigation->instance = instance;
    navigation->add_node = add_node;
    navigation->open_file = open_file;
    navigation->context = context;
    if (!zist_project_open(&navigation->project, directory)) {
        zist_navigation_destroy(navigation);
        return NULL;
    }
    return navigation;
}

void zist_navigation_mount_rail(Zist_Navigation *navigation)
{
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-rail"});
    for (size_t i = 0; i < TAB_COUNT; ++i) {
        navigation->tab_actions[i] = (struct TabAction){.navigation = navigation, .tab = (Tab)i};
        navigation->tabs[i] = ca_btn_begin(&(Ca_BtnDesc){
            .style = i == TAB_FILES ? "zist-rail-tab active" : "zist-rail-tab",
            .on_click = select_tab, .click_data = &navigation->tab_actions[i]});
        ca_text(&(Ca_TextDesc){.text = tab_icons[i], .style = "zist-rail-icon"});
        ca_btn_end();
        ca_tooltip_for_widget(navigation->tabs[i], &(Ca_TooltipDesc){.text = tab_titles[i]});
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-rail-spacer"});
    ca_div_end();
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
    if (!navigation->collapsed) ca_div_invalidate(navigation->pane);
}

bool zist_navigation_is_editing(const Zist_Navigation *navigation)
{
    return navigation && navigation->draft.active;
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
    clear_selections(navigation);
    clear_draft(navigation);
    free(navigation->pending_root);
    zist_project_destroy(&navigation->project);
    free(navigation);
}
