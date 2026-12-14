#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * A project's long-term memory: short facts that outlive any one conversation, such as conventions, decisions, and
 * commands that work. It is stored in ~/.zist/memory/<project hash>.json and shared by every flow and session opened
 * on that project. Agents read it in their preamble and add to it by writing <remember>fact</remember> in a reply.
 */
typedef struct Zist_Memory Zist_Memory;

enum {
    ZIST_MEMORY_ID_SIZE = 24,
    ZIST_MEMORY_ENTRY_LIMIT = 200,  /* Oldest entries are dropped past this. */
    ZIST_MEMORY_TEXT_LIMIT = 1000,  /* Bytes per entry; longer text is cut on a UTF-8 boundary. */
};

typedef struct {
    char id[ZIST_MEMORY_ID_SIZE];
    char *text;
    char *source;  /* Who added it: an agent's title or "You"; may be NULL. */
    int64_t created;  /* Unix seconds. */
} Zist_MemoryEntry;

typedef enum {
    ZIST_MEMORY_CHANGED,  /* Entries were added, edited, or removed. */
} Zist_MemoryEventType;

/** Receive a memory change on the UI thread. Observers must not destroy the memory from the callback. */
typedef void (*Zist_MemoryObserver)(Zist_MemoryEventType type, void *context);

/**
 * Load the memory of a project, creating it empty when none is stored.
 * @param home         Folder holding .zist, or NULL for the user's home folder.
 * @param project_root Canonical project root that keys the memory.
 */
Zist_Memory *zist_memory_open(const char *home, const char *project_root);

/** Register an observer. Returns false when it cannot be stored. */
bool zist_memory_observe(Zist_Memory *memory, Zist_MemoryObserver observer, void *context);

/** Return the entries oldest first; the array stays valid until the next change. */
const Zist_MemoryEntry *zist_memory_entries(const Zist_Memory *memory, size_t *count);

/** Return a number that changes whenever the entries change, so readers can tell what they have already seen. */
uint64_t zist_memory_revision(const Zist_Memory *memory);

/**
 * Add a fact unless an equal one (ignoring case and surrounding blanks) is already stored, then save.
 * @param source Optional author shown beside the entry.
 * @return True when the fact is stored, including when it already was.
 */
bool zist_memory_add(Zist_Memory *memory, const char *text, const char *source);

/** Replace an entry's text and save. Empty text removes the entry. */
bool zist_memory_update(Zist_Memory *memory, const char *id, const char *text);

/** Remove one entry and save. */
bool zist_memory_remove(Zist_Memory *memory, const char *id);

/** Remove every entry and save. */
bool zist_memory_clear(Zist_Memory *memory);

/** Format the entries as a Markdown bullet list, or return NULL when there are none or on allocation failure. */
char *zist_memory_compose(const Zist_Memory *memory);

/**
 * Call found for the text of every <remember>…</remember> block in a reply, trimmed and skipping empty ones.
 * @return The number of blocks reported.
 */
size_t zist_memory_scan(const char *reply, void (*found)(const char *fact, void *context), void *context);

/** Release the memory. Changes are already saved. */
void zist_memory_destroy(Zist_Memory *memory);
