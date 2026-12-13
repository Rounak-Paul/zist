#pragma once

#include "git_model.h"

#include <stdbool.h>
#include <stddef.h>

/**
 * The open project's Git repository: discovery, a refreshed snapshot, and a serial queue of Git commands.
 * Commands run asynchronously on the libuv default loop, one at a time, so a refresh never interleaves with
 * a change. The selected repository is the project's own, or a submodule the user opened from it.
 */
typedef struct Zist_Git Zist_Git;

typedef enum {
    ZIST_GIT_STATE_LOADING,         /* The first discovery has not finished */
    ZIST_GIT_STATE_MISSING,         /* Git is not installed */
    ZIST_GIT_STATE_NOT_REPOSITORY,  /* The project is not inside a working tree */
    ZIST_GIT_STATE_READY,
    ZIST_GIT_STATE_FAILED,          /* Discovery or status failed; see zist_git_problem */
} Zist_GitState;

/** Owner notifications. Strings are borrowed for the call. */
typedef struct {
    /** The snapshot, activity, or message changed. */
    void (*changed)(void *context);
    /** A command may have changed files under root on disk. */
    void (*worktree_changed)(const char *root, void *context);
    /** A diff, commit, stash, or blame view finished loading. */
    void (*output_ready)(void *context);
    /** A clone into a new folder finished. */
    void (*cloned)(const char *path, void *context);
    void *context;
} Zist_GitCallbacks;

typedef enum {
    /* Repository */
    ZIST_GIT_INIT,                /* Initialize the project folder */
    ZIST_GIT_CLONE,               /* text: URL; extra: folder name inside the project, or NULL for the project */
    /* Working tree */
    ZIST_GIT_STAGE,               /* text: path */
    ZIST_GIT_UNSTAGE,             /* text: path */
    ZIST_GIT_DISCARD,             /* text: path; restores a tracked file or deletes an untracked one */
    ZIST_GIT_STAGE_ALL,
    ZIST_GIT_UNSTAGE_ALL,
    ZIST_GIT_DISCARD_ALL,         /* Restores tracked files and deletes listed untracked files */
    ZIST_GIT_RESOLVE,             /* text: conflicted path; flag: take theirs instead of ours */
    ZIST_GIT_COMMIT,              /* text: message; flag: amend */
    ZIST_GIT_ABORT,               /* Abort the merge, rebase, or similar operation in progress */
    ZIST_GIT_CONTINUE,            /* Continue it after resolving conflicts */
    /* Branches and remotes */
    ZIST_GIT_FETCH,
    ZIST_GIT_PULL,                /* flag: rebase instead of fast-forward only */
    ZIST_GIT_PUSH,
    ZIST_GIT_SWITCH,              /* text: branch; a remote branch creates a tracking branch */
    ZIST_GIT_CREATE_BRANCH,       /* text: new branch name, switched to */
    ZIST_GIT_DELETE_BRANCH,       /* text: branch; flag: force */
    ZIST_GIT_REMOTE_ADD,          /* text: name; extra: URL */
    ZIST_GIT_REMOTE_REMOVE,       /* text: name */
    /* Stashes */
    ZIST_GIT_STASH,               /* text: message or NULL; flag: include untracked files */
    ZIST_GIT_STASH_APPLY,         /* text: stash@{n} */
    ZIST_GIT_STASH_POP,
    ZIST_GIT_STASH_DROP,
    /* Submodules; text is the submodule path relative to the top repository */
    ZIST_GIT_SUBMODULE_ADD,       /* text: URL; extra: path or NULL */
    ZIST_GIT_SUBMODULE_UPDATE,    /* flag: initialize first; nested submodules are updated too */
    ZIST_GIT_SUBMODULE_UPDATE_ALL,
    ZIST_GIT_SUBMODULE_SYNC,      /* text: path, or NULL for all */
    ZIST_GIT_SUBMODULE_DEINIT,
    ZIST_GIT_SUBMODULE_REMOVE,
    /* Read-only views, delivered through output_ready */
    ZIST_GIT_SHOW_DIFF,           /* text: path; flag: staged */
    ZIST_GIT_SHOW_COMMIT,         /* text: commit hash */
    ZIST_GIT_SHOW_STASH,          /* text: stash@{n} */
    ZIST_GIT_SHOW_SUBMODULE,      /* text: submodule path; its changes as a log since the recorded commit */
    ZIST_GIT_BLAME,               /* text: path */
} Zist_GitAction;

/** A command request. Strings are copied. */
typedef struct {
    Zist_GitAction action;
    const char *text, *extra;
    bool flag;
} Zist_GitRequest;

/** A read-only view's text. */
typedef struct {
    const char *title;
    const char *text;     /* Valid UTF-8 without carriage returns */
    size_t length;
    bool loading, truncated, failed;
} Zist_GitOutput;

/** Create the controller; call zist_git_set_project to start discovery. */
Zist_Git *zist_git_create(const Zist_GitCallbacks *callbacks);

/** Stop running commands and release the controller. Call while the libuv loop is still alive. */
void zist_git_destroy(Zist_Git *git);

/** Follow a project folder, leaving any opened submodule, and rediscover its repository. */
void zist_git_set_project(Zist_Git *git, const char *root);

/** Queue a refresh of the snapshot. */
void zist_git_refresh(Zist_Git *git);

/**
 * Advance timers. While visible the snapshot also refreshes periodically and after filesystem changes.
 * @return Whether commands are running, so the caller should keep polling.
 */
bool zist_git_tick(Zist_Git *git, bool visible);

/** Start a command. Returns false and sets error when Git is busy or the request is invalid. */
bool zist_git_request(Zist_Git *git, const Zist_GitRequest *request, const char **error);

/** Open a submodule, by its path relative to the top repository, as the selected repository. */
bool zist_git_enter_submodule(Zist_Git *git, const char *path);

/** Return from an opened submodule to its parent. */
void zist_git_leave_submodule(Zist_Git *git);

/** Stop the running command, such as a stalled network operation. */
void zist_git_cancel(Zist_Git *git);

Zist_GitState zist_git_state(const Zist_Git *git);

/** Explain a MISSING, NOT_REPOSITORY, or FAILED state, or report a partial refresh failure; else NULL. */
const char *zist_git_problem(const Zist_Git *git);

/** Return the last snapshot; empty until the first refresh succeeds. */
const Zist_GitSnapshot *zist_git_snapshot(const Zist_Git *git);

/** Return the project folder. */
const char *zist_git_project(const Zist_Git *git);

/** Return the submodule path chain opened from the project's repository; count is 0 at the top. */
const char *const *zist_git_trail(const Zist_Git *git, size_t *count);

/** Return the label of the running or queued command, or NULL when idle. */
const char *zist_git_activity(const Zist_Git *git, bool *cancellable);

/** Return the last command's outcome message, or NULL. */
const char *zist_git_message(const Zist_Git *git, bool *error);

/** Forget the last command's message. */
void zist_git_dismiss(Zist_Git *git);

/** Return the latest read-only view. */
const Zist_GitOutput *zist_git_output(const Zist_Git *git);

/** Report whether the command queue is empty and nothing is running. */
bool zist_git_idle(const Zist_Git *git);

/** Derive a clone's folder name from its URL: the last path component without ".git". Caller frees. */
char *zist_git_clone_folder(const char *url);

/** Find a file in the snapshot's status by path, or NULL. */
const Zist_GitFile *zist_git_find_file(const Zist_Git *git, const char *path);
