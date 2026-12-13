#pragma once

#include "project.h"
#include "workflow.h"

/**
 * The user's flow catalog in ~/.zist/flows. Each flow is a folder named after it that holds
 * <Name>.zf (the workflow JSON) and its own instructions/ and skills/ libraries. Exactly one flow is
 * active; the choice is kept in ~/.zist/state.json so it carries across projects and launches.
 */
typedef struct Zist_FlowStore Zist_FlowStore;

enum { ZIST_FLOW_NAME_LIMIT = 64 };

/** A catalog entry. Strings are owned by the store and valid until the next refresh. */
typedef struct {
    char *name;
    char *summary;
    size_t agents;
    bool readable;
} Zist_FlowInfo;

typedef enum {
    ZIST_FLOWS_WILL_CHANGE, /* name: a flow about to be renamed, copied, removed, or deactivated; save its edits. */
    ZIST_FLOWS_CHANGED,     /* The catalog changed; lists should redraw. */
    ZIST_FLOWS_RENAMED,     /* previous was renamed to name. */
    ZIST_FLOWS_ACTIVATED,   /* name is now the active flow. */
} Zist_FlowEventType;

/** A catalog event. Strings are borrowed for the duration of the observer call. */
typedef struct {
    Zist_FlowEventType type;
    const char *name, *previous;
} Zist_FlowEvent;

/** Receive a catalog event. Observers may read the store but must not modify it from the callback. */
typedef void (*Zist_FlowObserver)(const Zist_FlowEvent *event, void *context);

/**
 * Open the catalog under home/.zist/flows, creating folders and a "Default" flow when none exists.
 * @param home User directory; NULL uses the operating system's home directory.
 */
Zist_FlowStore *zist_flows_create(const char *home);

/** Register an observer for catalog events. */
bool zist_flows_observe(Zist_FlowStore *store, Zist_FlowObserver observer, void *context);

/** Rescan the catalog from disk and notify observers. */
bool zist_flows_refresh(Zist_FlowStore *store);

/** Return the catalog sorted by name. */
const Zist_FlowInfo *zist_flows_list(const Zist_FlowStore *store, size_t *count);

/** Find a catalog entry by exact name, or NULL. */
const Zist_FlowInfo *zist_flows_find(const Zist_FlowStore *store, const char *name);

/** Return the active flow's name. */
const char *zist_flows_active(const Zist_FlowStore *store);

/** Return the absolute catalog folder, ~/.zist/flows. */
const char *zist_flows_root(const Zist_FlowStore *store);

/** Return the owned absolute folder of a flow, or NULL when it is not in the catalog. */
char *zist_flows_directory(const Zist_FlowStore *store, const char *name);

/** Make a flow active and remember the choice. */
bool zist_flows_activate(Zist_FlowStore *store, const char *name, const char **error);

/** Create a flow with a Chat node wired to an installed agent. Returns the owned name, or NULL with an error. */
char *zist_flows_add(Zist_FlowStore *store, const char *name, const char **error);

/** Rename a flow's folder and document, keeping it active if it was. */
bool zist_flows_rename(Zist_FlowStore *store, const char *name, const char *new_name, const char **error);

/** Copy a flow and its libraries under the next free "<name> copy" name. Returns the owned new name. */
char *zist_flows_duplicate(Zist_FlowStore *store, const char *name, const char **error);

/**
 * Pack a flow and its libraries into one compressed file, "<name>.zf" (or "<name> 2.zf" when taken), in directory.
 * The file is a zip of the flow's folder, so it is easy to share. Returns the owned path of the new file.
 */
char *zist_flows_export(Zist_FlowStore *store, const char *name, const char *directory, const char **error);

/**
 * Unpack a flow file made by zist_flows_export into ~/.zist/flows. The flow keeps its name unless taken, then becomes
 * "<Name> 2". An unpacked folder holding one "<Name>.zf" is accepted too. Returns the owned name; the flow is not
 * activated.
 */
char *zist_flows_import(Zist_FlowStore *store, const char *path, const char **error);

/** Move a flow to ~/.zist/trash. Another flow becomes active if it was active. */
bool zist_flows_remove(Zist_FlowStore *store, const char *name, const char **error);

/**
 * Move one instruction or skill of a flow to ~/.zist/trash as "<flow> - <name> <time>.md".
 * @param path Library-relative document path, such as "skills/review.md".
 */
bool zist_flows_trash_document(Zist_FlowStore *store, const char *flow, Zist_DocumentKind kind, const char *path,
                               const char **error);

/** Read a flow's .zf document, or NULL when it is missing or unreadable. */
char *zist_flows_read(const Zist_FlowStore *store, const char *name);

/** Atomically replace a flow's .zf document and refresh its catalog summary. */
bool zist_flows_write(Zist_FlowStore *store, const char *name, const char *json);

/** Release the catalog. */
void zist_flows_destroy(Zist_FlowStore *store);
