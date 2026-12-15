#pragma once

#include "dialog.h"
#include "theme.h"

#include <causality.h>
#include <stdint.h>

typedef struct Zist_FileWorkspace Zist_FileWorkspace;

enum { ZIST_WORKSPACE_PAGE_LIMIT = 8, ZIST_WORKSPACE_TITLE_LIMIT = 192 };

/** A pinned page shown before the file tabs. The label is borrowed for the workspace's lifetime. */
typedef struct {
    const char *label;
    Ca_Div *div;
    bool transient;  /* Has a tab, with a close button, only while it is shown; closing returns to the last page. */
} Zist_WorkspacePage;

/** Offer a file to the workflow. Root and path are borrowed; return whether it was accepted. */
typedef bool (*Zist_WorkspaceFileFn)(const char *root, const char *path, void *context);

/**
 * Mount the file page after the pinned pages and drive the shared tab strip.
 * @param pages     Pinned pages, at most ZIST_WORKSPACE_PAGE_LIMIT; the first is shown initially.
 * @param add_file  Optional handler for the open file's "Add to graph" action.
 */
Zist_FileWorkspace *zist_file_workspace_mount(Ca_Instance *instance, Ca_Window *window, Zist_Dialogs *dialogs,
                                              const Zist_WorkspacePage *pages, size_t page_count, Ca_Div *tabs,
                                              Zist_WorkspaceFileFn add_file, void *add_context);

/** Open a project-relative file in the central workspace, reusing an existing tab. */
void zist_file_workspace_open(Zist_FileWorkspace *workspace, const char *root, const char *path);

/** Close the tab of a file that was removed outside the workspace, discarding unsaved edits. */
void zist_file_workspace_forget(Zist_FileWorkspace *workspace, const char *root, const char *path);

/** Count unsaved open files and report persistent change revision for directory. False means the check failed. */
bool zist_file_workspace_unsaved(Zist_FileWorkspace *workspace, const char *directory, size_t *count,
                                 uint64_t *revision);

/**
 * Reload open files without unsaved edits from disk after an outside change, such as a Git checkout.
 * Files with unsaved edits keep them; saving then refuses to overwrite the newer version on disk.
 */
void zist_file_workspace_reload(Zist_FileWorkspace *workspace);

/** Return the active pinned page index, or -1 while a file tab is active. */
int zist_file_workspace_page(const Zist_FileWorkspace *workspace);

/** Bring a pinned page into view. */
void zist_file_workspace_show_page(Zist_FileWorkspace *workspace, size_t index);

/** Set the Markdown editor's text width, size, and line height (percent of the size) and apply them to open documents. */
void zist_file_workspace_set_style(Zist_FileWorkspace *workspace, int width, int font, int line_percent);

/** Colour the Markdown editor with a style's light or dark palette, now and whenever it reloads. */
void zist_file_workspace_set_theme(Zist_FileWorkspace *workspace, Zist_Style style, Zist_Theme theme);

/** Dispatch central file keyboard shortcuts. */
void zist_file_workspace_key(Zist_FileWorkspace *workspace, const Ca_Event *event);

/** Check the browser editor's startup and pending close request. */
void zist_file_workspace_tick(Zist_FileWorkspace *workspace);

/** Allow window close when all file changes have been saved or discarded. */
bool zist_file_workspace_can_close(Zist_FileWorkspace *workspace);

/** Release file tabs after the window has been destroyed. */
void zist_file_workspace_destroy(Zist_FileWorkspace *workspace);

extern const char zist_file_workspace_css[];
