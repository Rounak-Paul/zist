#include "unsaved_revision.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

int main(void)
{
    Zist_UnsavedRevisions revisions = {0};
    uint64_t original = 99, current = 99;
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo", &original) && original == 0);

    /* A was dirty when the confirmation opened. Save A and edit B: the count can stay one. */
    zist_unsaved_revisions_changed(&revisions, "/repo/A");
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo", &original) && original == 1);
    zist_unsaved_revisions_changed(&revisions, "/repo/A");
    zist_unsaved_revisions_changed(&revisions, "/repo/B");
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo", &current) && current != original);

    /* Closing a changed tab cannot erase its revision when its path memory is freed. */
    char *closed_path = malloc(strlen("/repo/closed") + 1);
    CHECK(closed_path);
    if (closed_path) {
        strcpy(closed_path, "/repo/closed");
        original = current;
        zist_unsaved_revisions_changed(&revisions, closed_path);
        zist_unsaved_revisions_changed(&revisions, closed_path);
        free(closed_path);
        CHECK(zist_unsaved_revisions_watch(&revisions, "/repo", &current) && current != original);
    }

    original = current;
    zist_unsaved_revisions_changed(&revisions, "/repo-other/file");
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo", &current) && current == original);
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo/", &current) && current == original);
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo/sub", &current) && current == 0);
    zist_unsaved_revisions_changed(&revisions, "/repo/sub/file");
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo/sub", &current) && current == 1);
    CHECK(zist_unsaved_revisions_watch(&revisions, "/repo", &current) && current == original + 1);
    CHECK(!zist_unsaved_revisions_watch(&revisions, NULL, &current));
    zist_unsaved_revisions_clear(&revisions);

    return failures ? 1 : 0;
}
