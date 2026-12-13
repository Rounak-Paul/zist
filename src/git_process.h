#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Asynchronous Git commands on the libuv default loop. Each command runs `git` with an argument array in an
 * explicit working directory, without a terminal or credential prompts, and captures stdout and stderr
 * separately up to a byte limit. A timeout or cancellation kills the command and its children.
 */
typedef struct Zist_GitProcess Zist_GitProcess;

/** The outcome of one command. Output is borrowed for the duration of the callback and NUL-terminated. */
typedef struct {
    int status;                /* Exit status; 128 + signal when killed by a signal. */
    bool timed_out, cancelled, truncated;
    const char *out, *err;
    size_t out_length, err_length;
} Zist_GitResult;

typedef void (*Zist_GitDoneFn)(const Zist_GitResult *result, void *context);

/**
 * Start `git argv...` in directory.
 * @param argv     Arguments after "git", NULL-terminated; copied.
 * @param limit    Byte limit for stdout; a command that exceeds it is stopped and reported as truncated.
 * @param error    Receives a message when the command cannot start (Git missing, folder gone); may be NULL.
 * @return The running command, or NULL when it could not start; done is then never called.
 */
Zist_GitProcess *zist_git_spawn(const char *directory, const char *const *argv, uint32_t timeout_ms, size_t limit,
                                Zist_GitDoneFn done, void *context, const char **error);

/** Kill a running command. Its done callback still runs, with cancelled set. */
void zist_git_process_cancel(Zist_GitProcess *process);

/** Kill a running command and never call its done callback. */
void zist_git_process_abandon(Zist_GitProcess *process);
