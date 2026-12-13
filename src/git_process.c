#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "git_process.h"

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <uv.h>

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef _WIN32
#define MODE_TYPE _S_IFMT
#define MODE_DIRECTORY _S_IFDIR
#else
#define MODE_TYPE S_IFMT
#define MODE_DIRECTORY S_IFDIR
#endif

enum { ERROR_LIMIT = 256 * 1024 };

typedef struct {
    char *data;
    size_t length, capacity, limit;
} Capture;

struct Zist_GitProcess {
    uv_process_t child;
    uv_pipe_t out, err;
    uv_timer_t timer;
    unsigned handles;
    bool running, out_done, err_done, reported, stopping, cancelled, timed_out, truncated, has_timer;
    int status;
    Capture stdout_capture, stderr_capture;
    Zist_GitDoneFn done;
    void *context;
    char chunk[16384];
#ifdef _WIN32
    HANDLE job;
#endif
};

/* Global options that keep output machine-readable regardless of the user's configuration. */
static const char *const fixed_arguments[] = {
    "git", "--no-pager", "-c", "color.ui=never", "-c", "core.quotepath=off", "-c", "advice.detachedHead=false",
};
#define FIXED_COUNT (sizeof(fixed_arguments) / sizeof(fixed_arguments[0]))

/* Variables that would point Git at another repository, or make it wait for a terminal. */
static const char *const removed_variables[] = {
    "GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_PREFIX", "GIT_COMMON_DIR", "GIT_OBJECT_DIRECTORY",
    "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_NAMESPACE", "GIT_TERMINAL_PROMPT", "GIT_PAGER", "PAGER",
    "GIT_EDITOR", "GIT_SEQUENCE_EDITOR", "LC_ALL", "LANGUAGE",
};
static const char *const added_variables[] = {
    "GIT_TERMINAL_PROMPT=0", "GIT_EDITOR=:", "GIT_SEQUENCE_EDITOR=:", "GIT_PAGER=cat", "LC_ALL=C", "LANGUAGE=C",
    "GIT_OPTIONAL_LOCKS=0",
};
#define REMOVED_COUNT (sizeof(removed_variables) / sizeof(removed_variables[0]))
#define ADDED_COUNT (sizeof(added_variables) / sizeof(added_variables[0]))

/** Compare environment names, ignoring case on Windows where the environment does too. */
static bool same_name(const char *a, const char *b)
{
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    return strcmp(a, b) == 0;
#endif
}

/** Free a NULL-terminated array of owned strings. */
static void free_strings(char **strings)
{
    if (!strings) return;
    for (size_t i = 0; strings[i]; ++i) free(strings[i]);
    free(strings);
}

/** Build the child's environment: the parent's, without repository overrides, plus non-interactive settings. */
static char **child_environment(void)
{
    uv_env_item_t *items = NULL;
    int count = 0;
    if (uv_os_environ(&items, &count)) return NULL;
    char **environment = calloc((size_t)count + ADDED_COUNT + 1, sizeof(*environment));
    size_t used = 0;
    bool failed = !environment;
    for (int i = 0; !failed && i < count; ++i) {
        bool removed = false;
        for (size_t j = 0; j < REMOVED_COUNT && !removed; ++j) removed = same_name(items[i].name, removed_variables[j]);
        if (removed || !items[i].name[0]) continue;
        size_t name = strlen(items[i].name), value = strlen(items[i].value);
        char *entry = malloc(name + value + 2);
        if (!entry) {
            failed = true;
            break;
        }
        memcpy(entry, items[i].name, name);
        entry[name] = '=';
        memcpy(entry + name + 1, items[i].value, value + 1);
        environment[used++] = entry;
    }
    for (size_t i = 0; !failed && i < ADDED_COUNT; ++i) {
        size_t size = strlen(added_variables[i]) + 1;
        char *entry = malloc(size);
        if (!entry) {
            failed = true;
            break;
        }
        memcpy(entry, added_variables[i], size);
        environment[used++] = entry;
    }
    uv_os_free_environ(items, count);
    if (failed) {
        free_strings(environment);
        return NULL;
    }
    return environment;
}

/** Free the process once libuv has closed every handle. */
static void handle_closed(uv_handle_t *handle)
{
    Zist_GitProcess *process = handle->data;
    if (--process->handles) return;
    free(process->stdout_capture.data);
    free(process->stderr_capture.data);
    free(process);
}

/** Close a handle once. */
static void close_handle(uv_handle_t *handle)
{
    if (!uv_is_closing(handle)) uv_close(handle, handle_closed);
}

/** Report the result once the child has exited and both streams are finished. */
static void maybe_report(Zist_GitProcess *process)
{
    if (process->reported || process->running || !process->out_done || !process->err_done) return;
    process->reported = true;
    if (process->has_timer) close_handle((uv_handle_t *)&process->timer);
    Zist_GitDoneFn done = process->done;
    process->done = NULL;
    if (!done) return;
    static char empty[1];
    Zist_GitResult result = {
        .status = process->status, .timed_out = process->timed_out, .cancelled = process->cancelled,
        .truncated = process->truncated,
        .out = process->stdout_capture.data ? process->stdout_capture.data : empty,
        .err = process->stderr_capture.data ? process->stderr_capture.data : empty,
        .out_length = process->stdout_capture.length, .err_length = process->stderr_capture.length,
    };
    done(&result, process->context);
}

/** Kill the command and its children and stop reading; the result is reported once the child exits. */
static void stop(Zist_GitProcess *process)
{
    if (process->stopping) return;
    process->stopping = true;
    if (process->running) {
#ifdef _WIN32
        if (process->job) TerminateJobObject(process->job, 1);
        else uv_process_kill(&process->child, SIGTERM);
#else
        if (uv_kill(-process->child.pid, SIGKILL)) uv_process_kill(&process->child, SIGKILL);
#endif
    }
    /* A grandchild such as ssh may keep the pipes open; stop waiting for them. */
    process->out_done = process->err_done = true;
    close_handle((uv_handle_t *)&process->out);
    close_handle((uv_handle_t *)&process->err);
    maybe_report(process);
}

/** Record the exit status and release the child handle. */
static void child_exited(uv_process_t *child, int64_t status, int signal)
{
    Zist_GitProcess *process = child->data;
    process->running = false;
    process->status = signal ? 128 + signal : (int)status;
#ifdef _WIN32
    if (process->job) CloseHandle(process->job);
    process->job = NULL;
#endif
    close_handle((uv_handle_t *)child);
    maybe_report(process);
}

/** Stop a command that has run past its deadline. */
static void timer_fired(uv_timer_t *timer)
{
    Zist_GitProcess *process = timer->data;
    process->timed_out = true;
    stop(process);
}

/** Hand libuv the shared read buffer. */
static void allocate(uv_handle_t *handle, size_t suggested, uv_buf_t *buffer)
{
    (void)suggested;
    Zist_GitProcess *process = handle->data;
    *buffer = uv_buf_init(process->chunk, sizeof(process->chunk));
}

/** Append bytes to a capture, keeping it NUL-terminated. Returns false when the limit is exceeded. */
static bool capture(Capture *target, const char *data, size_t length)
{
    if (length > target->limit - target->length) return false;
    size_t needed = target->length + length + 1;
    if (needed > target->capacity) {
        size_t capacity = target->capacity ? target->capacity * 2 : 4096;
        while (capacity < needed) capacity *= 2;
        char *grown = realloc(target->data, capacity);
        if (!grown) return false;
        target->data = grown;
        target->capacity = capacity;
    }
    memcpy(target->data + target->length, data, length);
    target->length += length;
    target->data[target->length] = '\0';
    return true;
}

/** Capture one stream's data and notice its end. */
static void stream_read(uv_stream_t *stream, ssize_t count, const uv_buf_t *buffer)
{
    Zist_GitProcess *process = stream->data;
    bool is_out = stream == (uv_stream_t *)&process->out;
    if (count < 0) {
        if (is_out) process->out_done = true;
        else process->err_done = true;
        close_handle((uv_handle_t *)stream);
        maybe_report(process);
        return;
    }
    if (!count || process->stopping) return;
    Capture *target = is_out ? &process->stdout_capture : &process->stderr_capture;
    if (!capture(target, buffer->base, (size_t)count)) {
        if (is_out) {
            process->truncated = true;
            stop(process);
        } else {
            /* Keep the start of an overlong error message and drop the rest. */
            size_t room = target->limit > target->length ? target->limit - target->length : 0;
            if (room) capture(target, buffer->base, room < (size_t)count ? room : (size_t)count);
        }
    }
}

/** Report whether directory exists and is a folder. */
static bool is_directory(const char *directory)
{
    uv_fs_t request;
    int status = uv_fs_stat(NULL, &request, directory, NULL);
    bool folder = status == 0 && (request.statbuf.st_mode & MODE_TYPE) == MODE_DIRECTORY;
    uv_fs_req_cleanup(&request);
    return folder;
}

Zist_GitProcess *zist_git_spawn(const char *directory, const char *const *argv, uint32_t timeout_ms, size_t limit,
                                Zist_GitDoneFn done, void *context, const char **error)
{
    const char *ignored;
    if (!error) error = &ignored;
    *error = "Could not start Git";
    if (!directory || !argv || !is_directory(directory)) {
        *error = "The repository folder no longer exists";
        return NULL;
    }
    size_t count = 0;
    while (argv[count]) ++count;
    const char **arguments = calloc(FIXED_COUNT + count + 1, sizeof(*arguments));
    char **environment = child_environment();
    Zist_GitProcess *process = calloc(1, sizeof(*process));
    uv_loop_t *loop = uv_default_loop();
    if (!arguments || !environment || !process || !loop) {
        free(arguments);
        free_strings(environment);
        free(process);
        return NULL;
    }
    memcpy(arguments, fixed_arguments, sizeof(fixed_arguments));
    memcpy(arguments + FIXED_COUNT, argv, count * sizeof(*argv));
    process->done = done;
    process->context = context;
    process->stdout_capture.limit = limit;
    process->stderr_capture.limit = ERROR_LIMIT;
    process->child.data = process->out.data = process->err.data = process->timer.data = process;

    uv_pipe_init(loop, &process->out, 0);
    uv_pipe_init(loop, &process->err, 0);
    process->handles = 2;
    uv_stdio_container_t io[] = {
        {.flags = UV_IGNORE},
        {.flags = UV_CREATE_PIPE | UV_WRITABLE_PIPE, .data.stream = (uv_stream_t *)&process->out},
        {.flags = UV_CREATE_PIPE | UV_WRITABLE_PIPE, .data.stream = (uv_stream_t *)&process->err},
    };
    uv_process_options_t options = {
        .file = "git", .args = (char **)arguments, .env = environment, .cwd = directory,
        .exit_cb = child_exited, .stdio_count = 3, .stdio = io,
#ifdef _WIN32
        .flags = UV_PROCESS_WINDOWS_HIDE,
#else
        /* A new session has no controlling terminal, so ssh and credential helpers cannot wait on a prompt. */
        .flags = UV_PROCESS_DETACHED,
#endif
    };
    int status = uv_spawn(loop, &process->child, &options);
    ++process->handles;
    free(arguments);
    free_strings(environment);
    if (status) {
        *error = status == UV_ENOENT ? "Git was not found. Install Git and make sure it is on your PATH." :
                 "Could not start Git";
        process->done = NULL;
        process->reported = true;
        close_handle((uv_handle_t *)&process->child);
        close_handle((uv_handle_t *)&process->out);
        close_handle((uv_handle_t *)&process->err);
        return NULL;
    }
    process->running = true;
#ifdef _WIN32
    process->job = CreateJobObjectW(NULL, NULL);
    if (process->job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(process->job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
            !AssignProcessToJobObject(process->job, process->child.process_handle)) {
            CloseHandle(process->job);
            process->job = NULL;
        }
    }
#endif
    if (timeout_ms && uv_timer_init(loop, &process->timer) == 0) {
        process->has_timer = true;
        ++process->handles;
        uv_timer_start(&process->timer, timer_fired, timeout_ms, 0);
    }
    if (uv_read_start((uv_stream_t *)&process->out, allocate, stream_read) ||
        uv_read_start((uv_stream_t *)&process->err, allocate, stream_read)) {
        process->done = NULL;
        stop(process);
        return NULL;
    }
    return process;
}

void zist_git_process_cancel(Zist_GitProcess *process)
{
    if (!process || process->reported) return;
    process->cancelled = true;
    stop(process);
}

void zist_git_process_abandon(Zist_GitProcess *process)
{
    if (!process || process->reported) return;
    process->done = NULL;
    stop(process);
}
