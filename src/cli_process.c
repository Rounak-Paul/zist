#ifndef _WIN32
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "cli_process.h"

#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

enum { MAX_RECORD = 8 * 1024 * 1024 };

struct Zist_CliProcess {
    uv_process_t child;
    uv_pipe_t input, output;
    uv_timer_t startup;
    unsigned handles;
    bool running, eof, stopping, has_timer;
    bool terminal;  /* Output is dispatched as it arrives, not as lines. */
    int status;
    char chunk[8192];
    char *record;
    size_t length, capacity;
    void (*line)(const char *, void *);
    void (*ended)(int, void *);
    void *context;
#ifdef _WIN32
    HANDLE job;
#endif
};

/** Release a closed handle and free its process once all handles are gone. */
static void handle_closed(uv_handle_t *handle)
{
    Zist_CliProcess *process = handle->data;
    if (--process->handles == 0) {
        free(process->record);
        free(process);
    }
}

/** Close a handle once and retain the process until libuv finishes. */
static void close_handle(uv_handle_t *handle)
{
    if (!uv_is_closing(handle)) uv_close(handle, handle_closed);
}

/** Report exit after stdout is drained, including a final unterminated record. */
static void report_exit(Zist_CliProcess *process)
{
    if (process->running || !process->eof || !process->ended) return;
    if (process->length && process->line) process->line(process->record, process->context);
    if (process->ended) {
        void (*ended)(int, void *) = process->ended;
        process->ended = NULL;
        ended(process->status, process->context);
    }
}

/** Release child-owned resources after process exit; stdout is drained separately. */
static void child_exited(uv_process_t *child, int64_t status, int signal)
{
    Zist_CliProcess *process = child->data;
    process->running = false;
    if (!process->status) process->status = signal ? -signal : (int)status;
    zist_cli_ready(process);
#ifdef _WIN32
    if (process->job) CloseHandle(process->job);
    process->job = NULL;
#endif
    close_handle((uv_handle_t *)&process->input);
    close_handle((uv_handle_t *)child);
    report_exit(process);
}

void zist_cli_ready(Zist_CliProcess *process)
{
    if (process && process->has_timer) close_handle((uv_handle_t *)&process->startup);
}

/** Stop a CLI that never answers its startup handshake. */
static void startup_expired(uv_timer_t *timer)
{
    Zist_CliProcess *process = timer->data;
    process->status = UV_ETIMEDOUT;
    zist_cli_stop(process, false);
}

/** Supply a reusable read buffer for the child stdout stream. */
static void allocate_chunk(uv_handle_t *handle, size_t suggested, uv_buf_t *buffer)
{
    (void)suggested;
    Zist_CliProcess *process = handle->data;
    *buffer = uv_buf_init(process->chunk, sizeof(process->chunk));
}

/** Append one record fragment and keep it NUL-terminated for the JSON parser. */
static bool append_record(Zist_CliProcess *process, const char *data, size_t amount)
{
    if (amount > MAX_RECORD - process->length) return false;
    size_t needed = process->length + amount + 1;
    if (needed > process->capacity) {
        size_t capacity = process->capacity ? process->capacity * 2 : 256;
        if (capacity < needed) capacity = needed;
        char *record = realloc(process->record, capacity);
        if (!record) return false;
        process->record = record;
        process->capacity = capacity;
    }
    memcpy(process->record + process->length, data, amount);
    process->length += amount;
    process->record[process->length] = '\0';
    return true;
}

/** Dispatch output, framed into lines unless it comes from a terminal, and handle pipe closure. */
static void output_read(uv_stream_t *stream, ssize_t count, const uv_buf_t *buffer)
{
    Zist_CliProcess *process = stream->data;
    if (count < 0) {
        process->eof = true;
        if (count != UV_EOF) process->status = (int)count;
        close_handle((uv_handle_t *)stream);
        report_exit(process);
        return;
    }
    size_t offset = 0;
    while (offset < (size_t)count && !process->stopping) {
        const char *start = buffer->base + offset;
        const char *newline = process->terminal ? buffer->base + count :
                              memchr(start, '\n', (size_t)count - offset);
        size_t length = newline ? (size_t)(newline - start) : (size_t)count - offset;
        if (!append_record(process, start, length)) {
            process->status = UV_ENOBUFS;
            zist_cli_stop(process, false);
            return;
        }
        if (!newline) return;
        if (process->length && process->line) process->line(process->record, process->context);
        process->length = 0;
        offset += length + 1;
    }
}

#ifdef _WIN32
/** Build a fixed cmd invocation for npm batch shims; request content always travels over stdin. */
static char *batch_invocation(const char *file, char **argv)
{
    if (strpbrk(file, "\"%\r\n")) return NULL;
    static const char prefix[] = "/d /v:off /s /c \"\"";
    size_t size = sizeof(prefix) + strlen(file) + 2;
    for (size_t i = 1; argv[i]; ++i) {
        if (strpbrk(argv[i], "\"%&|<>^() \t\r\n")) return NULL;
        size += argv[i][0] ? strlen(argv[i]) + 1 : 3;
    }
    char *command = malloc(size);
    if (!command) return NULL;
    strcpy(command, prefix);
    strcat(command, file);
    strcat(command, "\"");
    for (size_t i = 1; argv[i]; ++i) {
        strcat(command, " ");
        strcat(command, argv[i][0] ? argv[i] : "\"\"");
    }
    strcat(command, "\"");
    return command;
}
#endif

/** Report whether two environment variable names match; Windows ignores their case. */
static bool same_variable(const char *a, const char *b)
{
#ifdef _WIN32
    return _stricmp(a, b) == 0;
#else
    return strcmp(a, b) == 0;
#endif
}

/** Release an environment built by merge_environment; NULL is ignored. */
static void free_environment(char **environment)
{
    for (char **entry = environment; entry && *entry; ++entry) free(*entry);
    free(environment);
}

/** Append an owned NAME=value entry at the end of an environment. */
static bool add_variable(char **environment, size_t *count, const char *name, const char *value)
{
    size_t name_length = strlen(name), value_size = strlen(value) + 1;
    char *entry = malloc(name_length + 1 + value_size);
    if (!entry) return false;
    memcpy(entry, name, name_length);
    entry[name_length] = '=';
    memcpy(entry + name_length + 1, value, value_size);
    environment[(*count)++] = entry;
    return true;
}

/** Copy Zist's environment with variables replacing or extending it, or NULL on failure. */
static char **merge_environment(const Zist_CliVariable *variables)
{
    uv_env_item_t *items;
    int item_count;
    if (uv_os_environ(&items, &item_count)) return NULL;
    size_t added = 0, count = 0;
    while (variables[added].name) ++added;
    char **environment = calloc((size_t)item_count + added + 1, sizeof(*environment));
    bool complete = environment != NULL;
    for (int i = 0; complete && i < item_count; ++i) {
        bool replaced = false;
        for (size_t j = 0; j < added && !replaced; ++j) replaced = same_variable(items[i].name, variables[j].name);
        if (!replaced) complete = add_variable(environment, &count, items[i].name, items[i].value);
    }
    for (size_t i = 0; complete && i < added; ++i) {
        complete = add_variable(environment, &count, variables[i].name, variables[i].value);
    }
    uv_os_free_environ(items, item_count);
    if (complete) return environment;
    free_environment(environment);
    return NULL;
}

/** Allocate a process with its two stream handles, or NULL on failure. */
static Zist_CliProcess *create_process(void (*output)(const char *, void *), void (*ended)(int, void *), void *context)
{
    uv_loop_t *loop = uv_default_loop();
    Zist_CliProcess *process = loop ? calloc(1, sizeof(*process)) : NULL;
    if (!process) return NULL;
    process->line = output;
    process->ended = ended;
    process->context = context;
    process->child.data = process;
    if (uv_pipe_init(loop, &process->input, 0)) {
        free(process);
        return NULL;
    }
    process->handles = 1;
    process->input.data = process;
    if (uv_pipe_init(loop, &process->output, 0)) {
        close_handle((uv_handle_t *)&process->input);
        return NULL;
    }
    ++process->handles;
    process->output.data = process;
    return process;
}

/** Run the CLI on a created process with the three given stdio slots. On failure the process is released. */
static Zist_CliProcess *spawn_process(Zist_CliProcess *process, const char *file, char **argv, const char *directory,
                                      const Zist_CliVariable *variables, uv_stdio_container_t *io)
{
    uv_loop_t *loop = uv_default_loop();
    char **environment = variables ? merge_environment(variables) : NULL;
    if (variables && !environment) {
        close_handle((uv_handle_t *)&process->input);
        close_handle((uv_handle_t *)&process->output);
        return NULL;
    }
    uv_process_options_t options = {
        .file = file, .args = argv, .env = environment, .cwd = directory, .exit_cb = child_exited,
        .stdio_count = 3, .stdio = io,
#ifdef _WIN32
        .flags = UV_PROCESS_WINDOWS_HIDE,
#else
        .flags = UV_PROCESS_DETACHED,
#endif
    };

#ifdef _WIN32
    char *command = NULL;
    char system[MAX_PATH * 4];
    wchar_t system_w[MAX_PATH];
    char *batch_argv[] = {"cmd.exe", NULL, NULL};
    const char *extension = strrchr(file, '.');
    if (extension && (!_stricmp(extension, ".cmd") || !_stricmp(extension, ".bat"))) {
        UINT length = GetSystemDirectoryW(system_w, MAX_PATH);
        if (length && length < MAX_PATH - 8) {
            memcpy(system_w + length, L"\\cmd.exe", sizeof(L"\\cmd.exe"));
            if (WideCharToMultiByte(CP_UTF8, 0, system_w, -1, system, sizeof(system), NULL, NULL)) {
                command = batch_invocation(file, argv);
            }
        }
        if (!command) {
            free_environment(environment);
            close_handle((uv_handle_t *)&process->input);
            close_handle((uv_handle_t *)&process->output);
            return NULL;
        }
        batch_argv[1] = command;
        options.file = system;
        options.args = batch_argv;
        options.flags |= UV_PROCESS_WINDOWS_VERBATIM_ARGUMENTS;
    }
#endif
    int status = uv_spawn(loop, &process->child, &options);
    free_environment(environment);
#ifdef _WIN32
    free(command);
#endif
    ++process->handles;
    if (status) {
        close_handle((uv_handle_t *)&process->child);
        close_handle((uv_handle_t *)&process->input);
        close_handle((uv_handle_t *)&process->output);
        return NULL;
    }
    process->running = true;
    if (uv_timer_init(loop, &process->startup) == 0) {
        process->has_timer = true;
        process->startup.data = process;
        ++process->handles;
        if (uv_timer_start(&process->startup, startup_expired, 45000, 0)) zist_cli_ready(process);
    }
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
    if (uv_read_start((uv_stream_t *)&process->output, allocate_chunk, output_read)) {
        zist_cli_stop(process, true);
        return NULL;
    }
    return process;
}

Zist_CliProcess *zist_cli_start(const char *file, char **argv, const char *directory,
                               const Zist_CliVariable *variables,
                               void (*line)(const char *, void *), void (*ended)(int, void *),
                               void *context)
{
    Zist_CliProcess *process = create_process(line, ended, context);
    if (!process) return NULL;
    uv_stdio_container_t io[] = {
        {.flags = UV_CREATE_PIPE | UV_READABLE_PIPE, .data.stream = (uv_stream_t *)&process->input},
        {.flags = UV_CREATE_PIPE | UV_WRITABLE_PIPE, .data.stream = (uv_stream_t *)&process->output},
        {.flags = UV_IGNORE},
    };
    return spawn_process(process, file, argv, directory, variables, io);
}

#ifdef _WIN32
Zist_CliProcess *zist_cli_start_terminal(const char *file, char **argv, const char *directory,
                                        const Zist_CliVariable *variables, unsigned short columns, unsigned short rows,
                                        void (*output)(const char *, void *), void (*ended)(int, void *),
                                        void *context)
{
    (void)file, (void)argv, (void)directory, (void)variables, (void)columns, (void)rows;
    (void)output, (void)ended, (void)context;
    return NULL;
}
#else
/** Open a pseudoterminal pair of the given size. On failure neither end stays open. */
static bool open_terminal(int *controller, int *terminal, unsigned short columns, unsigned short rows)
{
    *terminal = -1;
    *controller = posix_openpt(O_RDWR | O_NOCTTY);
    if (*controller < 0) return false;
    struct winsize size = {.ws_col = columns, .ws_row = rows};
    if (fcntl(*controller, F_SETFD, FD_CLOEXEC) == 0 && grantpt(*controller) == 0 && unlockpt(*controller) == 0) {
        const char *name = ptsname(*controller);
        if (name) *terminal = open(name, O_RDWR | O_NOCTTY | O_CLOEXEC);
    }
    if (*terminal >= 0 && ioctl(*terminal, TIOCSWINSZ, &size) == 0) return true;
    if (*terminal >= 0) close(*terminal);
    close(*controller);
    return false;
}

/** Give a stream handle ownership of a descriptor, closing the descriptor if it cannot take it. */
static bool adopt_descriptor(uv_pipe_t *stream, int descriptor)
{
    if (descriptor < 0) return false;
    if (uv_pipe_open(stream, descriptor) == 0) return true;
    close(descriptor);
    return false;
}

Zist_CliProcess *zist_cli_start_terminal(const char *file, char **argv, const char *directory,
                                        const Zist_CliVariable *variables, unsigned short columns, unsigned short rows,
                                        void (*output)(const char *, void *), void (*ended)(int, void *),
                                        void *context)
{
    int controller, terminal;
    if (!open_terminal(&controller, &terminal, columns, rows)) return NULL;
    Zist_CliProcess *process = create_process(output, ended, context);
    if (!process) {
        close(controller);
        close(terminal);
        return NULL;
    }
    process->terminal = true;
    int writer = fcntl(controller, F_DUPFD_CLOEXEC, 0);
    bool reading = adopt_descriptor(&process->output, controller);
    bool writing = adopt_descriptor(&process->input, writer);
    if (reading && writing) {
        uv_stdio_container_t io[] = {
            {.flags = UV_INHERIT_FD, .data.fd = terminal},
            {.flags = UV_INHERIT_FD, .data.fd = terminal},
            {.flags = UV_INHERIT_FD, .data.fd = terminal},
        };
        process = spawn_process(process, file, argv, directory, variables, io);
    } else {
        close_handle((uv_handle_t *)&process->input);
        close_handle((uv_handle_t *)&process->output);
        process = NULL;
    }
    close(terminal);
    return process;
}
#endif

/** Free a write request and report fatal input errors by stopping the process. */
static void write_done(uv_write_t *request, int status)
{
    Zist_CliProcess *process = request->handle->data;
    free(request);
    if (status && !process->stopping) {
        process->status = status;
        zist_cli_stop(process, false);
    }
}

/** Queue text for the child, followed by an optional end. */
static bool write_text(Zist_CliProcess *process, const char *text, const char *end)
{
    if (!process || process->stopping || !process->running || uv_is_closing((uv_handle_t *)&process->input)) {
        return false;
    }
    size_t length = strlen(text), end_length = strlen(end);
    if (length >= MAX_RECORD) return false;
    uv_write_t *request = malloc(sizeof(*request) + length + end_length);
    if (!request) return false;
    char *bytes = (char *)(request + 1);
    memcpy(bytes, text, length);
    memcpy(bytes + length, end, end_length);
    uv_buf_t buffer = uv_buf_init(bytes, (unsigned int)(length + end_length));
    if (uv_write(request, (uv_stream_t *)&process->input, &buffer, 1, write_done) == 0) return true;
    free(request);
    return false;
}

bool zist_cli_write(Zist_CliProcess *process, const char *record)
{
    return write_text(process, record, "\n");
}

bool zist_cli_type(Zist_CliProcess *process, const char *keys)
{
    return write_text(process, keys, "");
}

void zist_cli_close_input(Zist_CliProcess *process)
{
    if (process) close_handle((uv_handle_t *)&process->input);
}

void zist_cli_stop(Zist_CliProcess *process, bool detached)
{
    if (!process) return;
    if (detached) {
        process->line = NULL;
        process->ended = NULL;
    }
    if (process->stopping) return;
    process->stopping = true;
    process->eof = true;
    process->length = 0;
    zist_cli_ready(process);
    close_handle((uv_handle_t *)&process->input);
    close_handle((uv_handle_t *)&process->output);
    if (process->running) {
#ifdef _WIN32
        if (process->job) TerminateJobObject(process->job, 1);
        else uv_process_kill(&process->child, SIGTERM);
#else
        if (uv_kill(-process->child.pid, SIGKILL)) uv_process_kill(&process->child, SIGKILL);
#endif
    }
    report_exit(process);
}

bool zist_cli_poll(void)
{
    return uv_run(uv_default_loop(), UV_RUN_NOWAIT) != 0;
}

void zist_cli_shutdown(void)
{
    uv_loop_t *loop = uv_default_loop();
    uv_run(loop, UV_RUN_DEFAULT);
    uv_loop_close(loop);
}
