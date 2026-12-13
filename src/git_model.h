#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Parsers for Git's machine-readable output, and the repository snapshot they fill. Every string is owned
 * by its snapshot. Paths are relative to the repository root and use '/' separators, as Git reports them.
 */

enum { ZIST_GIT_NO_PARENT = -1 };

typedef enum { ZIST_GIT_CHANGED, ZIST_GIT_RENAMED, ZIST_GIT_UNMERGED, ZIST_GIT_UNTRACKED } Zist_GitFileKind;

typedef struct {
    char *path, *original;  /* original is the source of a rename, else NULL */
    char staged, unstaged;  /* Porcelain v2 X and Y: '.' unchanged, 'M', 'A', 'D', 'R', 'C', 'T', 'U'; '?' untracked */
    Zist_GitFileKind kind;
    bool submodule;         /* A gitlink; the flags below describe the submodule's own working tree. */
    bool submodule_commit, submodule_modified, submodule_untracked;
} Zist_GitFile;

typedef struct {
    char *branch;           /* Checked-out branch, or NULL when HEAD is detached */
    char *oid;              /* HEAD commit, or NULL on an unborn branch */
    char *upstream;         /* Upstream branch, or NULL */
    bool detached, unborn, tracking;  /* tracking: the upstream exists and ahead/behind are known */
    int ahead, behind;
    Zist_GitFile *files;
    size_t file_count, staged, unstaged, untracked, conflicted;
} Zist_GitStatus;

typedef struct {
    char *name;             /* Short name: "main" or "origin/main" */
    char *upstream, *track, *oid, *subject;
    bool current, remote;
} Zist_GitBranch;

typedef struct {
    char *name, *fetch_url, *push_url;
} Zist_GitRemote;

typedef struct {
    char *ref;              /* stash@{n} */
    char *message, *date;
} Zist_GitStash;

typedef struct {
    char *hash, *short_hash, *author, *date, *refs, *subject;
} Zist_GitCommit;

typedef enum {
    ZIST_GIT_SUBMODULE_CLEAN,          /* Checked out at the recorded commit */
    ZIST_GIT_SUBMODULE_UNINITIALIZED,  /* Registered but not checked out */
    ZIST_GIT_SUBMODULE_CHANGED,        /* Checked out at a different commit than the parent records */
    ZIST_GIT_SUBMODULE_CONFLICT,       /* The parent has a merge conflict on the gitlink */
} Zist_GitSubmoduleState;

typedef struct {
    char *path;             /* Relative to the top repository; nested submodules include their parents' paths */
    char *name, *url, *tracking_branch;  /* From the parent's .gitmodules, or NULL */
    char *recorded;         /* Commit recorded by the parent */
    char *checked_out;      /* Commit checked out in the submodule, or NULL when uninitialized */
    char *describe;         /* git describe of the checked-out commit, or NULL */
    char *branch;           /* Branch checked out in the submodule, or NULL when detached or unknown */
    int parent;             /* Index of the containing submodule, or ZIST_GIT_NO_PARENT */
    unsigned depth;
    Zist_GitSubmoduleState state;
    bool detached, modified, untracked, has_children;
} Zist_GitSubmodule;

typedef enum {
    ZIST_GIT_IDLE, ZIST_GIT_MERGING, ZIST_GIT_REBASING, ZIST_GIT_APPLYING, ZIST_GIT_CHERRY_PICKING,
    ZIST_GIT_REVERTING, ZIST_GIT_BISECTING,
} Zist_GitOperation;

/** Where a repository lives, from `git rev-parse`. */
typedef struct {
    char *root;             /* Top of the working tree */
    char *git_dir, *common_dir;
    char *prefix;           /* The queried folder relative to root, with a trailing '/', or "" */
    char *superproject;     /* The containing repository when this is a submodule, else NULL */
    bool worktree;          /* A linked worktree: its git_dir differs from the common directory */
} Zist_GitLocation;

typedef struct {
    Zist_GitLocation location;
    Zist_GitOperation operation;
    Zist_GitStatus status;
    Zist_GitBranch *branches;
    Zist_GitRemote *remotes;
    Zist_GitStash *stashes;
    Zist_GitCommit *commits;
    Zist_GitSubmodule *submodules;
    size_t branch_count, remote_count, stash_count, commit_count, submodule_count;
} Zist_GitSnapshot;

/**
 * Parse `rev-parse --show-toplevel --absolute-git-dir --git-common-dir --show-prefix
 * --show-superproject-working-tree` run in directory.
 */
bool zist_git_parse_location(const char *data, size_t length, const char *directory, Zist_GitLocation *location);

/** Parse `status --porcelain=v2 --branch -z`. */
bool zist_git_parse_status(const char *data, size_t length, Zist_GitStatus *status, const char **error);

/** Parse for-each-ref output in the format given by ZIST_GIT_BRANCH_FORMAT, local and remote branches. */
#define ZIST_GIT_BRANCH_FORMAT \
    "--format=%(HEAD)%00%(refname)%00%(refname:short)%00%(upstream:short)%00%(upstream:track,nobracket)%00" \
    "%(objectname:short)%00%(contents:subject)"
bool zist_git_parse_branches(const char *data, size_t length, Zist_GitSnapshot *snapshot);

/** Parse `remote -v`. */
bool zist_git_parse_remotes(const char *data, size_t length, Zist_GitSnapshot *snapshot);

/** Parse stash list output in the format given by ZIST_GIT_STASH_FORMAT. */
#define ZIST_GIT_STASH_FORMAT "--format=%gd%x1f%cr%x1f%gs"
bool zist_git_parse_stashes(const char *data, size_t length, Zist_GitSnapshot *snapshot);

/** Parse `log -z` output in the format given by ZIST_GIT_LOG_FORMAT. */
#define ZIST_GIT_LOG_FORMAT "--format=%H%x1f%h%x1f%an%x1f%ad%x1f%D%x1f%s"
bool zist_git_parse_log(const char *data, size_t length, Zist_GitSnapshot *snapshot);

/**
 * Parse `submodule status --recursive` (working) and `submodule status --recursive --cached` (cached) and
 * link nested submodules to their parents.
 */
bool zist_git_parse_submodules(const char *working, size_t working_length, const char *cached,
                               size_t cached_length, Zist_GitSnapshot *snapshot, const char **error);

/**
 * Apply `config -z --file .gitmodules --get-regexp ^submodule\.` read in a parent repository to its direct
 * submodules: names, URLs, and tracking branches.
 * @param parent Index of the parent submodule, or ZIST_GIT_NO_PARENT for the top repository.
 */
void zist_git_apply_gitmodules(const char *data, size_t length, int parent, Zist_GitSnapshot *snapshot);

/** Apply the gitlink entries of a parent's status to its direct submodules' dirty and untracked flags. */
void zist_git_apply_submodule_status(const Zist_GitStatus *status, int parent, Zist_GitSnapshot *snapshot);

/** Read the branch checked out in the working tree at directory by following its .git file to HEAD. */
void zist_git_read_head(const char *directory, char **branch, bool *detached);

/** Detect a merge, rebase, or similar operation in progress from the files in git_dir. */
Zist_GitOperation zist_git_detect_operation(const char *git_dir);

/** Return the path of a submodule relative to its parent repository. */
const char *zist_git_submodule_relative(const Zist_GitSnapshot *snapshot, size_t index);

/** Copy text as valid UTF-8 without NUL or carriage-return bytes, replacing invalid sequences. */
char *zist_git_clean_text(const char *data, size_t length, size_t *clean_length);

/** Release a status's storage and empty it. */
void zist_git_status_clear(Zist_GitStatus *status);

/** Release a location's storage and empty it. */
void zist_git_location_clear(Zist_GitLocation *location);

/** Release a snapshot's storage and empty it. */
void zist_git_snapshot_clear(Zist_GitSnapshot *snapshot);
