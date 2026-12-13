#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct Zist_UnsavedWatch Zist_UnsavedWatch;

typedef struct {
    Zist_UnsavedWatch *watches;
} Zist_UnsavedRevisions;

/** Return whether path is directory or inside it, accepting either slash as a separator. */
bool zist_unsaved_path_within(const char *directory, const char *path);

/** Begin tracking a directory, or return its persistent change revision. False means allocation failed. */
bool zist_unsaved_revisions_watch(Zist_UnsavedRevisions *revisions, const char *directory, uint64_t *revision);

/** Record an edit, save, or dirty-tab closure at path. This does not allocate. */
void zist_unsaved_revisions_changed(Zist_UnsavedRevisions *revisions, const char *path);

/** Release every watched directory. */
void zist_unsaved_revisions_clear(Zist_UnsavedRevisions *revisions);
