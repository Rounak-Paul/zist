#pragma once

#include <stdbool.h>

/** The plan limits on Cursor CLI's usage screen. */
typedef struct {
    double included, automatic, api;  /* Percentages used; NaN when not shown. */
    char resets[32];                  /* The day the limits reset, such as "Dec 23". Empty when not shown. */
    char on_demand[96];               /* Spending beyond the plan and its limit. Empty when not shown. */
} Zist_CursorUsage;

typedef struct Zist_CursorUsageReader Zist_CursorUsageReader;

/**
 * Read the plan limits from the CLI's interactive screen, the only place that has them. No prompt is sent.
 * config Configuration folder to run with and in; its stored chats are removed.
 * data Cache folder to run with.
 * done Called once from polling with the limits, or NULL if they could not be read. The reader is gone by then.
 * Returns NULL if the CLI could not be started.
 */
Zist_CursorUsageReader *zist_cursor_usage_read(const char *executable, const char *config, const char *data,
                                              void (*done)(const Zist_CursorUsage *, void *), void *context);

/** Stop reading without calling done; NULL is ignored. */
void zist_cursor_usage_cancel(Zist_CursorUsageReader *reader);

/** Read the limits off a drawn usage screen, control sequences included. Returns false if it shows none. */
bool zist_cursor_usage_parse(const char *screen, Zist_CursorUsage *usage);
