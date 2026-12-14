#pragma once

#include "runner.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Saved conversations, kept per project. A conversation may send its messages through any number of flows; each
 * message remembers the flow it ran through. Each session is two files in ~/.zist/sessions: <id>.json, a summary
 * read when listing, and <id>.conversation.json, the runner's conversation with every message and reply, each agent's
 * CLI session IDs, and a paused run. The store observes the runner: the first message of a new conversation creates a
 * session, and later changes are saved shortly after they happen. Opening a session restores it into the runner, so
 * its agents resume their CLI sessions and a paused run can continue.
 */
typedef struct Zist_Sessions Zist_Sessions;

enum { ZIST_SESSION_ID_SIZE = 32, ZIST_SESSION_TITLE_LIMIT = 80 };

typedef enum {
    ZIST_SESSION_IDLE,    /* The last message finished. */
    ZIST_SESSION_PAUSED,  /* A message is paused and can be resumed. */
    ZIST_SESSION_FAILED,  /* The last message failed; its failed steps can be retried. */
} Zist_SessionStatus;

typedef struct {
    char id[ZIST_SESSION_ID_SIZE];
    char *title, *project;
    char *flows;   /* The flows its messages ran through, in first-use order, joined with ", ". */
    char *search;  /* The start of its user messages, for search. */
    int64_t created, updated;  /* Unix seconds. */
    size_t messages;
    Zist_SessionStatus status;
} Zist_SessionInfo;

typedef enum {
    ZIST_SESSIONS_CHANGED,    /* The list or an entry changed. */
    ZIST_SESSIONS_ACTIVATED,  /* Another session, or none, is now the active one. */
} Zist_SessionsEventType;

/** Receive a store change on the UI thread. Observers must not destroy the store from the callback. */
typedef void (*Zist_SessionsObserver)(Zist_SessionsEventType type, void *context);

/**
 * Open the store and start following the runner.
 * @param home   Folder holding .zist, or NULL for the user's home folder.
 * @param runner Borrowed; it must outlive the store.
 */
Zist_Sessions *zist_sessions_create(const char *home, Zist_Runner *runner);

/** Register an observer. Returns false when it cannot be stored. */
bool zist_sessions_observe(Zist_Sessions *sessions, Zist_SessionsObserver observer, void *context);

/**
 * Set the project that new sessions belong to and that the list shows. The runner must already have been pointed at
 * it, which saved and closed the previous session.
 */
bool zist_sessions_set_project(Zist_Sessions *sessions, const char *project);

/** Follow a flow rename through every stored session that used the flow. The runner follows it in the active one. */
void zist_sessions_rename_flow(Zist_Sessions *sessions, const char *previous, const char *name);

/** Return the project's sessions, most recently updated first. The array stays valid until the next change. */
const Zist_SessionInfo *zist_sessions_list(const Zist_Sessions *sessions, size_t *count);

/** Report whether a session matches a search: every word of query appears in its title, flows, or messages. */
bool zist_sessions_matches(const Zist_SessionInfo *info, const char *query);

/** Find a session of any project by ID, or NULL. */
const Zist_SessionInfo *zist_sessions_find(const Zist_Sessions *sessions, const char *id);

/** Return the active session's ID, or NULL before the conversation's first message. */
const char *zist_sessions_active(const Zist_Sessions *sessions);

/**
 * Save the active session and restore another into the runner. The active flow does not change; a paused message
 * resumes once its own flow is active.
 * @param error Receives a static reason when the session cannot be opened.
 */
bool zist_sessions_open(Zist_Sessions *sessions, const char *id, const char **error);

/** Save the active session and start an empty conversation. Fails while a message is running. */
bool zist_sessions_start_new(Zist_Sessions *sessions);

/** Give a session a new title; blank restores one from its first message. */
bool zist_sessions_rename(Zist_Sessions *sessions, const char *id, const char *title);

/** Delete a session's files. Deleting the active session starts a new conversation. */
bool zist_sessions_remove(Zist_Sessions *sessions, const char *id);

/** Write a pending change once its delay has passed. Returns true while a save is pending. */
bool zist_sessions_tick(Zist_Sessions *sessions);

/** Write the active session now if it changed. */
bool zist_sessions_flush(Zist_Sessions *sessions);

/**
 * Release the store without saving; call zist_sessions_flush first. The runner must be destroyed first, or emit no
 * further events, because it keeps the store as an observer.
 */
void zist_sessions_destroy(Zist_Sessions *sessions);
