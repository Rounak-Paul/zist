#include "memory.h"
#include "project.h"

#include <ca_array.h>
#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <yyjson.h>

static const char memory_folder[] = ".zist/memory";
static const char open_tag[] = "<remember>";
static const char close_tag[] = "</remember>";

typedef struct {
    Zist_MemoryObserver observe;
    void *context;
} Observer;

struct Zist_Memory {
    Zist_Project home;
    char *root;
    char *path;  /* Data file relative to home. */
    Ca_DynArray entries, observers;
    uint64_t revision, next_id;
};

/** Copy a nullable string. */
static char *copy_text(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Copy text without surrounding blanks, cut to limit bytes on a UTF-8 boundary. */
static char *copy_trimmed(const char *text, size_t length, size_t limit)
{
    while (length && isspace((unsigned char)*text)) {
        ++text;
        --length;
    }
    while (length && isspace((unsigned char)text[length - 1])) --length;
    if (length > limit) {
        length = limit;
        while (length && ((unsigned char)text[length] & 0xC0) == 0x80) --length;
    }
    char *copy = malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

/** Return the 64-bit FNV-1a hash of a string, which names a project's memory file. */
static uint64_t hash_text(const char *text)
{
    uint64_t hash = 0xCBF29CE484222325ULL;
    for (const unsigned char *at = (const unsigned char *)text; *at; ++at) {
        hash ^= *at;
        hash *= 0x100000001B3ULL;
    }
    return hash;
}

/** Compare two facts ignoring ASCII case. */
static bool same_fact(const char *a, const char *b)
{
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        ++a;
        ++b;
    }
    return !*a && !*b;
}

/** Release one entry's strings. */
static void free_entry(Zist_MemoryEntry *entry)
{
    free(entry->text);
    free(entry->source);
}

/** Find an entry's index by ID, or SIZE_MAX. */
static size_t find_entry(const Zist_Memory *memory, const char *id)
{
    const Zist_MemoryEntry *entries = memory->entries.data;
    for (size_t i = 0; id && i < memory->entries.count; ++i) {
        if (!strcmp(entries[i].id, id)) return i;
    }
    return SIZE_MAX;
}

/** Write every entry to the memory file atomically. */
static bool save(const Zist_Memory *memory)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    bool ok = root != NULL;
    if (ok) {
        yyjson_mut_doc_set_root(doc, root);
        yyjson_mut_val *list = NULL;
        ok = yyjson_mut_obj_add_uint(doc, root, "version", 1) &&
             yyjson_mut_obj_add_str(doc, root, "root", memory->root) &&
             (list = yyjson_mut_obj_add_arr(doc, root, "entries")) != NULL;
        const Zist_MemoryEntry *entries = memory->entries.data;
        for (size_t i = 0; ok && i < memory->entries.count; ++i) {
            yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, list);
            ok = item && yyjson_mut_obj_add_str(doc, item, "id", entries[i].id) &&
                 yyjson_mut_obj_add_str(doc, item, "text", entries[i].text) &&
                 (!entries[i].source || yyjson_mut_obj_add_str(doc, item, "source", entries[i].source)) &&
                 yyjson_mut_obj_add_int(doc, item, "created", entries[i].created);
        }
    }
    char *json = ok ? yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, NULL) : NULL;
    yyjson_mut_doc_free(doc);
    bool saved = json && zist_project_ensure_directory(&memory->home, ".zist") &&
                 zist_project_ensure_directory(&memory->home, memory_folder) &&
                 zist_project_write_data(&memory->home, memory->path, json);
    free(json);
    return saved;
}

/** Bump the revision, save, and notify observers. */
static bool changed(Zist_Memory *memory)
{
    ++memory->revision;
    bool saved = save(memory);
    const Observer *observers = memory->observers.data;
    for (size_t i = 0; i < memory->observers.count; ++i) observers[i].observe(ZIST_MEMORY_CHANGED, observers[i].context);
    return saved;
}

/** Append an entry that the caller has validated; takes ownership of text and source. */
static bool push_entry(Zist_Memory *memory, const char *id, char *text, char *source, int64_t created)
{
    Zist_MemoryEntry entry = {.text = text, .source = source, .created = created};
    if (id) snprintf(entry.id, sizeof(entry.id), "%s", id);
    else snprintf(entry.id, sizeof(entry.id), "m%" PRIu64, memory->next_id++);
    if (!ca_dyn_array_push(&memory->entries, &entry)) {
        free_entry(&entry);
        return false;
    }
    return true;
}

/** Read the stored entries; a missing or unreadable file leaves the memory empty. */
static void load(Zist_Memory *memory)
{
    char *json = zist_project_read_data(&memory->home, memory->path);
    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    free(json);
    yyjson_val *root = yyjson_doc_get_root(doc);
    const char *stored_root = yyjson_get_str(yyjson_obj_get(root, "root"));
    yyjson_val *list = yyjson_obj_get(root, "entries");
    if (stored_root && !strcmp(stored_root, memory->root) && yyjson_is_arr(list)) {
        size_t index, count;
        yyjson_val *item;
        yyjson_arr_foreach(list, index, count, item) {
            const char *id = yyjson_get_str(yyjson_obj_get(item, "id"));
            const char *text = yyjson_get_str(yyjson_obj_get(item, "text"));
            if (!id || !*id || strlen(id) >= ZIST_MEMORY_ID_SIZE || !text || find_entry(memory, id) != SIZE_MAX) continue;
            char *fact = copy_trimmed(text, strlen(text), ZIST_MEMORY_TEXT_LIMIT);
            char *source = copy_text(yyjson_get_str(yyjson_obj_get(item, "source")));
            if (!fact || !*fact || memory->entries.count == ZIST_MEMORY_ENTRY_LIMIT) {
                free(fact);
                free(source);
                continue;
            }
            yyjson_val *created = yyjson_obj_get(item, "created");
            push_entry(memory, id, fact, source, yyjson_is_int(created) ? yyjson_get_int(created) : 0);
            uint64_t number;
            if (sscanf(id, "m%" SCNu64, &number) == 1 && number >= memory->next_id) memory->next_id = number + 1;
        }
    }
    yyjson_doc_free(doc);
}

Zist_Memory *zist_memory_open(const char *home, const char *project_root)
{
    if (!project_root || !*project_root) return NULL;
    Zist_Memory *memory = calloc(1, sizeof(*memory));
    if (!memory) return NULL;
    ca_dyn_array_init(&memory->entries, sizeof(Zist_MemoryEntry));
    ca_dyn_array_init(&memory->observers, sizeof(Observer));
    memory->next_id = 1;
    memory->revision = 1;
    char path[96];
    snprintf(path, sizeof(path), "%s/%016" PRIx64 ".json", memory_folder, hash_text(project_root));
    memory->root = copy_text(project_root);
    memory->path = copy_text(path);
    if (!memory->root || !memory->path || !zist_project_open_home(&memory->home, home)) {
        zist_memory_destroy(memory);
        return NULL;
    }
    load(memory);
    return memory;
}

bool zist_memory_observe(Zist_Memory *memory, Zist_MemoryObserver observer, void *context)
{
    Observer entry = {.observe = observer, .context = context};
    return observer && ca_dyn_array_push(&memory->observers, &entry);
}

const Zist_MemoryEntry *zist_memory_entries(const Zist_Memory *memory, size_t *count)
{
    *count = memory ? memory->entries.count : 0;
    return memory ? memory->entries.data : NULL;
}

uint64_t zist_memory_revision(const Zist_Memory *memory)
{
    return memory ? memory->revision : 0;
}

bool zist_memory_add(Zist_Memory *memory, const char *text, const char *source)
{
    if (!memory || !text) return false;
    char *fact = copy_trimmed(text, strlen(text), ZIST_MEMORY_TEXT_LIMIT);
    if (!fact || !*fact || !zist_project_valid_utf8(fact)) {
        free(fact);
        return false;
    }
    const Zist_MemoryEntry *entries = memory->entries.data;
    for (size_t i = 0; i < memory->entries.count; ++i) {
        if (same_fact(entries[i].text, fact)) {
            free(fact);
            return true;
        }
    }
    char *author = copy_text(source);
    if (source && !author) {
        free(fact);
        return false;
    }
    if (memory->entries.count == ZIST_MEMORY_ENTRY_LIMIT) {
        free_entry(ca_dyn_array_at(&memory->entries, 0));
        ca_dyn_array_erase(&memory->entries, 0, 1);
    }
    if (!push_entry(memory, NULL, fact, author, (int64_t)time(NULL))) return false;
    return changed(memory);
}

bool zist_memory_update(Zist_Memory *memory, const char *id, const char *text)
{
    size_t index = memory ? find_entry(memory, id) : SIZE_MAX;
    if (index == SIZE_MAX || !text) return false;
    char *fact = copy_trimmed(text, strlen(text), ZIST_MEMORY_TEXT_LIMIT);
    if (!fact || !zist_project_valid_utf8(fact)) {
        free(fact);
        return false;
    }
    if (!*fact) {
        free(fact);
        return zist_memory_remove(memory, id);
    }
    Zist_MemoryEntry *entry = ca_dyn_array_at(&memory->entries, index);
    if (!strcmp(entry->text, fact)) {
        free(fact);
        return true;
    }
    free(entry->text);
    entry->text = fact;
    return changed(memory);
}

bool zist_memory_remove(Zist_Memory *memory, const char *id)
{
    size_t index = memory ? find_entry(memory, id) : SIZE_MAX;
    if (index == SIZE_MAX) return false;
    free_entry(ca_dyn_array_at(&memory->entries, index));
    ca_dyn_array_erase(&memory->entries, index, 1);
    return changed(memory);
}

bool zist_memory_clear(Zist_Memory *memory)
{
    if (!memory || !memory->entries.count) return memory != NULL;
    Zist_MemoryEntry *entries = memory->entries.data;
    for (size_t i = 0; i < memory->entries.count; ++i) free_entry(&entries[i]);
    ca_dyn_array_clear(&memory->entries);
    return changed(memory);
}

char *zist_memory_compose(const Zist_Memory *memory)
{
    if (!memory || !memory->entries.count) return NULL;
    const Zist_MemoryEntry *entries = memory->entries.data;
    size_t size = 1;
    for (size_t i = 0; i < memory->entries.count; ++i) size += strlen(entries[i].text) + 3;
    char *text = malloc(size);
    if (!text) return NULL;
    size_t length = 0;
    for (size_t i = 0; i < memory->entries.count; ++i) {
        length += (size_t)snprintf(text + length, size - length, "- %s\n", entries[i].text);
    }
    return text;
}

size_t zist_memory_scan(const char *reply, void (*found)(const char *fact, void *context), void *context)
{
    size_t reported = 0;
    const char *at = reply;
    while (at && (at = strstr(at, open_tag))) {
        const char *start = at + sizeof(open_tag) - 1;
        const char *end = strstr(start, close_tag);
        if (!end) break;
        char *fact = copy_trimmed(start, (size_t)(end - start), ZIST_MEMORY_TEXT_LIMIT);
        if (fact && *fact) {
            found(fact, context);
            ++reported;
        }
        free(fact);
        at = end + sizeof(close_tag) - 1;
    }
    return reported;
}

void zist_memory_destroy(Zist_Memory *memory)
{
    if (!memory) return;
    Zist_MemoryEntry *entries = memory->entries.data;
    for (size_t i = 0; i < memory->entries.count; ++i) free_entry(&entries[i]);
    ca_dyn_array_destroy(&memory->entries);
    ca_dyn_array_destroy(&memory->observers);
    free(memory->home.root);
    free(memory->root);
    free(memory->path);
    free(memory);
}
