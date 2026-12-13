#include "unsaved_revision.h"

#include <stdlib.h>
#include <string.h>

struct Zist_UnsavedWatch {
    Zist_UnsavedWatch *next;
    char *directory;
    uint64_t revision;
};

/** Treat equivalent absolute directory spellings as one watch. */
static bool same_directory(const char *a, const char *b)
{
    size_t a_length = strlen(a), b_length = strlen(b);
    while (a_length > 1 && (a[a_length - 1] == '/' || a[a_length - 1] == '\\')) --a_length;
    while (b_length > 1 && (b[b_length - 1] == '/' || b[b_length - 1] == '\\')) --b_length;
    if (a_length != b_length) return false;
    for (size_t i = 0; i < a_length; ++i) {
        char left = a[i] == '\\' ? '/' : a[i], right = b[i] == '\\' ? '/' : b[i];
#ifdef _WIN32
        if (left >= 'A' && left <= 'Z') left += 'a' - 'A';
        if (right >= 'A' && right <= 'Z') right += 'a' - 'A';
#endif
        if (left != right) return false;
    }
    return true;
}

bool zist_unsaved_path_within(const char *directory, const char *path)
{
    if (!directory || !path) return false;
    size_t i = 0;
    for (; directory[i]; ++i) {
        if (!path[i]) return false;
        char a = directory[i] == '\\' ? '/' : directory[i], b = path[i] == '\\' ? '/' : path[i];
#ifdef _WIN32
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
#endif
        if (a != b) return false;
    }
    return !path[i] || path[i] == '/' || path[i] == '\\' ||
           (i && (directory[i - 1] == '/' || directory[i - 1] == '\\'));
}

bool zist_unsaved_revisions_watch(Zist_UnsavedRevisions *revisions, const char *directory, uint64_t *revision)
{
    if (!revisions || !directory || !revision) return false;
    for (Zist_UnsavedWatch *watch = revisions->watches; watch; watch = watch->next) {
        if (same_directory(watch->directory, directory)) {
            *revision = watch->revision;
            return true;
        }
    }
    Zist_UnsavedWatch *watch = calloc(1, sizeof(*watch));
    if (!watch) return false;
    size_t length = strlen(directory) + 1;
    watch->directory = malloc(length);
    if (!watch->directory) {
        free(watch);
        return false;
    }
    memcpy(watch->directory, directory, length);
    watch->next = revisions->watches;
    revisions->watches = watch;
    *revision = 0;
    return true;
}

void zist_unsaved_revisions_changed(Zist_UnsavedRevisions *revisions, const char *path)
{
    if (!revisions || !path) return;
    for (Zist_UnsavedWatch *watch = revisions->watches; watch; watch = watch->next) {
        if (zist_unsaved_path_within(watch->directory, path)) ++watch->revision;
    }
}

void zist_unsaved_revisions_clear(Zist_UnsavedRevisions *revisions)
{
    if (!revisions) return;
    while (revisions->watches) {
        Zist_UnsavedWatch *watch = revisions->watches;
        revisions->watches = watch->next;
        free(watch->directory);
        free(watch);
    }
}
