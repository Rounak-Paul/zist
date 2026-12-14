#pragma once

#include "dialog.h"
#include "flow.h"

#include <causality.h>

typedef struct Zist_Navigation Zist_Navigation;

/** The editor's handlers for Inspector actions. Strings are borrowed for the duration of each call. */
typedef struct {
    /** Add a Document or Skill node for a path relative to the active flow's folder. */
    bool (*add_document)(const char *title, const char *path, bool skill, void *context);
    /** Forget a document the Library moved to the trash; root is the active flow's folder. */
    void (*document_removed)(const char *root, const char *path, void *context);
    /** Open a file in the central workspace; root is the project or a flow folder. */
    void (*open_file)(const char *root, const char *path, void *context);
    /** Follow a new project root. */
    void (*project_changed)(const char *root, void *context);
    /** Bring the active flow's graph into view. */
    void (*show_graph)(void *context);
    /** Open the settings page. */
    void (*show_settings)(void *context);
    /**
     * Draw the Source Control tab in the current UI parent when mount is true. Called with false before every
     * rebuild of the pane, so the owner can forget the widgets it drew last time.
     */
    void (*source_control)(bool mount, void *context);
    /**
     * Draw the Sessions tab in the current UI parent when mount is true, putting the cursor in its search when focus
     * is true. Called with false before every rebuild of the pane, like source_control.
     */
    void (*sessions)(bool mount, bool focus, void *context);
    void *context;
} Zist_NavigationCallbacks;

/**
 * Open the Inspector for a project rooted at directory (or the current directory) and the flow catalog.
 * @param dialogs Borrowed dialog service for confirmations and prompts.
 * @param flows   Borrowed catalog; it must outlive the navigation.
 */
Zist_Navigation *zist_navigation_create(Ca_Instance *instance, Zist_Dialogs *dialogs, const char *directory,
                                        Zist_FlowStore *flows, const Zist_NavigationCallbacks *callbacks);

/** Return the open project's absolute root. */
const char *zist_navigation_root(const Zist_Navigation *navigation);

/** Mount the icon rail for navigation in the current UI parent. */
void zist_navigation_mount_rail(Zist_Navigation *navigation);

/** Mount navigation's collapsible Inspector as a child of the workspace splitter. */
bool zist_navigation_mount_pane(Zist_Navigation *navigation);

/** Collapse or restore the Inspector pane while keeping the rail visible. */
void zist_navigation_toggle(Zist_Navigation *navigation);

/** Inspector actions offered by menus and shortcuts. Flow actions apply to the active flow. */
typedef enum {
    ZIST_NAV_SHOW_FILES,
    ZIST_NAV_SHOW_FLOWS,
    ZIST_NAV_SHOW_LIBRARY,
    ZIST_NAV_SHOW_SOURCE_CONTROL,
    ZIST_NAV_SHOW_SESSIONS,
    ZIST_NAV_NEW_FLOW,
    ZIST_NAV_RENAME_FLOW,
    ZIST_NAV_DUPLICATE_FLOW,
    ZIST_NAV_EXPORT_FLOW,
    ZIST_NAV_IMPORT_FLOW,
    ZIST_NAV_TRASH_FLOW,
    ZIST_NAV_NEW_INSTRUCTION,
    ZIST_NAV_NEW_SKILL,
    ZIST_NAV_OPEN_FOLDER,
    ZIST_NAV_REFRESH,
} Zist_NavigationCommand;

/** Run an Inspector action, expanding the pane and focusing the relevant field. */
void zist_navigation_command(Zist_Navigation *navigation, Zist_NavigationCommand command);

/** Report whether the Source Control tab is on screen. */
bool zist_navigation_source_control_visible(const Zist_Navigation *navigation);

/** Open a folder as the project on the pane's next layout, as if it were chosen in the folder picker. */
void zist_navigation_open_folder(Zist_Navigation *navigation, const char *path);

/** Handle Enter and Escape while the Library's name field is focused. Returns whether the key was used. */
bool zist_navigation_key(Zist_Navigation *navigation, const Ca_Event *event);

/** Report whether the Library's name field is open, so global shortcuts should yield. */
bool zist_navigation_is_editing(const Zist_Navigation *navigation);

/** Close and release the project chooser before destroying the Causality instance. */
void zist_navigation_close_picker(Zist_Navigation *navigation);

/** Release project navigation and its catalogs after the window is destroyed. */
void zist_navigation_destroy(Zist_Navigation *navigation);

extern const char zist_navigation_css[];
