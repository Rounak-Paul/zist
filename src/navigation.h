#pragma once

#include <causality.h>

typedef struct Zist_Navigation Zist_Navigation;

/** Add a document-backed node. The title and absolute path are borrowed for the call. */
typedef bool (*Zist_DocumentNodeFn)(const char *title, const char *absolute_path, bool skill, void *context);

/** Open a project-relative file in the central workspace. Root and path are borrowed for the call. */
typedef void (*Zist_OpenFileFn)(const char *root, const char *path, void *context);

/** Open the project navigation rooted at directory, or the current directory if null. */
Zist_Navigation *zist_navigation_create(Ca_Instance *instance, const char *directory,
                                        Zist_DocumentNodeFn add_node, Zist_OpenFileFn open_file, void *context);

/** Mount the icon rail for navigation in the current UI parent. */
void zist_navigation_mount_rail(Zist_Navigation *navigation);

/** Mount navigation's collapsible Inspector as a child of the workspace splitter. */
bool zist_navigation_mount_pane(Zist_Navigation *navigation);

/** Collapse or restore the Inspector pane while keeping the rail visible. */
void zist_navigation_toggle(Zist_Navigation *navigation);

/** Report whether there is an open document draft. */
bool zist_navigation_is_editing(const Zist_Navigation *navigation);

/** Close and release the project chooser before destroying the Causality instance. */
void zist_navigation_close_picker(Zist_Navigation *navigation);

/** Release project navigation and its catalogs after the window is destroyed. */
void zist_navigation_destroy(Zist_Navigation *navigation);

extern const char zist_navigation_css[];
