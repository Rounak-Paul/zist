#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "git.h"
#include "git_process.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

enum {
    LOCAL_TIMEOUT = 60 * 1000,
    REFRESH_TIMEOUT = 30 * 1000,
    NETWORK_TIMEOUT = 5 * 60 * 1000,
    TRANSFER_TIMEOUT = 15 * 60 * 1000,
    MESSAGE_LIMIT = 900,
    PATH_BATCH = 64,
};
static const size_t refresh_limit = 64u * 1024 * 1024;
static const size_t view_limit = 8u * 1024 * 1024;
static const uint64_t refresh_interval = 5000 * 1000000ULL;
static const uint64_t settle_delay = 350 * 1000000ULL;

typedef enum {
    STEP_DISCOVER, STEP_STATUS, STEP_BRANCHES, STEP_REMOTES, STEP_STASHES, STEP_LOG, STEP_SUBMODULES,
    STEP_SUBMODULES_CACHED, STEP_PARENT_CONFIG, STEP_PARENT_STATUS, STEP_DONE,
} Step;

/** A NULL-terminated argument array under construction. */
typedef struct {
    char **items;
    size_t count, capacity;
    bool failed;
} Args;

/** One queued command sequence. Its commands run in order and stop at the first failure. */
typedef struct Job {
    struct Job *next;
    Zist_GitAction action;
    char *directory, *label, *title, *created, *success;
    char ***commands;
    size_t command_count, command;
    uint32_t timeout;
    bool network, writes, view, allow_one, reset_worktree;
} Job;

/** A filesystem watch whose handle outlives the controller until libuv closes it. */
typedef struct {
    uv_fs_event_t handle;
    Zist_Git *git;
    char *path;
} Watch;

struct Zist_Git {
    Zist_GitCallbacks callbacks;
    char *project;
    char **trail_dirs, **trail_names;
    size_t trail_count;
    Zist_GitState state;
    char *problem;
    Zist_GitSnapshot snapshot;
    uint64_t fingerprint;
    Job *queue, *job;
    Zist_GitProcess *process;
    /* Refresh pipeline */
    bool refresh_wanted, refreshing, stale;
    Step step;
    int parent_cursor;
    Zist_GitSnapshot building;
    Zist_GitStatus parent_status;
    char *working_submodules;
    size_t working_length;
    char *warning;
    uint64_t building_print, last_refresh, due, quiet_until;
    /* Last command and view */
    char *message;
    bool message_error;
    char *output_title, *output_text;
    Zist_GitOutput output;
    Watch *watches[2];
};

static void pump(Zist_Git *git);
static void notify(Zist_Git *git);

/* ---- Small helpers ---- */

/** Copy a string, or return NULL for NULL. */
static char *copy(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *result = malloc(size);
    if (result) memcpy(result, text, size);
    return result;
}

/** Format into a new string. */
static char *format(const char *pattern, ...)
{
    va_list args;
    va_start(args, pattern);
    int size = vsnprintf(NULL, 0, pattern, args);
    va_end(args);
    if (size < 0) return NULL;
    char *text = malloc((size_t)size + 1);
    if (!text) return NULL;
    va_start(args, pattern);
    vsnprintf(text, (size_t)size + 1, pattern, args);
    va_end(args);
    return text;
}

/** Join a folder and a '/'-separated relative path. */
static char *join_path(const char *directory, const char *path)
{
    if (!path || !*path) return copy(directory);
    size_t length = strlen(directory);
    bool slash = length && (directory[length - 1] == '/' || directory[length - 1] == '\\');
    return format(slash ? "%s%s" : "%s/%s", directory, path);
}

/** Replace an owned string. */
static void replace(char **field, char *value)
{
    free(*field);
    *field = value;
}

/** Mix bytes into an FNV-1a fingerprint. */
static uint64_t mix(uint64_t hash, const void *data, size_t length)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < length; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

/** Mix a possibly NULL string, with a terminator, into a fingerprint. */
static uint64_t mix_text(uint64_t hash, const char *text)
{
    return text ? mix(hash, text, strlen(text) + 1) : mix(hash, "\1", 1);
}

/** Append a copied argument. */
static void push(Args *args, const char *value)
{
    if (args->failed) return;
    if (args->count + 2 > args->capacity) {
        size_t capacity = args->capacity ? args->capacity * 2 : 16;
        char **items = realloc(args->items, capacity * sizeof(*items));
        if (!items) {
            args->failed = true;
            return;
        }
        args->items = items;
        args->capacity = capacity;
    }
    char *item = copy(value);
    if (!item) {
        args->failed = true;
        return;
    }
    args->items[args->count++] = item;
    args->items[args->count] = NULL;
}

/** Free a NULL-terminated argument array. */
static void free_args(char **args)
{
    if (!args) return;
    for (size_t i = 0; args[i]; ++i) free(args[i]);
    free(args);
}

/** Release a job. */
static void free_job(Job *job)
{
    if (!job) return;
    for (size_t i = 0; i < job->command_count; ++i) free_args(job->commands[i]);
    free(job->commands);
    free(job->directory);
    free(job->label);
    free(job->title);
    free(job->created);
    free(job->success);
    free(job);
}

/** Append a finished argument list to a job; takes ownership. Returns false on failure. */
static bool add_args(Job *job, Args *args)
{
    if (args->failed || !args->items) {
        free_args(args->items);
        *args = (Args){0};
        return false;
    }
    char ***commands = realloc(job->commands, (job->command_count + 1) * sizeof(*commands));
    if (!commands) {
        free_args(args->items);
        *args = (Args){0};
        return false;
    }
    job->commands = commands;
    job->commands[job->command_count++] = args->items;
    *args = (Args){0};
    return true;
}

/** Append a command given as NULL-terminated string arguments. */
static bool add_command(Job *job, ...)
{
    Args args = {0};
    va_list list;
    va_start(list, job);
    for (const char *value = va_arg(list, const char *); value; value = va_arg(list, const char *)) push(&args, value);
    va_end(list);
    return add_args(job, &args);
}

/** Return the folder of the selected repository: the project, or the innermost opened submodule. */
static const char *selected_directory(const Zist_Git *git)
{
    return git->trail_count ? git->trail_dirs[git->trail_count - 1] : git->project;
}

/** Return the selected repository's working tree root from the snapshot, or NULL before discovery. */
static const char *repository_root(const Zist_Git *git)
{
    return git->state == ZIST_GIT_STATE_READY ? git->snapshot.location.root : NULL;
}

/** Report whether a branch, tag, or remote name is safe to pass to Git as a positional argument. */
static bool valid_name(const char *name)
{
    if (!name || !*name || name[0] == '-' || strlen(name) > 250) return false;
    for (const unsigned char *c = (const unsigned char *)name; *c; ++c) {
        if (*c <= ' ' || *c == 0x7f || strchr("~^:?*[\\", *c)) return false;
    }
    return !strstr(name, "..") && !strstr(name, "@{") && name[strlen(name) - 1] != '/' &&
           name[strlen(name) - 1] != '.';
}

/** Report whether a URL or path given by the user is safe to pass as a positional argument. */
static bool valid_location(const char *text)
{
    if (!text || !*text || text[0] == '-') return false;
    for (const unsigned char *c = (const unsigned char *)text; *c; ++c) if (*c < ' ' || *c == 0x7f) return false;
    return true;
}

/** Report whether a relative path stays inside its repository. */
static bool valid_relative(const char *path)
{
    if (!valid_location(path) || path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':')) return false;
    for (const char *part = path; *part;) {
        size_t span = strcspn(part, "/\\");
        if (span == 2 && part[0] == '.' && part[1] == '.') return false;
        part += span;
        if (*part) ++part;
    }
    return true;
}

/** Report whether text is a commit hash. */
static bool valid_hash(const char *text)
{
    size_t length = text ? strlen(text) : 0;
    if (length < 4 || length > 64) return false;
    return strspn(text, "0123456789abcdefABCDEF") == length;
}

/** Report whether text names a stash entry. */
static bool valid_stash(const char *text)
{
    if (!text || strncmp(text, "stash@{", 7)) return false;
    size_t digits = strspn(text + 7, "0123456789");
    return digits && !strcmp(text + 7 + digits, "}");
}

/** Return the readable part of Git's error output: its error and fatal lines, else everything. */
static char *error_text(const Zist_GitResult *result)
{
    const char *source = result->err_length ? result->err : result->out;
    size_t length = result->err_length ? result->err_length : result->out_length;
    char *clean = zist_git_clean_text(source, length, &length);
    if (!clean) return NULL;
    char *text = malloc(MESSAGE_LIMIT + 4);
    if (!text) {
        free(clean);
        return NULL;
    }
    size_t used = 0;
    bool important = strstr(clean, "error:") || strstr(clean, "fatal:");
    for (char *line = clean; *line && used < MESSAGE_LIMIT;) {
        size_t span = strcspn(line, "\n");
        bool keep = span && strncmp(line, "hint:", 5) &&
                    (!important || !strncmp(line, "error:", 6) || !strncmp(line, "fatal:", 6) || line[0] == '\t' ||
                     line[0] == ' ');
        const char *start = line;
        if (!strncmp(start, "error: ", 7) || !strncmp(start, "fatal: ", 7)) start += 7;
        size_t size = span - (size_t)(start - line);
        if (keep) {
            if (used) text[used++] = '\n';
            if (size > MESSAGE_LIMIT - used) size = MESSAGE_LIMIT - used;
            memcpy(text + used, start, size);
            used += size;
        }
        line += span;
        if (*line) ++line;
    }
    if (used >= MESSAGE_LIMIT) {
        memcpy(text + used, "…", 3);
        used += 3;
    }
    text[used] = '\0';
    free(clean);
    if (!used) {
        free(text);
        return format("Git exited with status %d", result->status);
    }
    return text;
}

/* ---- Filesystem watching ---- */

/** Free a watch once libuv has released its handle. */
static void watch_closed(uv_handle_t *handle)
{
    Watch *watch = handle->data;
    free(watch->path);
    free(watch);
}

/** Close a watch; the controller forgets it immediately. */
static void close_watch(Watch *watch)
{
    if (!watch) return;
    watch->git = NULL;
    uv_close((uv_handle_t *)&watch->handle, watch_closed);
}

/** Schedule a settled refresh after a change on disk that Zist did not make itself. */
static void watch_event(uv_fs_event_t *handle, const char *filename, int events, int status)
{
    (void)filename;
    (void)events;
    Watch *watch = handle->data;
    Zist_Git *git = watch->git;
    if (!git || status < 0) return;
    uint64_t now = uv_hrtime();
    if (git->process || now < git->quiet_until) return;
    git->stale = true;
    git->due = now + settle_delay;
}

/** Watch path, reusing an existing watch of the same folder. */
static void watch_path(Zist_Git *git, size_t slot, const char *path)
{
    Watch *current = git->watches[slot];
    if (current && path && !strcmp(current->path, path)) return;
    close_watch(current);
    git->watches[slot] = NULL;
    if (!path) return;
    Watch *watch = calloc(1, sizeof(*watch));
    if (!watch || !(watch->path = copy(path)) || uv_fs_event_init(uv_default_loop(), &watch->handle)) {
        if (watch) free(watch->path);
        free(watch);
        return;
    }
    watch->git = git;
    watch->handle.data = watch;
    /* Recursion is honored on macOS and Windows; elsewhere the periodic refresh covers nested folders. */
    if (uv_fs_event_start(&watch->handle, watch_event, path, slot == 0 ? UV_FS_EVENT_RECURSIVE : 0) &&
        uv_fs_event_start(&watch->handle, watch_event, path, 0)) {
        watch->git = NULL;
        uv_close((uv_handle_t *)&watch->handle, watch_closed);
        return;
    }
    git->watches[slot] = watch;
}

/* ---- Refresh pipeline ---- */

/** Report a state change to the owner. */
static void notify(Zist_Git *git)
{
    if (git->callbacks.changed) git->callbacks.changed(git->callbacks.context);
}

static void refresh_done(const Zist_GitResult *result, void *context);

/** Find the next opened parent of nested submodules after the cursor, or return false at the end. */
static bool next_parent(Zist_Git *git)
{
    for (size_t i = (size_t)(git->parent_cursor + 1); i < git->building.submodule_count; ++i) {
        const Zist_GitSubmodule *submodule = &git->building.submodules[i];
        if (submodule->has_children && submodule->state != ZIST_GIT_SUBMODULE_UNINITIALIZED) {
            git->parent_cursor = (int)i;
            return true;
        }
    }
    return false;
}

/** Finish a refresh: publish the new snapshot and its state, and keep watching the repository. */
static void finish_refresh(Zist_Git *git, Zist_GitState state, const char *problem)
{
    git->refreshing = false;
    git->process = NULL;
    git->last_refresh = uv_hrtime();
    git->quiet_until = git->last_refresh + settle_delay;
    git->stale = false;
    git->due = 0;
    uint64_t print = git->building_print;
    if (state == ZIST_GIT_STATE_READY) {
        Zist_GitSnapshot *snapshot = &git->building;
        snapshot->operation = zist_git_detect_operation(snapshot->location.git_dir);
        print = mix(print, &snapshot->operation, sizeof(snapshot->operation));
        for (size_t i = 0; i < snapshot->submodule_count; ++i) {
            Zist_GitSubmodule *submodule = &snapshot->submodules[i];
            if (submodule->state == ZIST_GIT_SUBMODULE_UNINITIALIZED) continue;
            char *directory = join_path(snapshot->location.root, submodule->path);
            if (directory) zist_git_read_head(directory, &submodule->branch, &submodule->detached);
            free(directory);
            print = mix_text(print, submodule->branch);
        }
    } else {
        zist_git_snapshot_clear(&git->building);
    }
    const char *message = state == ZIST_GIT_STATE_READY ? git->warning : problem;
    print = mix(print, &state, sizeof(state));
    print = mix_text(print, message);
    bool changed = print != git->fingerprint || state != git->state;
    zist_git_snapshot_clear(&git->snapshot);
    git->snapshot = git->building;
    git->building = (Zist_GitSnapshot){0};
    zist_git_status_clear(&git->parent_status);
    free(git->working_submodules);
    git->working_submodules = NULL;
    git->state = state;
    git->fingerprint = print;
    replace(&git->problem, copy(message));
    replace(&git->warning, NULL);
    watch_path(git, 0, state == ZIST_GIT_STATE_READY ? git->snapshot.location.root : NULL);
    watch_path(git, 1, state == ZIST_GIT_STATE_READY ? git->snapshot.location.git_dir : NULL);
    if (changed) notify(git);
    pump(git);
}

/** Start the command for the pipeline's current step. */
static void run_step(Zist_Git *git)
{
    const Zist_GitSnapshot *building = &git->building;
    const char *root = building->location.root;
    char *directory = NULL;
    const char *argv[16] = {0};
    switch (git->step) {
    case STEP_DISCOVER:
        directory = copy(selected_directory(git));
        argv[0] = "rev-parse";
        argv[1] = "--show-toplevel";
        argv[2] = "--absolute-git-dir";
        argv[3] = "--git-common-dir";
        argv[4] = "--show-prefix";
        argv[5] = "--show-superproject-working-tree";
        break;
    case STEP_STATUS:
        directory = copy(root);
        argv[0] = "status";
        argv[1] = "--porcelain=v2";
        argv[2] = "--branch";
        argv[3] = "-z";
        argv[4] = "--untracked-files=all";
        argv[5] = "--ignore-submodules=none";
        break;
    case STEP_BRANCHES:
        directory = copy(root);
        argv[0] = "for-each-ref";
        argv[1] = "--sort=refname";
        argv[2] = ZIST_GIT_BRANCH_FORMAT;
        argv[3] = "refs/heads";
        argv[4] = "refs/remotes";
        break;
    case STEP_REMOTES:
        directory = copy(root);
        argv[0] = "remote";
        argv[1] = "-v";
        break;
    case STEP_STASHES:
        directory = copy(root);
        argv[0] = "stash";
        argv[1] = "list";
        argv[2] = ZIST_GIT_STASH_FORMAT;
        break;
    case STEP_LOG:
        directory = copy(root);
        argv[0] = "log";
        argv[1] = "-z";
        argv[2] = "--max-count=200";
        argv[3] = "--date=short";
        argv[4] = ZIST_GIT_LOG_FORMAT;
        argv[5] = "HEAD";
        argv[6] = "--";
        break;
    case STEP_SUBMODULES:
    case STEP_SUBMODULES_CACHED:
        directory = copy(root);
        argv[0] = "submodule";
        argv[1] = "status";
        argv[2] = "--recursive";
        argv[3] = git->step == STEP_SUBMODULES_CACHED ? "--cached" : NULL;
        break;
    case STEP_PARENT_CONFIG:
    case STEP_PARENT_STATUS:
        directory = git->parent_cursor < 0 ? copy(root) :
                    join_path(root, building->submodules[git->parent_cursor].path);
        if (git->step == STEP_PARENT_CONFIG) {
            argv[0] = "config";
            argv[1] = "-z";
            argv[2] = "--file";
            argv[3] = ".gitmodules";
            argv[4] = "--get-regexp";
            argv[5] = "^submodule\\.";
        } else {
            argv[0] = "status";
            argv[1] = "--porcelain=v2";
            argv[2] = "-z";
            argv[3] = "--ignore-submodules=none";
        }
        break;
    case STEP_DONE:
        finish_refresh(git, ZIST_GIT_STATE_READY, NULL);
        return;
    }
    const char *error = "Out of memory";
    git->process = directory ? zist_git_spawn(directory, argv, REFRESH_TIMEOUT, refresh_limit, refresh_done, git, &error) :
                   NULL;
    free(directory);
    if (!git->process) {
        bool missing = strstr(error, "not found") != NULL;
        finish_refresh(git, missing ? ZIST_GIT_STATE_MISSING : ZIST_GIT_STATE_FAILED, error);
    }
}

/** Interpret a failed discovery. */
static void discovery_failed(Zist_Git *git, const Zist_GitResult *result)
{
    char *text = error_text(result);
    if (text && (strstr(text, "not a git repository") || strstr(text, "must be run in a work tree"))) {
        finish_refresh(git, ZIST_GIT_STATE_NOT_REPOSITORY,
                       strstr(text, "work tree") ? "This folder is inside a Git directory, not a working tree" :
                       "This project is not a Git repository");
    } else if (text && strstr(text, "dubious ownership")) {
        finish_refresh(git, ZIST_GIT_STATE_FAILED, "Git refuses to use this repository because another user owns "
                       "it. Add it to safe.directory in your Git configuration to trust it.");
    } else {
        finish_refresh(git, ZIST_GIT_STATE_FAILED, text ? text : "Could not read this repository");
    }
    free(text);
}

/** Note a non-fatal refresh failure. */
static void warn(Zist_Git *git, const char *what, const Zist_GitResult *result)
{
    if (git->warning) return;
    char *text = result ? error_text(result) : NULL;
    git->warning = text ? format("%s: %s", what, text) : copy(what);
    free(text);
}

/** Parse one pipeline step's output and start the next. */
static void refresh_done(const Zist_GitResult *result, void *context)
{
    Zist_Git *git = context;
    git->process = NULL;
    Zist_GitSnapshot *building = &git->building;
    git->building_print = mix(git->building_print, &git->step, sizeof(git->step));
    git->building_print = mix(git->building_print, result->out, result->out_length);
    bool ok = result->status == 0 && !result->timed_out && !result->cancelled && !result->truncated;
    if (result->timed_out || result->cancelled) {
        finish_refresh(git, ZIST_GIT_STATE_FAILED, result->timed_out ? "Reading the repository timed out" :
                       "Reading the repository was cancelled");
        return;
    }
    switch (git->step) {
    case STEP_DISCOVER:
        if (!ok) {
            discovery_failed(git, result);
            return;
        }
        if (!zist_git_parse_location(result->out, result->out_length, selected_directory(git), &building->location)) {
            finish_refresh(git, ZIST_GIT_STATE_FAILED, "Git did not report where this repository is");
            return;
        }
        git->step = STEP_STATUS;
        break;
    case STEP_STATUS: {
        const char *error = NULL;
        if (result->truncated) {
            finish_refresh(git, ZIST_GIT_STATE_FAILED, "This repository has too many changes to list");
            return;
        }
        if (!ok || !zist_git_parse_status(result->out, result->out_length, &building->status, &error)) {
            char *text = ok ? NULL : error_text(result);
            finish_refresh(git, ZIST_GIT_STATE_FAILED, text ? text : error ? error : "Could not read Git status");
            free(text);
            return;
        }
        git->step = STEP_BRANCHES;
        break;
    }
    case STEP_BRANCHES:
        if (!ok || !zist_git_parse_branches(result->out, result->out_length, building)) warn(git, "Branches", ok ? NULL : result);
        git->step = STEP_REMOTES;
        break;
    case STEP_REMOTES:
        if (!ok || !zist_git_parse_remotes(result->out, result->out_length, building)) warn(git, "Remotes", ok ? NULL : result);
        git->step = STEP_STASHES;
        break;
    case STEP_STASHES:
        if (!ok || !zist_git_parse_stashes(result->out, result->out_length, building)) warn(git, "Stashes", ok ? NULL : result);
        git->step = building->status.unborn ? STEP_SUBMODULES : STEP_LOG;
        break;
    case STEP_LOG:
        if (!ok || !zist_git_parse_log(result->out, result->out_length, building)) warn(git, "History", ok ? NULL : result);
        git->step = STEP_SUBMODULES;
        break;
    case STEP_SUBMODULES:
        if (!ok) {
            warn(git, "Submodules", result);
            git->step = STEP_DONE;
            break;
        }
        git->working_submodules = malloc(result->out_length + 1);
        if (!git->working_submodules) {
            warn(git, "Submodules", NULL);
            git->step = STEP_DONE;
            break;
        }
        memcpy(git->working_submodules, result->out, result->out_length + 1);
        git->working_length = result->out_length;
        git->step = STEP_SUBMODULES_CACHED;
        break;
    case STEP_SUBMODULES_CACHED: {
        const char *error = NULL;
        if (!zist_git_parse_submodules(git->working_submodules, git->working_length, ok ? result->out : NULL,
                                       ok ? result->out_length : 0, building, &error)) {
            warn(git, error ? error : "Submodules", NULL);
            git->step = STEP_DONE;
            break;
        }
        git->parent_cursor = -1;
        git->step = building->submodule_count ? STEP_PARENT_CONFIG : STEP_DONE;
        break;
    }
    case STEP_PARENT_CONFIG:
        /* A missing .gitmodules exits with status 1 and lists nothing. */
        if (ok) zist_git_apply_gitmodules(result->out, result->out_length, git->parent_cursor, building);
        if (git->parent_cursor < 0) {
            zist_git_apply_submodule_status(&building->status, ZIST_GIT_NO_PARENT, building);
            git->step = next_parent(git) ? STEP_PARENT_CONFIG : STEP_DONE;
        } else {
            git->step = STEP_PARENT_STATUS;
        }
        break;
    case STEP_PARENT_STATUS:
        if (ok && zist_git_parse_status(result->out, result->out_length, &git->parent_status, NULL)) {
            zist_git_apply_submodule_status(&git->parent_status, git->parent_cursor, building);
        }
        zist_git_status_clear(&git->parent_status);
        git->step = next_parent(git) ? STEP_PARENT_CONFIG : STEP_DONE;
        break;
    case STEP_DONE:
        break;
    }
    run_step(git);
}

/** Begin a refresh of the selected repository. */
static void start_refresh(Zist_Git *git)
{
    git->refresh_wanted = false;
    git->refreshing = true;
    zist_git_snapshot_clear(&git->building);
    zist_git_status_clear(&git->parent_status);
    free(git->working_submodules);
    git->working_submodules = NULL;
    replace(&git->warning, NULL);
    git->building_print = 1469598103934665603ULL;
    git->building_print = mix_text(git->building_print, selected_directory(git));
    git->step = STEP_DISCOVER;
    run_step(git);
}

/* ---- Command queue ---- */

static void job_done(const Zist_GitResult *result, void *context);

/** Publish a read-only view's text, or the reason it could not be produced. */
static void publish_output(Zist_Git *git, const char *title, const char *data, size_t length, bool failed,
                           bool truncated)
{
    size_t clean_length = 0;
    char *text = zist_git_clean_text(data, length, &clean_length);
    replace(&git->output_title, copy(title));
    replace(&git->output_text, text);
    git->output = (Zist_GitOutput){
        .title = git->output_title ? git->output_title : "Git", .text = text ? text : "", .length = text ? clean_length : 0,
        .failed = failed || !text, .truncated = truncated,
    };
    if (git->callbacks.output_ready) git->callbacks.output_ready(git->callbacks.context);
}

/** Complete the running job and move on to the next one. */
static void finish_job(Zist_Git *git, bool ok, char *message)
{
    Job *job = git->job;
    git->job = NULL;
    git->process = NULL;
    git->quiet_until = uv_hrtime() + settle_delay;
    if (job->view) {
        if (!ok) publish_output(git, job->title, message ? message : "Git failed", message ? strlen(message) : 10, true, false);
        free(message);
    } else {
        replace(&git->message, ok ? copy(job->success) : message);
        if (ok) free(message);
        git->message_error = !ok;
        git->refresh_wanted = true;
        if (job->writes && git->callbacks.worktree_changed) {
            git->callbacks.worktree_changed(job->directory, git->callbacks.context);
        }
        if (ok && job->created && git->callbacks.cloned) git->callbacks.cloned(job->created, git->callbacks.context);
        if (ok && job->reset_worktree) {
            /* The selected folder changed identity, such as a fresh clone; rediscover from scratch. */
            git->state = ZIST_GIT_STATE_LOADING;
        }
    }
    free_job(job);
    notify(git);
    pump(git);
}

/** Start the current command of the running job. */
static void run_command(Zist_Git *git)
{
    Job *job = git->job;
    const char *error = NULL;
    git->process = zist_git_spawn(job->directory, (const char *const *)job->commands[job->command], job->timeout,
                                  job->view ? view_limit : refresh_limit, job_done, git, &error);
    if (!git->process) finish_job(git, false, copy(error ? error : "Could not start Git"));
}

/** Advance a job after one of its commands finishes. */
static void job_done(const Zist_GitResult *result, void *context)
{
    Zist_Git *git = context;
    Job *job = git->job;
    git->process = NULL;
    if (result->cancelled) {
        finish_job(git, false, format("%s was cancelled", job->label));
        return;
    }
    if (result->timed_out) {
        finish_job(git, false, format("%s did not finish in time and was stopped. Check your network and "
                                      "credentials, then try again.", job->label));
        return;
    }
    if (job->view && result->truncated && result->out_length) {
        publish_output(git, job->title, result->out, result->out_length, false, true);
        finish_job(git, true, NULL);
        return;
    }
    bool ok = result->status == 0 || (job->allow_one && result->status == 1);
    if (!ok) {
        finish_job(git, false, error_text(result));
        return;
    }
    if (job->view) {
        if (++job->command < job->command_count) {
            run_command(git);
            return;
        }
        const char *empty = "No differences.";
        bool blank = !result->out_length;
        publish_output(git, job->title, blank ? empty : result->out, blank ? strlen(empty) : result->out_length, false,
                       result->truncated);
        finish_job(git, true, NULL);
        return;
    }
    if (++job->command < job->command_count) {
        run_command(git);
        return;
    }
    finish_job(git, true, NULL);
}

/** Start queued work: commands first, then a refresh that reflects them. */
static void pump(Zist_Git *git)
{
    if (git->process || git->job || git->refreshing) return;
    if (git->queue) {
        git->job = git->queue;
        git->queue = git->job->next;
        git->job->next = NULL;
        if (git->job->view) {
            replace(&git->output_title, copy(git->job->title));
            replace(&git->output_text, NULL);
            git->output = (Zist_GitOutput){.title = git->output_title ? git->output_title : "Git", .text = "",
                                           .loading = true};
            if (git->callbacks.output_ready) git->callbacks.output_ready(git->callbacks.context);
        }
        notify(git);
        run_command(git);
        return;
    }
    if (git->refresh_wanted && git->project) start_refresh(git);
}

/** Create an empty job that runs in directory. */
static Job *new_job(Zist_GitAction action, const char *directory, const char *label, const char *success)
{
    Job *job = calloc(1, sizeof(*job));
    if (!job) return NULL;
    job->action = action;
    job->directory = copy(directory);
    job->label = copy(label);
    job->success = copy(success);
    job->timeout = LOCAL_TIMEOUT;
    if (!job->directory || !job->label || (success && !job->success)) {
        free_job(job);
        return NULL;
    }
    return job;
}

/** Add commands that pass paths to Git in batches, keeping each command line short. */
static bool add_batched(Job *job, const char *const *prefix, const char *const *paths, size_t count)
{
    for (size_t first = 0; first < count; first += PATH_BATCH) {
        Args args = {0};
        for (size_t i = 0; prefix[i]; ++i) push(&args, prefix[i]);
        push(&args, "--");
        for (size_t i = first; i < count && i < first + PATH_BATCH; ++i) push(&args, paths[i]);
        if (!add_args(job, &args)) return false;
    }
    return true;
}

const Zist_GitFile *zist_git_find_file(const Zist_Git *git, const char *path)
{
    if (!path) return NULL;
    const Zist_GitStatus *status = &git->snapshot.status;
    for (size_t i = 0; i < status->file_count; ++i) {
        if (!strcmp(status->files[i].path, path)) return &status->files[i];
    }
    return NULL;
}

/** Find a submodule of the selected repository by path, or return -1. */
static int find_submodule(const Zist_Git *git, const char *path)
{
    if (!path) return -1;
    for (size_t i = 0; i < git->snapshot.submodule_count; ++i) {
        if (!strcmp(git->snapshot.submodules[i].path, path)) return (int)i;
    }
    return -1;
}

/** Return the folder of the repository that directly contains a submodule. */
static char *submodule_parent(const Zist_Git *git, int index)
{
    const Zist_GitSubmodule *submodule = &git->snapshot.submodules[index];
    const char *root = git->snapshot.location.root;
    if (submodule->parent == ZIST_GIT_NO_PARENT) return copy(root);
    return join_path(root, git->snapshot.submodules[submodule->parent].path);
}

/** Return the remote a new branch should be pushed to: origin, else the first remote. */
static const char *push_remote(const Zist_Git *git)
{
    for (size_t i = 0; i < git->snapshot.remote_count; ++i) {
        if (!strcmp(git->snapshot.remotes[i].name, "origin")) return "origin";
    }
    return git->snapshot.remote_count ? git->snapshot.remotes[0].name : NULL;
}

/** Find a local or remote branch in the snapshot. */
static const Zist_GitBranch *find_branch(const Zist_Git *git, const char *name, bool remote)
{
    for (size_t i = 0; i < git->snapshot.branch_count; ++i) {
        const Zist_GitBranch *branch = &git->snapshot.branches[i];
        if (branch->remote == remote && !strcmp(branch->name, name)) return branch;
    }
    return NULL;
}

/** Build the job for a request against a ready repository. */
static Job *repository_job(Zist_Git *git, const Zist_GitRequest *request, const char **error)
{
    const Zist_GitSnapshot *snapshot = &git->snapshot;
    const Zist_GitStatus *status = &snapshot->status;
    const char *root = snapshot->location.root;
    const char *text = request->text;
    Job *job = NULL;
    *error = "Out of memory";
    switch (request->action) {
    case ZIST_GIT_STAGE:
        if (!text) break;
        if ((job = new_job(request->action, root, "Staging", NULL))) add_command(job, "add", "-A", "--", text, NULL);
        return job;
    case ZIST_GIT_UNSTAGE: {
        if (!text) break;
        const Zist_GitFile *file = zist_git_find_file(git, text);
        if (!(job = new_job(request->action, root, "Unstaging", NULL))) return NULL;
        if (status->unborn) add_command(job, "rm", "--cached", "-r", "-q", "--", text, NULL);
        else if (file && file->original) add_command(job, "reset", "-q", "--", text, file->original, NULL);
        else add_command(job, "reset", "-q", "--", text, NULL);
        return job;
    }
    case ZIST_GIT_DISCARD: {
        const Zist_GitFile *file = zist_git_find_file(git, text);
        if (!file) {
            *error = "This file has no changes to discard";
            return NULL;
        }
        if (file->kind == ZIST_GIT_UNMERGED) {
            *error = "Resolve the conflict first: keep ours, keep theirs, or edit the file and stage it";
            return NULL;
        }
        if (file->submodule) {
            *error = "Use Update on the submodule to return it to the commit this repository records";
            return NULL;
        }
        if (file->kind != ZIST_GIT_UNTRACKED && file->unstaged == '.') {
            *error = "This file has only staged changes; unstage it first";
            return NULL;
        }
        if (!(job = new_job(request->action, root, "Discarding changes", NULL))) return NULL;
        job->writes = true;
        if (file->kind == ZIST_GIT_UNTRACKED) add_command(job, "clean", "-f", "-q", "--", text, NULL);
        else add_command(job, "checkout", "-q", "--", text, NULL);
        return job;
    }
    case ZIST_GIT_STAGE_ALL:
        if ((job = new_job(request->action, root, "Staging all changes", NULL))) add_command(job, "add", "-A", "--", ".", NULL);
        return job;
    case ZIST_GIT_UNSTAGE_ALL:
        if (!status->staged) {
            *error = "Nothing is staged";
            return NULL;
        }
        if (!(job = new_job(request->action, root, "Unstaging all changes", NULL))) return NULL;
        if (status->unborn) add_command(job, "rm", "--cached", "-r", "-q", "--", ".", NULL);
        else add_command(job, "reset", "-q", NULL);
        return job;
    case ZIST_GIT_DISCARD_ALL: {
        const char **tracked = calloc(status->file_count + 1, sizeof(*tracked));
        const char **untracked = calloc(status->file_count + 1, sizeof(*untracked));
        size_t tracked_count = 0, untracked_count = 0;
        for (size_t i = 0; tracked && untracked && i < status->file_count; ++i) {
            const Zist_GitFile *file = &status->files[i];
            if (file->kind == ZIST_GIT_UNTRACKED) untracked[untracked_count++] = file->path;
            else if (file->kind != ZIST_GIT_UNMERGED && !file->submodule && file->unstaged != '.') {
                tracked[tracked_count++] = file->path;
            }
        }
        if (tracked && untracked && !tracked_count && !untracked_count) *error = "There are no unstaged changes to discard";
        else if (tracked && untracked && (job = new_job(request->action, root, "Discarding all changes", "Discarded all unstaged changes"))) {
            static const char *const restore[] = {"checkout", "-q", NULL};
            static const char *const clean[] = {"clean", "-f", "-q", NULL};
            job->writes = true;
            if (!add_batched(job, restore, tracked, tracked_count) || !add_batched(job, clean, untracked, untracked_count)) {
                free_job(job);
                job = NULL;
            }
        }
        free(tracked);
        free(untracked);
        return job;
    }
    case ZIST_GIT_RESOLVE:
        if (!text) break;
        if (!(job = new_job(request->action, root, "Resolving conflict", NULL))) return NULL;
        job->writes = true;
        add_command(job, "checkout", request->flag ? "--theirs" : "--ours", "--", text, NULL);
        add_command(job, "add", "--", text, NULL);
        return job;
    case ZIST_GIT_COMMIT: {
        bool empty = !text || strspn(text, " \t\r\n") == strlen(text);
        if (empty && !request->flag) {
            *error = "Write a commit message first";
            return NULL;
        }
        if (status->conflicted) {
            *error = "Resolve and stage every conflicted file before committing";
            return NULL;
        }
        if (!request->flag && !status->staged && snapshot->operation != ZIST_GIT_MERGING) {
            *error = "Stage the changes to commit first";
            return NULL;
        }
        if (request->flag && status->unborn) {
            *error = "There is no commit to amend yet";
            return NULL;
        }
        if (!(job = new_job(request->action, root, request->flag ? "Amending commit" : "Committing",
                            request->flag ? "Amended the last commit" : "Committed"))) return NULL;
        if (empty) add_command(job, "commit", "-q", "--amend", "--no-edit", NULL);
        else if (request->flag) add_command(job, "commit", "-q", "--amend", "-m", text, NULL);
        else add_command(job, "commit", "-q", "-m", text, NULL);
        return job;
    }
    case ZIST_GIT_ABORT:
    case ZIST_GIT_CONTINUE: {
        static const char *const commands[][2] = {
            [ZIST_GIT_MERGING] = {"merge", "--abort"}, [ZIST_GIT_REBASING] = {"rebase", "--abort"},
            [ZIST_GIT_APPLYING] = {"am", "--abort"}, [ZIST_GIT_CHERRY_PICKING] = {"cherry-pick", "--abort"},
            [ZIST_GIT_REVERTING] = {"revert", "--abort"}, [ZIST_GIT_BISECTING] = {"bisect", "reset"},
        };
        Zist_GitOperation operation = snapshot->operation;
        if (operation == ZIST_GIT_IDLE || (request->action == ZIST_GIT_CONTINUE && operation == ZIST_GIT_BISECTING)) {
            *error = "No merge, rebase, or similar operation is in progress";
            return NULL;
        }
        bool abort = request->action == ZIST_GIT_ABORT;
        if (!(job = new_job(request->action, root, abort ? "Aborting" : "Continuing",
                            abort ? "Aborted; the branch is back where it was" : "Continued"))) return NULL;
        job->writes = true;
        if (abort) add_command(job, commands[operation][0], commands[operation][1], NULL);
        else if (operation == ZIST_GIT_MERGING) add_command(job, "commit", "-q", "--no-edit", NULL);
        else add_command(job, commands[operation][0], "--continue", NULL);
        return job;
    }
    case ZIST_GIT_FETCH:
        if (!snapshot->remote_count) {
            *error = "This repository has no remotes. Add one first.";
            return NULL;
        }
        if (!(job = new_job(request->action, root, "Fetching", "Fetched from every remote"))) return NULL;
        job->network = true;
        job->timeout = NETWORK_TIMEOUT;
        add_command(job, "fetch", "--all", "--prune", NULL);
        return job;
    case ZIST_GIT_PULL:
        if (status->detached || !status->branch) {
            *error = "Check out a branch before pulling";
            return NULL;
        }
        if (!status->upstream) {
            *error = "This branch has no upstream branch to pull from. Push it first to create one.";
            return NULL;
        }
        if (!(job = new_job(request->action, root, "Pulling", "Pulled the latest changes"))) return NULL;
        job->network = job->writes = true;
        job->timeout = NETWORK_TIMEOUT;
        if (request->flag) add_command(job, "pull", "--rebase", "--no-autostash", NULL);
        else add_command(job, "pull", "--ff-only", NULL);
        return job;
    case ZIST_GIT_PUSH: {
        if (status->detached || !status->branch) {
            *error = "Check out a branch before pushing";
            return NULL;
        }
        if (status->unborn) {
            *error = "Commit before pushing";
            return NULL;
        }
        const char *remote = push_remote(git);
        if (!status->upstream && !remote) {
            *error = "This repository has no remotes. Add one first.";
            return NULL;
        }
        if (!valid_name(status->branch) || (remote && !valid_name(remote))) {
            *error = "This branch or remote name cannot be pushed from Zist";
            return NULL;
        }
        char *success = status->upstream ? format("Pushed to %s", status->upstream) :
                        format("Pushed %s to %s and set it as the upstream", status->branch, remote);
        job = success ? new_job(request->action, root, "Pushing", success) : NULL;
        free(success);
        if (!job) return NULL;
        job->network = true;
        job->timeout = NETWORK_TIMEOUT;
        if (status->upstream) add_command(job, "push", NULL);
        else add_command(job, "push", "--set-upstream", remote, status->branch, NULL);
        return job;
    }
    case ZIST_GIT_SWITCH: {
        if (!valid_name(text)) {
            *error = "Choose a valid branch";
            return NULL;
        }
        const Zist_GitBranch *remote = find_branch(git, text, true);
        const char *local = remote && !find_branch(git, text, false) ? strchr(text, '/') + 1 : NULL;
        char *success = format("Switched to %s", local ? local : text);
        job = success ? new_job(request->action, root, "Switching branch", success) : NULL;
        free(success);
        if (!job) return NULL;
        job->writes = true;
        if (remote && local && find_branch(git, local, false)) add_command(job, "switch", local, NULL);
        else if (remote && local) add_command(job, "switch", "--track", text, NULL);
        else add_command(job, "switch", text, NULL);
        return job;
    }
    case ZIST_GIT_CREATE_BRANCH:
        if (!valid_name(text)) {
            *error = "Branch names cannot start with '-' or contain spaces, '..', or ~^:?*[\\";
            return NULL;
        }
        if (find_branch(git, text, false)) {
            *error = "A branch with this name already exists";
            return NULL;
        }
        if ((job = new_job(request->action, root, "Creating branch", "Created and switched to the new branch"))) {
            add_command(job, "checkout", "-q", "-b", text, NULL);
        }
        return job;
    case ZIST_GIT_DELETE_BRANCH: {
        const Zist_GitBranch *branch = valid_name(text) ? find_branch(git, text, false) : NULL;
        if (!branch) {
            *error = "Only local branches can be deleted here";
            return NULL;
        }
        if (branch->current) {
            *error = "Switch to another branch before deleting this one";
            return NULL;
        }
        if ((job = new_job(request->action, root, "Deleting branch", "Deleted the branch"))) {
            add_command(job, "branch", request->flag ? "-D" : "-d", text, NULL);
        }
        return job;
    }
    case ZIST_GIT_REMOTE_ADD:
        if (!valid_name(text) || !valid_location(request->extra)) {
            *error = "Enter a remote name without spaces and a URL or path";
            return NULL;
        }
        if ((job = new_job(request->action, root, "Adding remote", "Added the remote"))) {
            add_command(job, "remote", "add", text, request->extra, NULL);
        }
        return job;
    case ZIST_GIT_REMOTE_REMOVE:
        if (!valid_name(text)) break;
        if ((job = new_job(request->action, root, "Removing remote", "Removed the remote"))) {
            add_command(job, "remote", "remove", text, NULL);
        }
        return job;
    case ZIST_GIT_STASH: {
        if (!status->staged && !status->unstaged && !(request->flag && status->untracked)) {
            *error = request->flag || !status->untracked ? "There are no changes to stash" :
                     "Only untracked files changed; include them to stash them";
            return NULL;
        }
        if (status->unborn) {
            *error = "Commit once before stashing";
            return NULL;
        }
        if (!(job = new_job(request->action, root, "Stashing", "Stashed your changes"))) return NULL;
        job->writes = true;
        Args args = {0};
        push(&args, "stash");
        push(&args, "push");
        if (request->flag) push(&args, "--include-untracked");
        if (text && *text) {
            push(&args, "-m");
            push(&args, text);
        }
        add_args(job, &args);
        return job;
    }
    case ZIST_GIT_STASH_APPLY:
    case ZIST_GIT_STASH_POP:
    case ZIST_GIT_STASH_DROP: {
        if (!valid_stash(text)) {
            *error = "Choose a stash";
            return NULL;
        }
        const char *verb = request->action == ZIST_GIT_STASH_APPLY ? "apply" :
                           request->action == ZIST_GIT_STASH_POP ? "pop" : "drop";
        const char *label = request->action == ZIST_GIT_STASH_APPLY ? "Applying stash" :
                            request->action == ZIST_GIT_STASH_POP ? "Popping stash" : "Dropping stash";
        const char *success = request->action == ZIST_GIT_STASH_APPLY ? "Applied the stash; it is still saved" :
                              request->action == ZIST_GIT_STASH_POP ? "Applied and removed the stash" :
                              "Dropped the stash";
        if (!(job = new_job(request->action, root, label, success))) return NULL;
        job->writes = request->action != ZIST_GIT_STASH_DROP;
        add_command(job, "stash", verb, "-q", text, NULL);
        return job;
    }
    case ZIST_GIT_SUBMODULE_ADD:
        if (!valid_location(text) || (request->extra && *request->extra && !valid_relative(request->extra))) {
            *error = "Enter the submodule's URL and a folder inside this repository";
            return NULL;
        }
        if (!(job = new_job(request->action, root, "Adding submodule", "Added the submodule; commit to record it"))) {
            return NULL;
        }
        job->network = job->writes = true;
        job->timeout = TRANSFER_TIMEOUT;
        if (request->extra && *request->extra) add_command(job, "submodule", "add", "--", text, request->extra, NULL);
        else add_command(job, "submodule", "add", "--", text, NULL);
        return job;
    case ZIST_GIT_SUBMODULE_UPDATE_ALL:
        if (!snapshot->submodule_count) {
            *error = "This repository has no submodules";
            return NULL;
        }
        if (!(job = new_job(request->action, root, "Updating submodules", "Updated every submodule"))) return NULL;
        job->network = job->writes = true;
        job->timeout = TRANSFER_TIMEOUT;
        add_command(job, "submodule", "update", "--init", "--recursive", NULL);
        return job;
    case ZIST_GIT_SUBMODULE_SYNC:
        if (!text) {
            if (!(job = new_job(request->action, root, "Syncing submodule URLs", "Synced submodule URLs"))) return NULL;
            add_command(job, "submodule", "sync", "--recursive", NULL);
            return job;
        }
        /* fall through */
    case ZIST_GIT_SUBMODULE_UPDATE:
    case ZIST_GIT_SUBMODULE_DEINIT:
    case ZIST_GIT_SUBMODULE_REMOVE: {
        int index = find_submodule(git, text);
        if (index < 0) {
            *error = "This submodule is no longer listed";
            return NULL;
        }
        const Zist_GitSubmodule *submodule = &snapshot->submodules[index];
        if (submodule->parent != ZIST_GIT_NO_PARENT &&
            snapshot->submodules[submodule->parent].state == ZIST_GIT_SUBMODULE_UNINITIALIZED) {
            *error = "Initialize the submodule that contains this one first";
            return NULL;
        }
        if (request->action == ZIST_GIT_SUBMODULE_DEINIT && submodule->state == ZIST_GIT_SUBMODULE_UNINITIALIZED) {
            *error = "This submodule is not initialized";
            return NULL;
        }
        char *parent = submodule_parent(git, index);
        const char *relative = zist_git_submodule_relative(snapshot, (size_t)index);
        switch (request->action) {
        case ZIST_GIT_SUBMODULE_UPDATE:
            job = parent ? new_job(request->action, parent, request->flag ? "Initializing submodule" : "Updating submodule",
                                   request->flag ? "Initialized and checked out the submodule" :
                                   "Checked out the recorded commit") : NULL;
            if (job) {
                job->network = job->writes = true;
                job->timeout = TRANSFER_TIMEOUT;
                if (request->flag) add_command(job, "submodule", "update", "--init", "--recursive", "--", relative, NULL);
                else add_command(job, "submodule", "update", "--recursive", "--", relative, NULL);
            }
            break;
        case ZIST_GIT_SUBMODULE_SYNC:
            job = parent ? new_job(request->action, parent, "Syncing submodule URL", "Synced the submodule URL") : NULL;
            if (job) add_command(job, "submodule", "sync", "--recursive", "--", relative, NULL);
            break;
        case ZIST_GIT_SUBMODULE_DEINIT:
            job = parent ? new_job(request->action, parent, "Deinitializing submodule",
                                   "Deinitialized the submodule; its files were removed from the working tree") : NULL;
            if (job) {
                job->writes = true;
                add_command(job, "submodule", "deinit", "--", relative, NULL);
            }
            break;
        default:
            job = parent ? new_job(request->action, parent, "Removing submodule",
                                   "Removed the submodule; commit to record the removal") : NULL;
            if (job) {
                job->writes = true;
                add_command(job, "rm", "-q", "--", relative, NULL);
            }
            break;
        }
        free(parent);
        return job;
    }
    case ZIST_GIT_SHOW_DIFF: {
        if (!text) break;
        const Zist_GitFile *file = zist_git_find_file(git, text);
        char *title = format("%s%s", text, request->flag ? " · staged" : "");
        job = title ? new_job(request->action, root, "Loading diff", NULL) : NULL;
        if (!job) {
            free(title);
            return NULL;
        }
        job->view = true;
        job->title = title;
        const char *submodule = file && file->submodule ? "--submodule=diff" : "--submodule=short";
        if (file && file->kind == ZIST_GIT_UNTRACKED) {
            job->allow_one = true;
#ifdef _WIN32
            /* Git for Windows treats NUL as the empty side of a no-index diff. */
            add_command(job, "diff", "--no-index", "--no-ext-diff", "--", "NUL", text, NULL);
#else
            add_command(job, "diff", "--no-index", "--no-ext-diff", "--", "/dev/null", text, NULL);
#endif
        } else if (request->flag && file && file->original) {
            add_command(job, "diff", "--cached", "-M", "--no-ext-diff", submodule, "--", file->original, text, NULL);
        } else if (request->flag) {
            add_command(job, "diff", "--cached", "--no-ext-diff", submodule, "--", text, NULL);
        } else {
            add_command(job, "diff", "--no-ext-diff", submodule, "--", text, NULL);
        }
        return job;
    }
    case ZIST_GIT_SHOW_COMMIT: {
        if (!valid_hash(text)) break;
        char *title = format("Commit %.12s", text);
        job = title ? new_job(request->action, root, "Loading commit", NULL) : NULL;
        if (!job) {
            free(title);
            return NULL;
        }
        job->view = true;
        job->title = title;
        add_command(job, "show", "--stat", "--patch", "--format=fuller", "--no-ext-diff", "--submodule=log", text, "--",
                    NULL);
        return job;
    }
    case ZIST_GIT_SHOW_STASH: {
        if (!valid_stash(text)) break;
        char *title = format("Stash %s", text);
        job = title ? new_job(request->action, root, "Loading stash", NULL) : NULL;
        if (!job) {
            free(title);
            return NULL;
        }
        job->view = true;
        job->title = title;
        add_command(job, "stash", "show", "--stat", "--patch", "--no-ext-diff", text, NULL);
        return job;
    }
    case ZIST_GIT_SHOW_SUBMODULE: {
        int index = find_submodule(git, text);
        if (index < 0) break;
        char *parent = submodule_parent(git, index);
        char *title = format("Submodule %s", text);
        job = parent && title ? new_job(request->action, parent, "Loading submodule changes", NULL) : NULL;
        free(parent);
        if (!job) {
            free(title);
            return NULL;
        }
        job->view = true;
        job->title = title;
        add_command(job, "diff", "--no-ext-diff", "--submodule=diff", "HEAD", "--",
                    zist_git_submodule_relative(snapshot, (size_t)index), NULL);
        return job;
    }
    case ZIST_GIT_BLAME: {
        const Zist_GitFile *file = zist_git_find_file(git, text);
        if (!text || (file && file->kind == ZIST_GIT_UNTRACKED) || status->unborn) {
            *error = "Only committed files can be blamed";
            return NULL;
        }
        char *title = format("Blame %s", text);
        job = title ? new_job(request->action, root, "Loading blame", NULL) : NULL;
        if (!job) {
            free(title);
            return NULL;
        }
        job->view = true;
        job->title = title;
        add_command(job, "blame", "--date=short", "--", text, NULL);
        return job;
    }
    default:
        break;
    }
    *error = "This request is missing what it applies to";
    return NULL;
}

char *zist_git_clone_folder(const char *url)
{
    size_t length = strlen(url);
    while (length && (url[length - 1] == '/' || url[length - 1] == '\\')) --length;
    size_t start = length;
    while (start && !strchr("/\\:", url[start - 1])) --start;
    if (length - start > 4 && !memcmp(url + length - 4, ".git", 4)) length -= 4;
    char *name = malloc(length - start + 1);
    if (!name) return NULL;
    memcpy(name, url + start, length - start);
    name[length - start] = '\0';
    return name;
}

bool zist_git_request(Zist_Git *git, const Zist_GitRequest *request, const char **error)
{
    const char *ignored;
    if (!error) error = &ignored;
    *error = NULL;
    if (!git->project) {
        *error = "No project is open";
        return false;
    }
    if (git->job || git->queue || git->refreshing || git->refresh_wanted) {
        *error = "Git is busy. Wait for the current command or refresh, then try again.";
        return false;
    }
    Job *job = NULL;
    if (request->action == ZIST_GIT_INIT) {
        if (git->state != ZIST_GIT_STATE_NOT_REPOSITORY || git->trail_count) {
            *error = "This project is already in a Git repository";
            return false;
        }
        job = new_job(request->action, git->project, "Initializing repository", "Initialized an empty Git repository");
        if (job) add_command(job, "init", "-q", NULL);
    } else if (request->action == ZIST_GIT_CLONE) {
        if (!valid_location(request->text)) {
            *error = "Enter the URL or path of the repository to clone";
            return false;
        }
        bool here = !request->extra || !*request->extra;
        char *folder = here ? NULL : copy(request->extra);
        if (!here && (!folder || !valid_relative(folder) || strpbrk(folder, "/\\"))) {
            free(folder);
            *error = "Enter a folder name, without slashes, for the clone";
            return false;
        }
        job = new_job(request->action, git->project, "Cloning", "Cloned the repository");
        if (job) {
            job->network = job->writes = true;
            job->timeout = TRANSFER_TIMEOUT;
            job->reset_worktree = here;
            job->created = here ? NULL : join_path(git->project, folder);
            add_command(job, "clone", "--recurse-submodules", "--", request->text, here ? "." : folder, NULL);
        }
        free(folder);
    } else {
        if (git->state != ZIST_GIT_STATE_READY || !repository_root(git)) {
            *error = git->state == ZIST_GIT_STATE_LOADING ? "The repository is still loading" :
                     "Open a Git repository first";
            return false;
        }
        job = repository_job(git, request, error);
        if (!job) return false;
    }
    if (!job || !job->command_count) {
        free_job(job);
        *error = "Out of memory";
        return false;
    }
    Job **tail = &git->queue;
    while (*tail) tail = &(*tail)->next;
    *tail = job;
    notify(git);
    pump(git);
    return true;
}

/** Forget the selected repository's state and rediscover it, after the selection changed. */
static void reselect(Zist_Git *git)
{
    zist_git_process_abandon(git->process);
    git->process = NULL;
    git->refreshing = false;
    free_job(git->job);
    git->job = NULL;
    while (git->queue) {
        Job *job = git->queue;
        git->queue = job->next;
        free_job(job);
    }
    replace(&git->output_title, NULL);
    replace(&git->output_text, NULL);
    git->output = (Zist_GitOutput){0};
    if (git->callbacks.output_ready) git->callbacks.output_ready(git->callbacks.context);
    zist_git_snapshot_clear(&git->building);
    zist_git_snapshot_clear(&git->snapshot);
    zist_git_status_clear(&git->parent_status);
    free(git->working_submodules);
    git->working_submodules = NULL;
    replace(&git->problem, NULL);
    replace(&git->warning, NULL);
    replace(&git->message, NULL);
    git->state = ZIST_GIT_STATE_LOADING;
    git->fingerprint = 0;
    watch_path(git, 0, NULL);
    watch_path(git, 1, NULL);
    git->refresh_wanted = true;
    notify(git);
    pump(git);
}

/** Forget every opened submodule. */
static void clear_trail(Zist_Git *git)
{
    for (size_t i = 0; i < git->trail_count; ++i) {
        free(git->trail_dirs[i]);
        free(git->trail_names[i]);
    }
    free(git->trail_dirs);
    free(git->trail_names);
    git->trail_dirs = git->trail_names = NULL;
    git->trail_count = 0;
}

Zist_Git *zist_git_create(const Zist_GitCallbacks *callbacks)
{
    Zist_Git *git = calloc(1, sizeof(*git));
    if (!git) return NULL;
    if (callbacks) git->callbacks = *callbacks;
    git->state = ZIST_GIT_STATE_LOADING;
    return git;
}

void zist_git_destroy(Zist_Git *git)
{
    if (!git) return;
    zist_git_process_abandon(git->process);
    free_job(git->job);
    while (git->queue) {
        Job *job = git->queue;
        git->queue = job->next;
        free_job(job);
    }
    close_watch(git->watches[0]);
    close_watch(git->watches[1]);
    clear_trail(git);
    zist_git_snapshot_clear(&git->snapshot);
    zist_git_snapshot_clear(&git->building);
    zist_git_status_clear(&git->parent_status);
    free(git->working_submodules);
    free(git->project);
    free(git->problem);
    free(git->warning);
    free(git->message);
    free(git->output_title);
    free(git->output_text);
    free(git);
}

void zist_git_set_project(Zist_Git *git, const char *root)
{
    if (!root) return;
    if (git->project && !strcmp(git->project, root) && !git->trail_count) {
        zist_git_refresh(git);
        return;
    }
    char *project = copy(root);
    if (!project) return;
    replace(&git->project, project);
    clear_trail(git);
    reselect(git);
}

void zist_git_refresh(Zist_Git *git)
{
    if (git->refreshing) {
        /* Restart so the new snapshot includes whatever prompted this refresh. */
        zist_git_process_abandon(git->process);
        git->process = NULL;
        git->refreshing = false;
    }
    git->refresh_wanted = true;
    pump(git);
}

bool zist_git_tick(Zist_Git *git, bool visible)
{
    uint64_t now = uv_hrtime();
    if (visible && !git->process && !git->job && !git->queue && !git->refresh_wanted && git->project) {
        bool settled = git->stale && now >= git->due;
        bool periodic = now - git->last_refresh >= refresh_interval && git->state != ZIST_GIT_STATE_MISSING;
        if (settled || periodic) {
            git->refresh_wanted = true;
            pump(git);
        }
    }
    return git->process || git->job || git->queue || git->refresh_wanted;
}

bool zist_git_enter_submodule(Zist_Git *git, const char *path)
{
    int index = find_submodule(git, path);
    if (index < 0 || git->snapshot.submodules[index].state == ZIST_GIT_SUBMODULE_UNINITIALIZED) return false;
    char *directory = join_path(git->snapshot.location.root, path);
    char *name = copy(path);
    char **dirs = realloc(git->trail_dirs, (git->trail_count + 1) * sizeof(*dirs));
    if (dirs) git->trail_dirs = dirs;
    char **names = dirs ? realloc(git->trail_names, (git->trail_count + 1) * sizeof(*names)) : NULL;
    if (names) git->trail_names = names;
    if (!directory || !name || !dirs || !names) {
        free(directory);
        free(name);
        return false;
    }
    git->trail_dirs[git->trail_count] = directory;
    git->trail_names[git->trail_count++] = name;
    reselect(git);
    return true;
}

void zist_git_leave_submodule(Zist_Git *git)
{
    if (!git->trail_count) return;
    --git->trail_count;
    free(git->trail_dirs[git->trail_count]);
    free(git->trail_names[git->trail_count]);
    reselect(git);
}

void zist_git_cancel(Zist_Git *git)
{
    if (git->job && git->process) zist_git_process_cancel(git->process);
}

Zist_GitState zist_git_state(const Zist_Git *git)
{
    return git->state;
}

const char *zist_git_problem(const Zist_Git *git)
{
    return git->problem;
}

const Zist_GitSnapshot *zist_git_snapshot(const Zist_Git *git)
{
    return &git->snapshot;
}

const char *zist_git_project(const Zist_Git *git)
{
    return git->project;
}

const char *const *zist_git_trail(const Zist_Git *git, size_t *count)
{
    *count = git->trail_count;
    return (const char *const *)git->trail_names;
}

const char *zist_git_activity(const Zist_Git *git, bool *cancellable)
{
    const Job *job = git->job ? git->job : git->queue;
    if (cancellable) *cancellable = git->job && git->job->network && git->process;
    return job ? job->label : NULL;
}

const char *zist_git_message(const Zist_Git *git, bool *error)
{
    if (error) *error = git->message_error;
    return git->message;
}

void zist_git_dismiss(Zist_Git *git)
{
    if (!git->message) return;
    replace(&git->message, NULL);
    notify(git);
}

const Zist_GitOutput *zist_git_output(const Zist_Git *git)
{
    return &git->output;
}

bool zist_git_idle(const Zist_Git *git)
{
    return !git->process && !git->job && !git->queue && !git->refresh_wanted && !git->refreshing;
}
