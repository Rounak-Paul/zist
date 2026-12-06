#pragma once

#include <stdbool.h>

typedef struct Zist_CliProcess Zist_CliProcess;

/** Start a CLI with argv and working directory; dispatch complete stdout lines and an end event. */
Zist_CliProcess *zist_cli_start(const char *file, char **argv, const char *directory,
                               void (*line)(const char *, void *), void (*ended)(int, void *),
                               void *context);

/** Queue a UTF-8 JSON record and newline for the child's stdin. */
bool zist_cli_write(Zist_CliProcess *process, const char *record);

/** Close stdin for a CLI invoked with complete arguments. */
void zist_cli_close_input(Zist_CliProcess *process);

/** Disarm the CLI startup watchdog after the first successful handshake. */
void zist_cli_ready(Zist_CliProcess *process);

/** Stop the child and suppress callbacks if detached is true. */
void zist_cli_stop(Zist_CliProcess *process, bool detached);

/** Dispatch pending subprocess callbacks, without waiting. */
bool zist_cli_poll(void);

/** Wait for stopped subprocesses and release transport resources. */
void zist_cli_shutdown(void);
