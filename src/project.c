#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "project.h"

#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <uv.h>

#ifdef _WIN32
#define MODE_TYPE _S_IFMT
#define MODE_FILE _S_IFREG
#define MODE_DIRECTORY _S_IFDIR
#else
#define MODE_TYPE S_IFMT
#define MODE_FILE S_IFREG
#define MODE_DIRECTORY S_IFDIR
#endif

/** Copy a string into storage owned by the caller. */
static char *copy_text(const char *text)
{
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

const char *zist_project_basename(const char *path)
{
    const char *name = path;
    for (; *path; ++path) {
        if (*path == '/'
#ifdef _WIN32
            || *path == '\\'
#endif
        ) name = path + 1;
    }
    return name;
}

/** Compare file names case-insensitively for ASCII, keeping extended UTF-8 bytes intact. */
static int compare_folded(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        unsigned char left = (unsigned char)*a, right = (unsigned char)*b;
        if (left >= 'A' && left <= 'Z') left += 'a' - 'A';
        if (right >= 'A' && right <= 'Z') right += 'a' - 'A';
        if (left != right) return left - right;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

int zist_project_compare_names(const char *a, const char *b)
{
    int order = compare_folded(a, b);
    return order ? order : strcmp(a, b);
}

bool zist_project_is_markdown(const char *path)
{
    const char *dot = strrchr(zist_project_basename(path), '.');
    return dot && (!compare_folded(dot, ".md") || !compare_folded(dot, ".markdown"));
}

/** Return the library folder, relative to its library root, for one of Zist's document types. */
static const char *library_path(Zist_DocumentKind kind)
{
    return kind == ZIST_SKILL ? "skills" : "instructions";
}

/** Check that path is a direct Markdown member of the requested library. */
static bool is_library_member(Zist_DocumentKind kind, const char *path)
{
    if (!path) return false;
    const char *library = library_path(kind);
    size_t prefix = strlen(library);
    if (strncmp(path, library, prefix) || path[prefix] != '/') return false;
    const char *name = path + prefix + 1;
    const char *dot = strrchr(name, '.');
    return *name && !strchr(name, '/') && !strchr(name, '\\') && dot && !compare_folded(dot, ".md");
}

/** Join a parent path and child name as UTF-8, using libuv-compatible separators. */
static char *join_path(const char *parent, const char *child)
{
    size_t length = strlen(parent);
    size_t child_length = strlen(child);
    bool separator = child_length && length && parent[length - 1] != '/'
#ifdef _WIN32
                     && parent[length - 1] != '\\'
#endif
                     ;
    char *path = malloc(length + separator + child_length + 1);
    if (!path) return NULL;
    memcpy(path, parent, length);
    if (separator) path[length++] = '/';
    memcpy(path + length, child, child_length + 1);
    return path;
}

/** Get a canonical path from libuv without retaining its request allocation. */
static char *real_path(const char *path)
{
    uv_fs_t request;
    int result = uv_fs_realpath(NULL, &request, path, NULL);
    char *resolved = result >= 0 ? copy_text(request.ptr) : NULL;
    uv_fs_req_cleanup(&request);
    return resolved;
}

/** Read file type without following the final path component if requested. */
static bool file_mode(const char *path, bool follow, uint64_t *mode)
{
    uv_fs_t request;
    int result = follow ? uv_fs_stat(NULL, &request, path, NULL) : uv_fs_lstat(NULL, &request, path, NULL);
    if (result >= 0) *mode = request.statbuf.st_mode;
    uv_fs_req_cleanup(&request);
    return result >= 0;
}

/** Resolve a project entry of the specified type and enforce the canonical project boundary. */
static char *resolve_entry(const Zist_Project *project, const char *path, uint64_t kind)
{
    char *joined = join_path(project->root, path);
    if (!joined) return NULL;
    uint64_t mode;
    char *resolved = file_mode(joined, false, &mode) && (mode & MODE_TYPE) == kind ? real_path(joined) : NULL;
    free(joined);
    if (!resolved) return NULL;
    size_t length = strlen(project->root);
    bool prefix = strncmp(project->root, resolved, length) == 0;
    bool inside = prefix && (!resolved[length] || project->root[length - 1] == '/' || resolved[length] == '/'
#ifdef _WIN32
                            || project->root[length - 1] == '\\' || resolved[length] == '\\'
#endif
                            );
    if (inside) return resolved;
    free(resolved);
    return NULL;
}

char *zist_project_resolve_file(const Zist_Project *project, const char *path)
{
    return path && *path ? resolve_entry(project, path, MODE_FILE) : NULL;
}

/** Create a tree entry that owns its project-relative path. */
static Zist_ProjectEntry *entry_create(char *path, Zist_EntryKind kind)
{
    Zist_ProjectEntry *entry = calloc(1, sizeof(*entry));
    if (!entry) {
        free(path);
        return NULL;
    }
    entry->path = path;
    entry->name = zist_project_basename(path);
    entry->kind = kind;
    ca_dyn_array_init(&entry->children, sizeof(Zist_ProjectEntry *));
    return entry;
}

/** Release a loaded entry and any descendants. */
static void entry_destroy(Zist_ProjectEntry *entry)
{
    if (!entry) return;
    Zist_ProjectEntry **children = entry->children.data;
    for (size_t i = 0; i < entry->children.count; ++i) entry_destroy(children[i]);
    ca_dyn_array_destroy(&entry->children);
    free(entry->path);
    free(entry);
}

/** Sort directories first and names alphabetically within each group. */
static int compare_entries(const void *a, const void *b)
{
    const Zist_ProjectEntry *left = *(Zist_ProjectEntry *const *)a;
    const Zist_ProjectEntry *right = *(Zist_ProjectEntry *const *)b;
    if ((left->kind == ZIST_DIRECTORY) != (right->kind == ZIST_DIRECTORY)) {
        return left->kind == ZIST_DIRECTORY ? -1 : 1;
    }
    int order = compare_folded(left->name, right->name);
    return order ? order : strcmp(left->name, right->name);
}

bool zist_project_expand(const Zist_Project *project, Zist_ProjectEntry *entry)
{
    if (entry->kind != ZIST_DIRECTORY) return false;
    entry->expanded = true;
    if (entry->loaded) return !entry->unreadable;
    entry->loaded = true;
    char *directory = resolve_entry(project, entry->path, MODE_DIRECTORY);
    if (!directory) {
        entry->unreadable = true;
        return false;
    }
    uv_fs_t request;
    int result = uv_fs_scandir(NULL, &request, directory, 0, NULL);
    entry->unreadable = result < 0;
    uv_dirent_t item;
    while (result >= 0 && uv_fs_scandir_next(&request, &item) == 0) {
        if (!strcmp(item.name, ".git")) continue;
        Zist_EntryKind kind = item.type == UV_DIRENT_DIR ? ZIST_DIRECTORY :
                              item.type == UV_DIRENT_FILE ? ZIST_FILE : ZIST_LINK;
        if (item.type == UV_DIRENT_UNKNOWN) {
            char *absolute = join_path(directory, item.name);
            uint64_t mode;
            if (absolute && file_mode(absolute, false, &mode)) {
                if ((mode & MODE_TYPE) == MODE_DIRECTORY) kind = ZIST_DIRECTORY;
                if ((mode & MODE_TYPE) == MODE_FILE) kind = ZIST_FILE;
            }
            free(absolute);
        }
        char *path = join_path(entry->path, item.name);
        if (!path) break;
        Zist_ProjectEntry *child = entry_create(path, kind);
        if (!child || !ca_dyn_array_push(&entry->children, &child)) {
            entry_destroy(child);
            break;
        }
    }
    uv_fs_req_cleanup(&request);
    free(directory);
    if (entry->children.count > 1) {
        qsort(entry->children.data, entry->children.count, sizeof(Zist_ProjectEntry *), compare_entries);
    }
    return !entry->unreadable;
}

void zist_project_clear_documents(Ca_DynArray *array)
{
    Zist_ProjectDocument *documents = array->data;
    for (size_t i = 0; i < array->count; ++i) {
        free(documents[i].path);
        free(documents[i].name);
    }
    ca_dyn_array_clear(array);
}

bool zist_project_list_documents(const Zist_Project *project, Zist_DocumentKind kind, Ca_DynArray *library)
{
    zist_project_clear_documents(library);
    char *base = resolve_entry(project, library_path(kind), MODE_DIRECTORY);
    if (!base) return true;
    free(base);

    char *path = copy_text(library_path(kind));
    Zist_ProjectEntry *directory = path ? entry_create(path, ZIST_DIRECTORY) : NULL;
    bool listed = directory && zist_project_expand(project, directory);
    if (listed) {
        Zist_ProjectEntry **children = directory->children.data;
        for (size_t i = 0; i < directory->children.count; ++i) {
            const Zist_ProjectEntry *file = children[i];
            if (file->kind != ZIST_FILE || !is_library_member(kind, file->path)) continue;
            size_t length = strlen(file->name) - 3;
            if (!length) continue;
            Zist_ProjectDocument entry = {.path = copy_text(file->path), .name = copy_text(file->name)};
            if (entry.name) entry.name[length] = '\0';
            if (!entry.path || !entry.name || !ca_dyn_array_push(library, &entry)) {
                free(entry.path);
                free(entry.name);
                listed = false;
                break;
            }
        }
    }
    entry_destroy(directory);
    return listed;
}

/** Restore expansions by matching the old and new sorted child lists. */
static void restore_expanded(const Zist_Project *project, Zist_ProjectEntry *entry,
                             const Zist_ProjectEntry *previous)
{
    if (!previous->expanded || !zist_project_expand(project, entry)) return;
    Zist_ProjectEntry **old = previous->children.data;
    Zist_ProjectEntry **fresh = entry->children.data;
    size_t i = 0, j = 0;
    while (i < previous->children.count && j < entry->children.count) {
        int order = compare_entries(&old[i], &fresh[j]);
        if (order <= 0) {
            if (!order) restore_expanded(project, fresh[j++], old[i]);
            ++i;
        } else {
            ++j;
        }
    }
}

bool zist_project_refresh(Zist_Project *project)
{
    char *path = copy_text("");
    Zist_ProjectEntry *tree = path ? entry_create(path, ZIST_DIRECTORY) : NULL;
    if (!tree || !zist_project_expand(project, tree)) {
        entry_destroy(tree);
        return false;
    }
    if (project->tree) restore_expanded(project, tree, project->tree);
    entry_destroy(project->tree);
    project->tree = tree;
    return true;
}

bool zist_project_open(Zist_Project *project, const char *directory)
{
    Zist_Project candidate = {0};
    candidate.root = real_path(directory ? directory : ".");
    if (!candidate.root || !zist_project_refresh(&candidate)) {
        zist_project_destroy(&candidate);
        return false;
    }
    zist_project_destroy(project);
    *project = candidate;
    return true;
}

void zist_project_destroy(Zist_Project *project)
{
    free(project->root);
    entry_destroy(project->tree);
    memset(project, 0, sizeof(*project));
}

/** Read a bounded regular project file and report the number of bytes returned. */
static char *read_file_bytes(const Zist_Project *project, const char *path, int limit, int *size)
{
    char *absolute = zist_project_resolve_file(project, path);
    if (!absolute) return NULL;

    uv_fs_t request;
    int fd = uv_fs_open(NULL, &request, absolute, O_RDONLY | UV_FS_O_NONBLOCK, 0, NULL);
    uv_fs_req_cleanup(&request);
    free(absolute);
    if (fd < 0) return NULL;

    char *text = malloc((size_t)limit + 2);
    int result = uv_fs_fstat(NULL, &request, fd, NULL);
    bool regular = result >= 0 && (request.statbuf.st_mode & MODE_TYPE) == MODE_FILE;
    uv_fs_req_cleanup(&request);
    int length = -1;
    if (text && regular) {
        length = 0;
        while (length <= limit) {
            uv_buf_t buffer = uv_buf_init(text + length, (unsigned int)(limit + 1 - length));
            int count = uv_fs_read(NULL, &request, fd, &buffer, 1, length, NULL);
            uv_fs_req_cleanup(&request);
            if (count < 0) length = -1;
            if (count <= 0) break;
            length += count;
        }
    }
    uv_fs_close(NULL, &request, fd, NULL);
    uv_fs_req_cleanup(&request);
    if (length < 0) {
        free(text);
        return NULL;
    }
    *size = length;
    return text;
}

/** Read up to limit bytes, detecting binary content and an incomplete read. */
static char *read_text(const Zist_Project *project, const char *path, int limit, bool *truncated, const char **note)
{
    *truncated = false;
    *note = "Preview unavailable";
    int length;
    char *text = read_file_bytes(project, path, limit, &length);
    if (!text) return NULL;
    for (int i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32 && c != '\n' && c != '\r' && c != '\t') {
            *note = "Binary file";
            free(text);
            return NULL;
        }
    }
    *truncated = length > limit;
    if (*truncated) {
        length = limit;
        while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80) --length;
    }
    text[length] = '\0';
    *note = length ? NULL : "Empty file";
    return text;
}

/** Identify supported raster images by their file signatures. */
static const char *image_format(const char *bytes, int size)
{
    if (size >= 8 && !memcmp(bytes, "\x89PNG\r\n\x1a\n", 8)) return "png";
    if (size >= 3 && !memcmp(bytes, "\xff\xd8\xff", 3)) return "jpeg";
    if (size >= 6 && (!memcmp(bytes, "GIF87a", 6) || !memcmp(bytes, "GIF89a", 6))) return "gif";
    if (size >= 12 && !memcmp(bytes, "RIFF", 4) && !memcmp(bytes + 8, "WEBP", 4)) return "webp";
    return NULL;
}

char *zist_project_image_uri(const Zist_Project *project, const char *path)
{
    enum { MAX_IMAGE_BYTES = 1024 * 1024 };
    int size;
    char *bytes = read_file_bytes(project, path, MAX_IMAGE_BYTES, &size);
    if (!bytes) return NULL;
    const char *format = size <= MAX_IMAGE_BYTES ? image_format(bytes, size) : NULL;
    char prefix[32];
    size_t length = format ? (size_t)snprintf(prefix, sizeof(prefix), "data:image/%s;base64,", format) : 0;
    char *uri = format ? malloc(length + ((size_t)size + 2) / 3 * 4 + 1) : NULL;
    if (uri) {
        static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        const unsigned char *input = (const unsigned char *)bytes;
        memcpy(uri, prefix, length);
        for (int i = 0; i < size; i += 3) {
            unsigned value = (unsigned)input[i] << 16;
            if (i + 1 < size) value |= (unsigned)input[i + 1] << 8;
            if (i + 2 < size) value |= input[i + 2];
            uri[length++] = alphabet[value >> 18];
            uri[length++] = alphabet[(value >> 12) & 63];
            uri[length++] = i + 1 < size ? alphabet[(value >> 6) & 63] : '=';
            uri[length++] = i + 2 < size ? alphabet[value & 63] : '=';
        }
        uri[length] = '\0';
    }
    free(bytes);
    return uri;
}

bool zist_project_valid_utf8(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        unsigned lead = *p++;
        if (lead < 0x80) continue;
        unsigned count = lead < 0xE0 ? 1 : lead < 0xF0 ? 2 : 3;
        if (lead < 0xC2 || lead > 0xF4 ||
            (lead == 0xE0 && *p < 0xA0) || (lead == 0xED && *p >= 0xA0) ||
            (lead == 0xF0 && *p < 0x90) || (lead == 0xF4 && *p >= 0x90)) return false;
        while (count--) {
            if ((*p & 0xC0) != 0x80) return false;
            ++p;
        }
    }
    return true;
}

char *zist_project_read_file(const Zist_Project *project, const char *path, const char **note)
{
    bool truncated;
    char *text = read_text(project, path, ZIST_FILE_VIEW_LIMIT, &truncated, note);
    if (text && !zist_project_valid_utf8(text)) {
        free(text);
        *note = "This file is not UTF-8 text";
        return NULL;
    }
    if (truncated) *note = "Showing the first 256 KiB";
    return text;
}

bool zist_project_is_document(const Zist_Project *project, Zist_DocumentKind kind, const char *path)
{
    if (!project->root || !is_library_member(kind, path)) return false;
    char *resolved = resolve_entry(project, path, MODE_FILE);
    free(resolved);
    return resolved != NULL;
}

char *zist_project_read_document(const Zist_Project *project, Zist_DocumentKind kind,
                                 const char *path, const char **note)
{
    *note = "This file is outside the Zist library";
    if (!is_library_member(kind, path)) return NULL;
    char *directory = resolve_entry(project, library_path(kind), MODE_DIRECTORY);
    if (!directory) return NULL;
    free(directory);

    bool truncated;
    char *text = read_text(project, path, ZIST_DOCUMENT_LIMIT, &truncated, note);
    if (truncated) {
        free(text);
        *note = "This document exceeds the 16 KiB editor limit";
        return NULL;
    }
    return text;
}

bool zist_project_valid_name(const char *name)
{
    size_t length = strlen(name);
    if (!length || length > ZIST_DOCUMENT_NAME_LIMIT || name[0] == '.' || name[0] == ' ' ||
        name[length - 1] == '.' || name[length - 1] == ' ' || strpbrk(name, "<>:\"/\\|?*")) return false;
    for (size_t i = 0; i < length; ++i) {
        if ((unsigned char)name[i] < 32) return false;
    }
    char first[5];
    size_t stem = strcspn(name, ".");
    while (stem && name[stem - 1] == ' ') --stem;
    if (stem < sizeof(first)) {
        memcpy(first, name, stem);
        first[stem] = '\0';
        if (!compare_folded(first, "con") || !compare_folded(first, "nul") ||
            !compare_folded(first, "aux") || !compare_folded(first, "prn")) return false;
        if (stem == 4 && first[3] >= '0' && first[3] <= '9') {
            first[3] = '\0';
            if (!compare_folded(first, "com") || !compare_folded(first, "lpt")) return false;
        }
    }
    return true;
}

/** Create one library directory if absent and resolve it within the project. */
static char *ensure_directory(const Zist_Project *project, const char *path)
{
    char *existing = resolve_entry(project, path, MODE_DIRECTORY);
    if (existing) return existing;
    char *absolute = join_path(project->root, path);
    if (!absolute) return NULL;
    uv_fs_t request;
    uv_fs_mkdir(NULL, &request, absolute, 0755, NULL);
    uv_fs_req_cleanup(&request);
    free(absolute);
    return resolve_entry(project, path, MODE_DIRECTORY);
}

/** Write a complete UTF-8 document and sync it before closing the file. */
static bool write_document(int fd, const char *content)
{
    uv_fs_t request;
    size_t length = strlen(content);
    size_t offset = 0;
    while (offset < length) {
        uv_buf_t data = uv_buf_init((char *)content + offset, (unsigned int)(length - offset));
        int count = uv_fs_write(NULL, &request, fd, &data, 1, (int64_t)offset, NULL);
        uv_fs_req_cleanup(&request);
        if (count <= 0) break;
        offset += (size_t)count;
    }
    bool success = offset == length;
    if (success) {
        success = uv_fs_fsync(NULL, &request, fd, NULL) >= 0;
        uv_fs_req_cleanup(&request);
    }
    bool closed = uv_fs_close(NULL, &request, fd, NULL) >= 0;
    uv_fs_req_cleanup(&request);
    return success && closed;
}

/** Give a new project file ordinary read permissions instead of mkstemp's owner-only mode; best effort. */
static void share_file(int fd)
{
    uv_fs_t request;
    uv_fs_fchmod(NULL, &request, fd, 0644, NULL);
    uv_fs_req_cleanup(&request);
}

/** Remove a temporary file owned by an interrupted or finished save. */
static void discard_temp(const char *path)
{
    uv_fs_t request;
    uv_fs_unlink(NULL, &request, path, NULL);
    uv_fs_req_cleanup(&request);
}

/** Publish a synced file without replacing an existing document during creation. */
static int publish_document(const char *temporary, const char *destination, const char *content, bool replacing)
{
    uv_fs_t request;
    int result = replacing ? uv_fs_rename(NULL, &request, temporary, destination, NULL) :
                             uv_fs_link(NULL, &request, temporary, destination, NULL);
    uv_fs_req_cleanup(&request);
    if (replacing || (result != UV_ENOTSUP && result != UV_ENOSYS && result != UV_EPERM)) return result;

    int fd = uv_fs_open(NULL, &request, destination, UV_FS_O_WRONLY | UV_FS_O_CREAT | UV_FS_O_EXCL, 0600, NULL);
    uv_fs_req_cleanup(&request);
    if (fd < 0) return fd;
    if (write_document(fd, content)) return 0;
    discard_temp(destination);
    return UV_EIO;
}

bool zist_project_save_file(const Zist_Project *project, const char *path, const char *canonical,
                            const char *original, const char *content, const char **error)
{
    *error = "Could not save the file";
    char *destination = zist_project_resolve_file(project, path);
    if (!destination || strcmp(destination, canonical)) {
        free(destination);
        *error = "The file moved or was removed on disk";
        return false;
    }
    size_t prefix = (size_t)(zist_project_basename(destination) - destination);
    static const char suffix[] = ".zist-save-XXXXXX";
    char *pattern = malloc(prefix + sizeof(suffix));
    bool saved = false;
    if (pattern) {
        memcpy(pattern, destination, prefix);
        memcpy(pattern + prefix, suffix, sizeof(suffix));
        uv_fs_t request;
        int result = uv_fs_stat(NULL, &request, destination, NULL);
        uint64_t mode = result >= 0 ? request.statbuf.st_mode : 0;
        uv_fs_req_cleanup(&request);
        int fd = result >= 0 && (mode & 0200) ?
                 uv_fs_mkstemp(NULL, &request, pattern, NULL) : -1;
        if (fd >= 0) {
#ifndef _WIN32
            uv_fs_t permissions;
            int preserved = uv_fs_fchmod(NULL, &permissions, fd, (int)(mode & 0777), NULL);
            uv_fs_req_cleanup(&permissions);
#else
            int preserved = 0;
#endif
            bool written = write_document(fd, content);
            if (written && preserved >= 0) {
                bool truncated;
                const char *note;
                char *resolved = zist_project_resolve_file(project, path);
                char *current = resolved && !strcmp(resolved, canonical) ?
                    read_text(project, path, ZIST_DOCUMENT_LIMIT, &truncated, &note) : NULL;
                if (!current || truncated || strcmp(current, original)) {
                    *error = "The file changed on disk. Reopen it before saving.";
                } else if (publish_document(request.path, destination, content, true) >= 0) {
                    saved = true;
                    *error = NULL;
                }
                free(current);
                free(resolved);
            }
            discard_temp(request.path);
        }
        if (result >= 0 && (mode & 0200)) uv_fs_req_cleanup(&request);
        free(pattern);
    }
    free(destination);
    return saved;
}

char *zist_project_save_document(const Zist_Project *project, Zist_DocumentKind kind, const char *path,
                                 const char *name, const char *original, const char *content, const char **error)
{
    *error = "Could not save the document";
    if (strlen(content) > ZIST_DOCUMENT_LIMIT) {
        *error = "Documents can contain up to 16 KiB";
        return NULL;
    }
    if (!path && (!name || !zist_project_valid_name(name))) {
        *error = "Enter a valid file name";
        return NULL;
    }
    if (path) {
        const char *note;
        char *current = zist_project_read_document(project, kind, path, &note);
        bool unchanged = current && original && !strcmp(current, original);
        free(current);
        if (!unchanged) {
            *error = "The saved document changed. Reopen it before editing.";
            return NULL;
        }
    }

    const char *library = library_path(kind);
    char *directory = ensure_directory(project, library);
    if (!directory) return NULL;

    char name_with_extension[ZIST_DOCUMENT_NAME_LIMIT + 4];
    if (!path) snprintf(name_with_extension, sizeof(name_with_extension), "%s.md", name);
    const char *filename = path ? zist_project_basename(path) : name_with_extension;
    char *relative = join_path(library, filename);
    char *destination = join_path(directory, filename);
    char *pattern = join_path(directory, ".save-XXXXXX");
    free(directory);

    int result = UV_ENOMEM;
    if (relative && destination && pattern) {
        uv_fs_t request;
        int fd = uv_fs_mkstemp(NULL, &request, pattern, NULL);
        if (fd >= 0) {
            share_file(fd);
            bool written = write_document(fd, content);
            result = written ? publish_document(request.path, destination, content, path != NULL) : UV_EIO;
            discard_temp(request.path);
        }
        uv_fs_req_cleanup(&request);
    }
    free(pattern);
    free(destination);
    if (result >= 0) {
        *error = NULL;
        return relative;
    }
    if (result == UV_EEXIST) *error = "A document with this name already exists";
    free(relative);
    return NULL;
}

bool zist_project_open_home(Zist_Project *home, const char *directory)
{
    char buffer[4096];
    size_t size = sizeof(buffer);
    memset(home, 0, sizeof(*home));
    if (!directory) {
        if (uv_os_homedir(buffer, &size) < 0) return false;
        directory = buffer;
    }
    uv_fs_t request;
    int status = uv_fs_realpath(NULL, &request, directory, NULL);
    if (status >= 0) {
        size_t length = strlen(request.ptr) + 1;
        home->root = malloc(length);
        if (home->root) memcpy(home->root, request.ptr, length);
    }
    uv_fs_req_cleanup(&request);
    return home->root != NULL;
}

bool zist_project_ensure_directory(const Zist_Project *project, const char *path)
{
    char *directory = ensure_directory(project, path);
    bool exists = directory != NULL;
    free(directory);
    return exists;
}

char *zist_project_read_data(const Zist_Project *project, const char *path)
{
    return zist_project_read_data_limited(project, path, 4 * 1024 * 1024);
}

char *zist_project_read_data_limited(const Zist_Project *project, const char *path, size_t limit)
{
    bool truncated = false;
    const char *note;
    char *text = read_text(project, path, limit > INT_MAX ? INT_MAX : (int)limit, &truncated, &note);
    if (text && (truncated || !zist_project_valid_utf8(text))) {
        free(text);
        text = NULL;
    }
    return text;
}

bool zist_project_write_data(const Zist_Project *project, const char *path, const char *content)
{
    size_t parent_length = (size_t)(zist_project_basename(path) - path);
    char *parent = malloc(parent_length + 1);
    if (!parent) return false;
    memcpy(parent, path, parent_length);
    parent[parent_length] = '\0';
    char *directory = parent_length ? resolve_entry(project, parent, MODE_DIRECTORY) : copy_text(project->root);
    free(parent);
    if (!directory) return false;
    char *destination = join_path(directory, zist_project_basename(path));
    char *pattern = join_path(directory, ".zist-write-XXXXXX");
    free(directory);
    int result = UV_ENOMEM;
    if (destination && pattern) {
        uint64_t mode;
        if (file_mode(destination, false, &mode) && (mode & MODE_TYPE) != MODE_FILE) {
            result = UV_EISDIR;
        } else {
            uv_fs_t request;
            int fd = uv_fs_mkstemp(NULL, &request, pattern, NULL);
            if (fd >= 0) {
                share_file(fd);
                result = write_document(fd, content) ? publish_document(request.path, destination, content, true) : UV_EIO;
                discard_temp(request.path);
            } else {
                result = fd;
            }
            uv_fs_req_cleanup(&request);
        }
    }
    free(pattern);
    free(destination);
    return result >= 0;
}
