#include "navigation.h"
#include "project.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <causality_config.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

_Static_assert(ZIST_DOCUMENT_LIMIT < CA_INPUT_TEXT_MAX, "Zist documents must fit the Causality editor");

static const char zist_navigation_css[] =
    ".zist-nav-rail { width: 42px; padding: 7px 4px; gap: 5px; flex-shrink: 0;"
        " overflow: hidden; background: #10191c; border-right: 1px solid #314247; }"
    ".zist-rail-tab { padding: 2px; flex-shrink: 0;"
        " justify-content: center; align-items: center; border-radius: 2px;"
        " background: #162225; color: #9baeac; border: 1px solid #2b4142; }"
    ".zist-rail-tab:hover { background: #243733; border-color: #66887b; }"
    ".zist-rail-tab.active { background: #213930; border-color: #7bb396; color: #deffeb; }"
    ".zist-rail-icon { font-size: 16px; color: #c2e3d4; }"
    ".zist-rail-spacer { flex-grow: 1; }"
    ".zist-nav-pane { min-width: 0px; min-height: 0px; overflow: hidden; background: #141e21; }"
    ".zist-nav-header { width: 100%; padding: 7px 9px; gap: 4px;"
        " flex-shrink: 0; border-bottom: 1px solid #344549; overflow: hidden; }"
    ".zist-nav-title { color: #d8ede6; font-size: 14px; font-weight: bold; }"
    ".zist-project-name { color: #9bbab0; font-size: 12px; }"
    ".zist-nav-actions { gap: 5px; align-items: center; }"
    ".zist-nav-small { height: 24px; padding: 0px 7px; font-size: 11px; }"
    ".zist-nav-list { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; padding: 4px 0px;"
        " overflow-y: auto; overflow-x: hidden; }"
    ".zist-nav-row { width: 100%; height: 24px; flex-shrink: 0; gap: 5px; padding: 0px 8px;"
        " align-items: center; justify-content: start; border-radius: 0px; overflow: hidden;"
        " background: transparent; color: #c3d6d2; }"
    ".zist-nav-row:hover { background: #213432; }"
    ".zist-nav-row.selected { background: #29433b; }"
    ".zist-nav-icon { width: 23px; flex-shrink: 0; color: #91c0a8; font-size: 12px; }"
    ".zist-nav-name { color: #d6e5df; font-size: 12px; }"
    ".zist-nav-hint { padding: 8px; color: #9eb4af; font-size: 11px; }"
    ".zist-nav-details { padding: 8px; gap: 5px; flex-shrink: 0; width: 100%;"
        " border-top: 1px solid #344549; background: #111b1e; overflow: hidden; }"
    ".zist-nav-path { color: #a9c2bb; font-size: 11px; }"
    ".zist-nav-preview { height: 108px; width: 100%; overflow-y: auto; overflow-x: hidden;"
        " background: #0d1619; padding: 6px; border: 1px solid #2b4142; }"
    ".zist-nav-preview-text { font-size: 11px; color: #c0d8cf; }"
    ".zist-nav-edit { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px;"
        " overflow: hidden; padding: 9px; gap: 8px; }"
    ".zist-nav-input { width: 100%; background: #0d1619; color: #d6e5df;"
        " font-size: 12px; border: 1px solid #3b5454; border-radius: 2px; padding: 6px; }"
    ".zist-nav-input:focus { border-color: #7bb396; }"
    ".zist-nav-body { flex-grow: 1; flex-basis: 1px; min-height: 48px; }";

typedef enum { TAB_FILES, TAB_INSTRUCTIONS, TAB_SKILLS, TAB_COUNT } Tab;

static const char *const tab_titles[] = {"Files", "Instructions", "Skills"};
static const char *const tab_icons[] = {CA_ICON_NF_OCT_FILE_DIRECTORY, CA_ICON_NF_OCT_BOOK, CA_ICON_NF_OCT_CPU};

typedef struct RowAction {
    struct RowAction *next;
    Zist_Navigation *navigation;
    Zist_ProjectEntry *entry;
    const char *path, *name;
    Tab tab;
} RowAction;

struct Zist_Navigation {
    Ca_Instance *instance;
    Ca_Stylesheet *style;
    Ca_FileBrowser *picker;
    Ca_Div *pane;
    Ca_Button *tabs[TAB_COUNT], *collapse;
    Zist_Project project;
    Zist_DocumentNodeFn add_node;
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
    ca_set_text(navigation->collapse, navigation->collapsed ? "»" : "«");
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

/** Toggle the Inspector pane while leaving the project rail available. */
static void toggle_pane(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Navigation *navigation = context;
    navigation->collapsed = !navigation->collapsed;
    update_rail(navigation);
    if (!navigation->collapsed) ca_div_invalidate(navigation->pane);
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

/** Expand a folder or select a document for preview. */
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
            .text = draft->name, .placeholder = "Document name", .height = 28,
            .max_length = ZIST_DOCUMENT_NAME_LIMIT, .style = "zist-nav-input",
            .on_change = draft_changed, .change_data = &draft->name,
        });
    }
    draft->content_input = ca_input(&(Ca_InputDesc){
        .text = draft->content, .placeholder = "Write Markdown…", .multiline = true,
        .max_length = ZIST_DOCUMENT_LIMIT, .style = "zist-nav-input zist-nav-body",
        .on_change = draft_changed, .change_data = &draft->content,
    });
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-actions"});
    ca_btn_begin(&(Ca_BtnDesc){.text = "Save", .height = 24, .style = "zist-button zist-nav-small",
        .on_click = save_document, .click_data = navigation});
    ca_btn_end();
    ca_btn_begin(&(Ca_BtnDesc){.text = "Cancel", .height = 24, .style = "zist-button zist-nav-small",
        .on_click = cancel_document, .click_data = navigation});
    ca_btn_end();
    ca_div_end();
    ca_div_end();
}

/** Draw one keyboard-focusable file tree or document catalog row. */
static void draw_row(Zist_Navigation *navigation, Zist_ProjectEntry *entry, const char *path,
                     const char *name, const char *icon, unsigned depth)
{
    RowAction *row = malloc(sizeof(*row));
    if (!row) return;
    *row = (RowAction){.next = navigation->rows, .navigation = navigation, .entry = entry,
                       .path = path, .name = name, .tab = navigation->tab};
    navigation->rows = row;
    const char *selected = navigation->selected[navigation->tab].path;
    ca_btn_begin(&(Ca_BtnDesc){.height = 24, .style = selected && !strcmp(selected, path) ?
        "zist-nav-row selected" : "zist-nav-row", .on_click = select_row, .click_data = row});
    if (depth) {
        ca_div_begin(&(Ca_DivDesc){.width = (float)(depth > 12 ? 12 : depth) * 11.0f});
        ca_div_end();
    }
    ca_text(&(Ca_TextDesc){.text = icon, .style = "zist-nav-icon"});
    ca_text(&(Ca_TextDesc){.text = name, .style = "zist-nav-name"});
    ca_btn_end();
}

/** Draw only expanded file tree branches, including unreadable-directory feedback. */
static void draw_tree(Zist_Navigation *navigation, Zist_ProjectEntry *directory, unsigned depth)
{
    Zist_ProjectEntry **children = directory->children.data;
    for (size_t i = 0; i < directory->children.count; ++i) {
        Zist_ProjectEntry *entry = children[i];
        const char *icon = CA_ICON_NF_OCT_FILE_CODE;
        if (entry->kind == ZIST_DIRECTORY) {
            icon = entry->expanded ? "▾ " CA_ICON_NF_FA_FOLDER_OPEN : "▸ " CA_ICON_NF_FA_FOLDER;
        } else if (entry->kind == ZIST_LINK) {
            icon = "↗";
        }
        draw_row(navigation, entry, entry->path, entry->name, icon, depth);
        if (entry->expanded) {
            if (entry->unreadable) ca_text(&(Ca_TextDesc){.text = "Folder unavailable", .style = "zist-nav-hint"});
            else draw_tree(navigation, entry, depth + 1);
        }
    }
}

/** Draw the currently selected document's source path, preview, and node action. */
static void draw_preview(Zist_Navigation *navigation)
{
    const struct Selection *selection = &navigation->selected[navigation->tab];
    if (!selection->path) return;
    const char *note;
    char *preview = navigation->tab == TAB_FILES ?
        zist_project_preview(&navigation->project, selection->path, &note) :
        zist_project_read_document(&navigation->project, document_kind(navigation->tab), selection->path, &note);
    bool skill = navigation->tab == TAB_SKILLS;

    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-details"});
    ca_text(&(Ca_TextDesc){.text = selection->path, .wrap = true, .style = "zist-nav-path"});
    if (preview && *preview) {
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-preview"});
        ca_text(&(Ca_TextDesc){.text = preview, .wrap = true, .style = "zist-nav-preview-text"});
        ca_div_end();
    }
    if (note) ca_text(&(Ca_TextDesc){.text = note, .wrap = true, .style = "zist-nav-path"});
    if (navigation->tab != TAB_FILES) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-actions"});
        ca_btn_begin(&(Ca_BtnDesc){.text = skill ? "+ Skill node" : "+ Instruction node", .height = 24,
            .style = "zist-button zist-nav-small", .on_click = add_selected, .click_data = navigation,
            .disabled = !preview});
        ca_btn_end();
        ca_btn_begin(&(Ca_BtnDesc){.text = "Edit", .height = 24, .style = "zist-button zist-nav-small",
            .on_click = edit_document, .click_data = navigation, .disabled = !preview || navigation->draft.active});
        ca_btn_end();
        ca_div_end();
    }
    ca_div_end();
    free(preview);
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
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-header"});
    ca_text(&(Ca_TextDesc){.text = tab_titles[navigation->tab], .style = "zist-nav-title"});
    Ca_Label *root = ca_text(&(Ca_TextDesc){.text = *name ? name : navigation->project.root,
                                            .style = "zist-project-name"});
    ca_tooltip_for_widget(root, &(Ca_TooltipDesc){.text = navigation->project.root});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-nav-actions"});
    ca_btn_begin(&(Ca_BtnDesc){.text = "Open folder", .height = 24, .style = "zist-button zist-nav-small",
                              .on_click = choose_folder, .click_data = navigation, .disabled = navigation->draft.active});
    ca_btn_end();
    ca_btn_begin(&(Ca_BtnDesc){.text = "Refresh", .height = 24, .style = "zist-button zist-nav-small",
                              .on_click = refresh_project, .click_data = navigation});
    ca_btn_end();
    ca_div_end();
    if (navigation->tab != TAB_FILES && !navigation->draft.active) {
        ca_btn_begin(&(Ca_BtnDesc){.text = navigation->tab == TAB_SKILLS ? "+ New skill" : "+ New instruction",
            .height = 24, .style = "zist-button zist-nav-small", .on_click = create_document, .click_data = navigation});
        ca_btn_end();
    }
    if (navigation->status) {
        ca_text(&(Ca_TextDesc){.text = navigation->status, .wrap = true, .style = "zist-nav-path"});
    }
    ca_div_end();

    if (navigation->draft.active && navigation->draft.tab == navigation->tab) {
        draw_editor(navigation);
        return;
    }

    ca_reconcile_key(tab_titles[navigation->tab]);
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-list"});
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
            draw_row(navigation, NULL, documents[i].path, documents[i].name,
                     skills ? tab_icons[TAB_SKILLS] : tab_icons[TAB_INSTRUCTIONS], 0);
        }
        if (!catalog->count) {
            ca_text(&(Ca_TextDesc){.text = skills ? "Create a skill to reuse its Markdown in the graph." :
                "Create an instruction to use it in the graph.", .wrap = true, .style = "zist-nav-hint"});
        }
    }
    ca_div_end();
    draw_preview(navigation);
}

Zist_Navigation *zist_navigation_create(Ca_Instance *instance, const char *directory,
                                        Zist_DocumentNodeFn add_node, void *context)
{
    Zist_Navigation *navigation = calloc(1, sizeof(*navigation));
    if (!navigation) return NULL;
    navigation->instance = instance;
    navigation->add_node = add_node;
    navigation->context = context;
    navigation->style = ca_css_parse(zist_navigation_css);
    if (!navigation->style || !zist_project_open(&navigation->project, directory)) {
        zist_navigation_destroy(navigation);
        return NULL;
    }
    return navigation;
}

void zist_navigation_mount_rail(Zist_Navigation *navigation)
{
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-rail",
        .stylesheet = navigation->style});
    for (size_t i = 0; i < TAB_COUNT; ++i) {
        navigation->tab_actions[i] = (struct TabAction){.navigation = navigation, .tab = (Tab)i};
        navigation->tabs[i] = ca_btn_begin(&(Ca_BtnDesc){.width = 32, .height = 34,
            .style = i == TAB_FILES ? "zist-rail-tab active" : "zist-rail-tab",
            .on_click = select_tab, .click_data = &navigation->tab_actions[i]});
        ca_text(&(Ca_TextDesc){.text = tab_icons[i], .style = "zist-rail-icon"});
        ca_btn_end();
        ca_tooltip_for_widget(navigation->tabs[i], &(Ca_TooltipDesc){.text = tab_titles[i]});
    }
    ca_div_begin(&(Ca_DivDesc){.style = "zist-rail-spacer"});
    ca_div_end();
    navigation->collapse = ca_btn_begin(&(Ca_BtnDesc){.text = "«", .width = 32, .height = 26, .style = "zist-rail-tab",
        .on_click = toggle_pane, .click_data = navigation});
    ca_btn_end();
    ca_tooltip_for_widget(navigation->collapse, &(Ca_TooltipDesc){.text = "Toggle Inspector"});
    ca_div_end();
}

bool zist_navigation_mount_pane(Zist_Navigation *navigation)
{
    navigation->pane = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-nav-pane",
        .stylesheet = navigation->style});
    ca_div_end();
    return ca_div_set_builder(navigation->pane, build_pane, navigation) != NULL;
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
    ca_css_destroy(navigation->style);
    free(navigation);
}
