#pragma once

#include <stdbool.h>

typedef struct Zist_CliProcess Zist_CliProcess;

/** An environment variable set for a CLI on top of Zist's own environment. */
typedef struct {
    const char *name;
    const char *value;
} Zist_CliVariable;

/**
 * Start a CLI with argv and working directory; dispatch complete stdout lines and an end event.
 * variables Added to the inherited environment, ending with a NULL name; NULL adds none.
 */
Zist_CliProcess *zist_cli_start(const char *file, char **argv, const char *directory,
                               const Zist_CliVariable *variables,
                               void (*line)(const char *, void *), void (*ended)(int, void *),
                               void *context);

/**
 * Start a CLI in a hidden terminal of the given size, for what it offers only on its interactive screen.
 * output Receives everything the CLI draws, control sequences included, as it arrives.
 * Returns NULL on failure, and always on Windows.
 */
Zist_CliProcess *zist_cli_start_terminal(const char *file, char **argv, const char *directory,
                                        const Zist_CliVariable *variables, unsigned short columns, unsigned short rows,
                                        void (*output)(const char *, void *), void (*ended)(int, void *),
                                        void *context);

/** Queue key presses for a CLI running in a terminal. */
bool zist_cli_type(Zist_CliProcess *process, const char *keys);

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
