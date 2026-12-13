#pragma once

#include "dialog.h"

#include <causality.h>
#include <stdint.h>

/**
 * The Source Control pane and the read-only Git page. The pane lists the selected repository's changes,
 * submodules, branches, remotes, stashes, and history, and asks before anything that can lose work. The page
 * shows diffs, commits, stashes, and blame in the central workspace.
 */
typedef struct Zist_GitView Zist_GitView;

/** The editor's handlers. Strings are borrowed for the call. */
typedef struct {
    /** Open a file of a repository in the central workspace. */
    void (*open_file)(const char *root, const char *path, void *context);
    /** Count unsaved files and return the persistent change revision for directory. False means the check failed. */
    bool (*unsaved)(const char *directory, size_t *count, uint64_t *revision, void *context);
    /** Files under root may have changed on disk: reload clean tabs and the project tree. */
    void (*files_changed)(const char *root, void *context);
    /** Bring the Git page into view. */
    void (*show_output)(void *context);
    /** Open a folder, such as a fresh clone, as the project. */
    void (*open_folder)(const char *path, void *context);
    void *context;
} Zist_GitViewCallbacks;

/** Create the view and its Git controller. Dialogs are borrowed. */
Zist_GitView *zist_git_view_create(Ca_Instance *instance, Zist_Dialogs *dialogs, const Zist_GitViewCallbacks *callbacks);

/** Follow the open project. */
void zist_git_view_set_project(Zist_GitView *view, const char *root);

/**
 * Mount the pane in the current UI parent, or forget a pane its parent is about to rebuild.
 * The navigation calls this with false before every rebuild and with true while drawing the tab.
 */
void zist_git_view_mount_pane(Zist_GitView *view, bool mount);

/** Mount the read-only Git page in the current UI parent and return its root. */
Ca_Div *zist_git_view_mount_page(Zist_GitView *view);

/** Refresh the repository now, as after an outside change. */
void zist_git_view_refresh(Zist_GitView *view);

/**
 * Advance the controller.
 * @param visible Whether the pane is on screen, which enables periodic refreshes.
 * @return Whether Git is busy and the caller should keep polling soon.
 */
bool zist_git_view_tick(Zist_GitView *view, bool visible);

/** Stop Git and release the view. Call before the libuv loop is shut down. */
void zist_git_view_destroy(Zist_GitView *view);

extern const char zist_git_view_css[];
