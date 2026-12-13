#include "git_model.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Copy a byte span into an owned NUL-terminated string. */
static char *dup_span(const char *data, size_t length)
{
    char *copy = malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, data, length);
    copy[length] = '\0';
    return copy;
}

/** Copy a span, or return NULL for an empty one. */
static char *dup_optional(const char *data, size_t length)
{
    return length ? dup_span(data, length) : NULL;
}

/** Make room for one more element of size in an array that grows geometrically. */
static bool grow(void **items, size_t *capacity, size_t count, size_t size)
{
    if (count < *capacity) return true;
    size_t next = *capacity ? *capacity * 2 : 16;
    void *grown = realloc(*items, next * size);
    if (!grown) return false;
    *items = grown;
    *capacity = next;
    return true;
}

/** Find the next separator in a span, returning its offset or length when absent. */
static size_t span_until(const char *data, size_t length, size_t offset, char separator)
{
    const char *found = offset < length ? memchr(data + offset, separator, length - offset) : NULL;
    return found ? (size_t)(found - data) : length;
}

/** Report whether a span starts with a literal prefix. */
static bool starts_with(const char *data, size_t length, const char *prefix)
{
    size_t size = strlen(prefix);
    return length >= size && !memcmp(data, prefix, size);
}

/** Report whether path is absolute on any supported platform. */
static bool is_absolute(const char *path)
{
    return path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
}

/** Join a folder and a relative path with '/'. */
static char *join(const char *directory, const char *path, size_t length)
{
    size_t base = strlen(directory);
    while (base > 1 && (directory[base - 1] == '/' || directory[base - 1] == '\\')) --base;
    char *joined = malloc(base + length + 2);
    if (!joined) return NULL;
    memcpy(joined, directory, base);
    joined[base] = '/';
    memcpy(joined + base + 1, path, length);
    joined[base + length + 1] = '\0';
    return joined;
}

/** Drop "./" components and fold "dir/.." pairs in a joined path, keeping its root. */
static void fold_dots(char *path)
{
    char *start = path;
    if (path[0] && path[1] == ':') start += 2;
    if (*start == '/' || *start == '\\') ++start;
    char *out = start;
    const char *in = start;
    while (*in) {
        size_t span = strcspn(in, "/\\");
        if (span == 1 && in[0] == '.') {
            /* skip */
        } else if (span == 2 && in[0] == '.' && in[1] == '.' && out > start) {
            --out;
            while (out > start && out[-1] != '/') --out;
        } else {
            if (out != start) *out++ = '/';
            memmove(out, in, span);
            out += span;
        }
        in += span;
        if (*in) ++in;
        if (out > start && out[-1] == '/') --out;
    }
    *out = '\0';
}

bool zist_git_parse_location(const char *data, size_t length, const char *directory, Zist_GitLocation *location)
{
    zist_git_location_clear(location);
    const char *lines[5] = {0};
    size_t sizes[5] = {0}, count = 0, offset = 0;
    while (offset < length && count < 5) {
        size_t end = span_until(data, length, offset, '\n');
        size_t size = end - offset;
        if (size && data[offset + size - 1] == '\r') --size;
        lines[count] = data + offset;
        sizes[count++] = size;
        offset = end + 1;
    }
    if (count < 3 || !sizes[0] || !sizes[1] || !sizes[2]) return false;
    location->root = dup_span(lines[0], sizes[0]);
    location->git_dir = dup_span(lines[1], sizes[1]);
    char *common = dup_span(lines[2], sizes[2]);
    if (common && !is_absolute(common)) {
        char *joined = join(directory, common, sizes[2]);
        free(common);
        common = joined;
    }
    if (common) fold_dots(common);
    location->common_dir = common;
    location->prefix = dup_span(count > 3 ? lines[3] : "", count > 3 ? sizes[3] : 0);
    location->superproject = count > 4 ? dup_optional(lines[4], sizes[4]) : NULL;
    if (!location->root || !location->git_dir || !location->common_dir || !location->prefix ||
        (count > 4 && sizes[4] && !location->superproject)) {
        zist_git_location_clear(location);
        return false;
    }
    /* A linked worktree keeps its own git dir under the shared one's worktrees folder. */
    char *git_dir = dup_span(location->git_dir, strlen(location->git_dir));
    if (git_dir) {
        fold_dots(git_dir);
        location->worktree = strcmp(git_dir, common) != 0;
        free(git_dir);
    }
    return true;
}

/** Return the payload of a space-separated record after skipping fields. */
static const char *after_fields(const char *record, size_t length, size_t fields)
{
    size_t seen = 0;
    for (size_t i = 0; i < length; ++i) {
        if (record[i] == ' ' && ++seen == fields) return record + i + 1;
    }
    return NULL;
}

/** Append a file entry and update the status counts. */
static bool add_file(Zist_GitStatus *status, size_t *capacity, Zist_GitFileKind kind, char staged, char unstaged,
                     const char *path, size_t path_length, const char *original, size_t original_length,
                     const char *submodule)
{
    if (!grow((void **)&status->files, capacity, status->file_count, sizeof(*status->files))) return false;
    Zist_GitFile *file = &status->files[status->file_count];
    *file = (Zist_GitFile){.kind = kind, .staged = staged, .unstaged = unstaged};
    file->path = dup_span(path, path_length);
    file->original = original ? dup_span(original, original_length) : NULL;
    if (!file->path || (original && !file->original)) {
        free(file->path);
        free(file->original);
        return false;
    }
    if (submodule && submodule[0] == 'S') {
        file->submodule = true;
        file->submodule_commit = submodule[1] == 'C';
        file->submodule_modified = submodule[2] == 'M';
        file->submodule_untracked = submodule[3] == 'U';
    }
    ++status->file_count;
    if (kind == ZIST_GIT_UNTRACKED) {
        ++status->untracked;
    } else if (kind == ZIST_GIT_UNMERGED) {
        ++status->conflicted;
    } else {
        if (staged != '.') ++status->staged;
        if (unstaged != '.') ++status->unstaged;
    }
    return true;
}

/** Parse one "# branch." header. */
static bool parse_header(const char *record, size_t length, Zist_GitStatus *status)
{
    if (starts_with(record, length, "# branch.oid ")) {
        const char *value = record + 13;
        size_t size = length - 13;
        if (size == 9 && !memcmp(value, "(initial)", 9)) status->unborn = true;
        else if (!(status->oid = dup_span(value, size))) return false;
    } else if (starts_with(record, length, "# branch.head ")) {
        const char *value = record + 14;
        size_t size = length - 14;
        if (size == 10 && !memcmp(value, "(detached)", 10)) status->detached = true;
        else if (!(status->branch = dup_span(value, size))) return false;
    } else if (starts_with(record, length, "# branch.upstream ")) {
        if (!(status->upstream = dup_span(record + 18, length - 18))) return false;
    } else if (starts_with(record, length, "# branch.ab ")) {
        char numbers[64];
        size_t size = length - 12 < sizeof(numbers) - 1 ? length - 12 : sizeof(numbers) - 1;
        memcpy(numbers, record + 12, size);
        numbers[size] = '\0';
        status->tracking = sscanf(numbers, "+%d -%d", &status->ahead, &status->behind) == 2;
        if (status->behind < 0) status->behind = -status->behind;
    }
    return true;
}

bool zist_git_parse_status(const char *data, size_t length, Zist_GitStatus *status, const char **error)
{
    const char *ignored;
    if (!error) error = &ignored;
    zist_git_status_clear(status);
    size_t capacity = 0, offset = 0;
    *error = "Could not read Git status";
    while (offset < length) {
        size_t end = span_until(data, length, offset, '\0');
        const char *record = data + offset;
        size_t size = end - offset;
        offset = end + 1;
        if (!size) continue;
        bool ok = true;
        if (record[0] == '#') {
            ok = parse_header(record, size, status);
        } else if (record[0] == '?' && size > 2) {
            ok = add_file(status, &capacity, ZIST_GIT_UNTRACKED, '?', '?', record + 2, size - 2, NULL, 0, NULL);
        } else if (record[0] == '!') {
            continue;
        } else if ((record[0] == '1' || record[0] == '2' || record[0] == 'u') && size > 5 && record[1] == ' ') {
            size_t fields = record[0] == '1' ? 8 : record[0] == '2' ? 9 : 10;
            const char *path = after_fields(record, size, fields);
            const char *submodule = after_fields(record, size, 2);
            if (!path || !submodule || path >= record + size) {
                *error = "Git reported a status record Zist does not understand";
                zist_git_status_clear(status);
                return false;
            }
            const char *original = NULL;
            size_t original_length = 0;
            Zist_GitFileKind kind = ZIST_GIT_CHANGED;
            if (record[0] == '2') {
                kind = ZIST_GIT_RENAMED;
                if (offset >= length) {
                    *error = "Git status ended inside a rename record";
                    zist_git_status_clear(status);
                    return false;
                }
                size_t next = span_until(data, length, offset, '\0');
                original = data + offset;
                original_length = next - offset;
                offset = next + 1;
            } else if (record[0] == 'u') {
                kind = ZIST_GIT_UNMERGED;
            }
            ok = add_file(status, &capacity, kind, record[2], record[3], path, (size_t)(record + size - path),
                          original, original_length, submodule);
        } else {
            *error = "Git reported a status record Zist does not understand";
            zist_git_status_clear(status);
            return false;
        }
        if (!ok) {
            *error = "Out of memory while reading Git status";
            zist_git_status_clear(status);
            return false;
        }
    }
    *error = NULL;
    return true;
}

/** Split a record into separator-delimited fields; returns the field count found. */
static size_t split_fields(const char *record, size_t length, char separator, const char **fields, size_t *sizes,
                           size_t limit)
{
    size_t count = 0, offset = 0;
    while (count < limit) {
        size_t end = span_until(record, length, offset, separator);
        fields[count] = record + offset;
        sizes[count++] = end - offset;
        if (end >= length) break;
        offset = end + 1;
    }
    return count;
}

bool zist_git_parse_branches(const char *data, size_t length, Zist_GitSnapshot *snapshot)
{
    size_t capacity = snapshot->branch_count, offset = 0;
    while (offset < length) {
        size_t end = span_until(data, length, offset, '\n');
        const char *fields[7];
        size_t sizes[7];
        size_t count = split_fields(data + offset, end - offset, '\0', fields, sizes, 7);
        offset = end + 1;
        if (count < 7) continue;
        bool remote = starts_with(fields[1], sizes[1], "refs/remotes/");
        if (remote && sizes[2] >= 5 && !memcmp(fields[2] + sizes[2] - 5, "/HEAD", 5)) continue;
        if (remote && sizes[2] && memchr(fields[2], '/', sizes[2]) == NULL) continue;
        if (!grow((void **)&snapshot->branches, &capacity, snapshot->branch_count, sizeof(*snapshot->branches))) {
            return false;
        }
        Zist_GitBranch *branch = &snapshot->branches[snapshot->branch_count];
        *branch = (Zist_GitBranch){
            .current = sizes[0] && fields[0][0] == '*', .remote = remote,
            .name = dup_span(fields[2], sizes[2]), .upstream = dup_optional(fields[3], sizes[3]),
            .track = dup_optional(fields[4], sizes[4]), .oid = dup_optional(fields[5], sizes[5]),
            .subject = dup_span(fields[6], sizes[6]),
        };
        if (!branch->name || !branch->subject) {
            free(branch->name);
            free(branch->upstream);
            free(branch->track);
            free(branch->oid);
            free(branch->subject);
            return false;
        }
        ++snapshot->branch_count;
    }
    return true;
}

bool zist_git_parse_remotes(const char *data, size_t length, Zist_GitSnapshot *snapshot)
{
    size_t capacity = snapshot->remote_count, offset = 0;
    while (offset < length) {
        size_t end = span_until(data, length, offset, '\n');
        const char *line = data + offset;
        size_t size = end - offset;
        offset = end + 1;
        if (size && line[size - 1] == '\r') --size;
        size_t tab = span_until(line, size, 0, '\t');
        if (tab >= size) continue;
        const char *url = line + tab + 1;
        size_t url_length = size - tab - 1;
        bool push = url_length >= 7 && !memcmp(url + url_length - 7, " (push)", 7);
        bool fetch = url_length >= 8 && !memcmp(url + url_length - 8, " (fetch)", 8);
        if (!push && !fetch) continue;
        url_length -= push ? 7 : 8;
        Zist_GitRemote *remote = NULL;
        for (size_t i = 0; i < snapshot->remote_count; ++i) {
            if (strlen(snapshot->remotes[i].name) == tab && !memcmp(snapshot->remotes[i].name, line, tab)) {
                remote = &snapshot->remotes[i];
            }
        }
        if (!remote) {
            if (!grow((void **)&snapshot->remotes, &capacity, snapshot->remote_count, sizeof(*snapshot->remotes))) {
                return false;
            }
            remote = &snapshot->remotes[snapshot->remote_count];
            *remote = (Zist_GitRemote){.name = dup_span(line, tab)};
            if (!remote->name) return false;
            ++snapshot->remote_count;
        }
        char **target = push ? &remote->push_url : &remote->fetch_url;
        if (!*target && !(*target = dup_span(url, url_length))) return false;
    }
    return true;
}

bool zist_git_parse_stashes(const char *data, size_t length, Zist_GitSnapshot *snapshot)
{
    size_t capacity = snapshot->stash_count, offset = 0;
    while (offset < length) {
        size_t end = span_until(data, length, offset, '\n');
        const char *fields[3];
        size_t sizes[3];
        size_t count = split_fields(data + offset, end - offset, '\x1f', fields, sizes, 3);
        offset = end + 1;
        if (count < 3 || !sizes[0]) continue;
        if (!grow((void **)&snapshot->stashes, &capacity, snapshot->stash_count, sizeof(*snapshot->stashes))) {
            return false;
        }
        Zist_GitStash *stash = &snapshot->stashes[snapshot->stash_count];
        *stash = (Zist_GitStash){.ref = dup_span(fields[0], sizes[0]), .date = dup_span(fields[1], sizes[1]),
                                 .message = dup_span(fields[2], sizes[2])};
        if (!stash->ref || !stash->date || !stash->message) {
            free(stash->ref);
            free(stash->date);
            free(stash->message);
            return false;
        }
        ++snapshot->stash_count;
    }
    return true;
}

bool zist_git_parse_log(const char *data, size_t length, Zist_GitSnapshot *snapshot)
{
    size_t capacity = snapshot->commit_count, offset = 0;
    while (offset < length) {
        size_t end = span_until(data, length, offset, '\0');
        const char *record = data + offset;
        size_t size = end - offset;
        offset = end + 1;
        while (size && (record[0] == '\n' || record[0] == '\r')) {
            ++record;
            --size;
        }
        const char *fields[6];
        size_t sizes[6];
        if (!size || split_fields(record, size, '\x1f', fields, sizes, 6) < 6) continue;
        if (!grow((void **)&snapshot->commits, &capacity, snapshot->commit_count, sizeof(*snapshot->commits))) {
            return false;
        }
        Zist_GitCommit *commit = &snapshot->commits[snapshot->commit_count];
        *commit = (Zist_GitCommit){
            .hash = dup_span(fields[0], sizes[0]), .short_hash = dup_span(fields[1], sizes[1]),
            .author = dup_span(fields[2], sizes[2]), .date = dup_span(fields[3], sizes[3]),
            .refs = dup_optional(fields[4], sizes[4]), .subject = dup_span(fields[5], sizes[5]),
        };
        if (!commit->hash || !commit->short_hash || !commit->author || !commit->date || !commit->subject) {
            free(commit->hash);
            free(commit->short_hash);
            free(commit->author);
            free(commit->date);
            free(commit->refs);
            free(commit->subject);
            return false;
        }
        ++snapshot->commit_count;
    }
    return true;
}

/** One parsed `submodule status` line. */
typedef struct {
    char flag;
    const char *hash, *path, *describe;
    size_t hash_length, path_length, describe_length;
} StatusLine;

/** Parse "<flag><hash> <path>[ (<describe>)]". */
static bool parse_submodule_line(const char *line, size_t length, StatusLine *parsed)
{
    if (length < 4) return false;
    *parsed = (StatusLine){.flag = line[0], .hash = line + 1};
    size_t space = span_until(line, length, 1, ' ');
    if (space >= length) return false;
    parsed->hash_length = space - 1;
    parsed->path = line + space + 1;
    parsed->path_length = length - space - 1;
    if (parsed->hash_length < 7 || !parsed->path_length) return false;
    /* The describe suffix is the last " (" before a closing parenthesis; describe output never contains one. */
    if (parsed->path[parsed->path_length - 1] == ')') {
        for (size_t i = parsed->path_length - 1; i > 1; --i) {
            if (parsed->path[i - 1] == '(' && parsed->path[i - 2] == ' ') {
                parsed->describe = parsed->path + i;
                parsed->describe_length = parsed->path_length - i - 1;
                parsed->path_length = i - 2;
                break;
            }
        }
    }
    return parsed->path_length > 0;
}

/** Report whether a hash is all zeros, as Git prints for a missing commit. */
static bool zero_hash(const char *hash, size_t length)
{
    for (size_t i = 0; i < length; ++i) if (hash[i] != '0') return false;
    return true;
}

bool zist_git_parse_submodules(const char *working, size_t working_length, const char *cached,
                               size_t cached_length, Zist_GitSnapshot *snapshot, const char **error)
{
    const char *ignored;
    if (!error) error = &ignored;
    size_t capacity = snapshot->submodule_count, offset = 0;
    while (offset < working_length) {
        size_t end = span_until(working, working_length, offset, '\n');
        const char *line = working + offset;
        size_t size = end - offset;
        offset = end + 1;
        if (size && line[size - 1] == '\r') --size;
        if (!size) continue;
        StatusLine parsed;
        if (!parse_submodule_line(line, size, &parsed) || !strchr(" -+U", parsed.flag)) {
            *error = "Git reported a submodule status Zist does not understand";
            return false;
        }
        if (!grow((void **)&snapshot->submodules, &capacity, snapshot->submodule_count,
                  sizeof(*snapshot->submodules))) {
            *error = "Out of memory while reading submodules";
            return false;
        }
        Zist_GitSubmodule *submodule = &snapshot->submodules[snapshot->submodule_count];
        *submodule = (Zist_GitSubmodule){.parent = ZIST_GIT_NO_PARENT, .path = dup_span(parsed.path, parsed.path_length)};
        if (!submodule->path) return false;
        ++snapshot->submodule_count;
        switch (parsed.flag) {
        case '-': submodule->state = ZIST_GIT_SUBMODULE_UNINITIALIZED; break;
        case '+': submodule->state = ZIST_GIT_SUBMODULE_CHANGED; break;
        case 'U': submodule->state = ZIST_GIT_SUBMODULE_CONFLICT; break;
        default: submodule->state = ZIST_GIT_SUBMODULE_CLEAN; break;
        }
        bool known = !zero_hash(parsed.hash, parsed.hash_length);
        if (submodule->state == ZIST_GIT_SUBMODULE_UNINITIALIZED) {
            if (known) submodule->recorded = dup_span(parsed.hash, parsed.hash_length);
        } else if (known) {
            submodule->checked_out = dup_span(parsed.hash, parsed.hash_length);
            if (submodule->state == ZIST_GIT_SUBMODULE_CLEAN) {
                submodule->recorded = dup_span(parsed.hash, parsed.hash_length);
            }
        }
        if (parsed.describe_length) submodule->describe = dup_span(parsed.describe, parsed.describe_length);
    }
    /* The cached listing gives the recorded commit for submodules checked out elsewhere. */
    offset = 0;
    while (cached && offset < cached_length) {
        size_t end = span_until(cached, cached_length, offset, '\n');
        const char *line = cached + offset;
        size_t size = end - offset;
        offset = end + 1;
        if (size && line[size - 1] == '\r') --size;
        StatusLine parsed;
        if (!size || !parse_submodule_line(line, size, &parsed) || zero_hash(parsed.hash, parsed.hash_length)) continue;
        for (size_t i = 0; i < snapshot->submodule_count; ++i) {
            Zist_GitSubmodule *submodule = &snapshot->submodules[i];
            if (submodule->recorded || strlen(submodule->path) != parsed.path_length ||
                memcmp(submodule->path, parsed.path, parsed.path_length)) continue;
            submodule->recorded = dup_span(parsed.hash, parsed.hash_length);
        }
    }
    for (size_t i = 0; i < snapshot->submodule_count; ++i) {
        Zist_GitSubmodule *submodule = &snapshot->submodules[i];
        size_t best = 0;
        for (size_t j = 0; j < snapshot->submodule_count; ++j) {
            const char *candidate = snapshot->submodules[j].path;
            size_t length = strlen(candidate);
            if (i != j && length > best && !strncmp(submodule->path, candidate, length) &&
                submodule->path[length] == '/') {
                best = length;
                submodule->parent = (int)j;
            }
        }
    }
    for (size_t i = 0; i < snapshot->submodule_count; ++i) {
        Zist_GitSubmodule *submodule = &snapshot->submodules[i];
        for (int parent = submodule->parent; parent != ZIST_GIT_NO_PARENT; parent = snapshot->submodules[parent].parent) {
            ++submodule->depth;
            if (submodule->depth > snapshot->submodule_count) break;
        }
        if (submodule->parent != ZIST_GIT_NO_PARENT) snapshot->submodules[submodule->parent].has_children = true;
    }
    *error = NULL;
    return true;
}

const char *zist_git_submodule_relative(const Zist_GitSnapshot *snapshot, size_t index)
{
    const Zist_GitSubmodule *submodule = &snapshot->submodules[index];
    if (submodule->parent == ZIST_GIT_NO_PARENT) return submodule->path;
    return submodule->path + strlen(snapshot->submodules[submodule->parent].path) + 1;
}

/** One .gitmodules section collected from git config output. */
typedef struct {
    char *name, *path, *url, *branch;
} ModuleConfig;

void zist_git_apply_gitmodules(const char *data, size_t length, int parent, Zist_GitSnapshot *snapshot)
{
    ModuleConfig *modules = NULL;
    size_t count = 0, capacity = 0, offset = 0;
    while (offset < length) {
        size_t end = span_until(data, length, offset, '\0');
        const char *entry = data + offset;
        size_t size = end - offset;
        offset = end + 1;
        size_t newline = span_until(entry, size, 0, '\n');
        if (newline >= size || !starts_with(entry, newline, "submodule.")) continue;
        const char *key = entry + 10;
        size_t key_length = newline - 10;
        const char *dot = NULL;
        for (size_t i = key_length; i > 0; --i) {
            if (key[i - 1] == '.') {
                dot = key + i - 1;
                break;
            }
        }
        if (!dot || dot == key) continue;
        size_t name_length = (size_t)(dot - key);
        const char *field = dot + 1;
        size_t field_length = key_length - name_length - 1;
        ModuleConfig *module = NULL;
        for (size_t i = 0; i < count; ++i) {
            if (strlen(modules[i].name) == name_length && !memcmp(modules[i].name, key, name_length)) module = &modules[i];
        }
        if (!module) {
            if (!grow((void **)&modules, &capacity, count, sizeof(*modules))) break;
            module = &modules[count];
            *module = (ModuleConfig){.name = dup_span(key, name_length)};
            if (!module->name) break;
            ++count;
        }
        char **target = field_length == 4 && !memcmp(field, "path", 4) ? &module->path :
                        field_length == 3 && !memcmp(field, "url", 3) ? &module->url :
                        field_length == 6 && !memcmp(field, "branch", 6) ? &module->branch : NULL;
        if (target && !*target) *target = dup_span(entry + newline + 1, size - newline - 1);
    }
    for (size_t i = 0; i < snapshot->submodule_count; ++i) {
        Zist_GitSubmodule *submodule = &snapshot->submodules[i];
        if (submodule->parent != parent) continue;
        const char *relative = zist_git_submodule_relative(snapshot, i);
        for (size_t j = 0; j < count; ++j) {
            if (!modules[j].path || strcmp(modules[j].path, relative)) continue;
            free(submodule->name);
            free(submodule->url);
            free(submodule->tracking_branch);
            submodule->name = modules[j].name;
            submodule->url = modules[j].url;
            submodule->tracking_branch = modules[j].branch;
            modules[j].name = modules[j].url = modules[j].branch = NULL;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        free(modules[i].name);
        free(modules[i].path);
        free(modules[i].url);
        free(modules[i].branch);
    }
    free(modules);
}

void zist_git_apply_submodule_status(const Zist_GitStatus *status, int parent, Zist_GitSnapshot *snapshot)
{
    for (size_t i = 0; i < snapshot->submodule_count; ++i) {
        Zist_GitSubmodule *submodule = &snapshot->submodules[i];
        if (submodule->parent != parent) continue;
        const char *relative = zist_git_submodule_relative(snapshot, i);
        for (size_t j = 0; j < status->file_count; ++j) {
            const Zist_GitFile *file = &status->files[j];
            if (!file->submodule || strcmp(file->path, relative)) continue;
            submodule->modified = file->submodule_modified;
            submodule->untracked = file->submodule_untracked;
            if (file->kind == ZIST_GIT_UNMERGED) submodule->state = ZIST_GIT_SUBMODULE_CONFLICT;
        }
    }
}

/** Read the first line of a small file into an owned string. */
static char *read_line(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    char buffer[4096];
    char *line = fgets(buffer, sizeof(buffer), file) ? buffer : NULL;
    fclose(file);
    if (!line) return NULL;
    line[strcspn(line, "\r\n")] = '\0';
    return dup_span(line, strlen(line));
}

void zist_git_read_head(const char *directory, char **branch, bool *detached)
{
    *branch = NULL;
    *detached = false;
    char *dot_git = join(directory, ".git", 4);
    char *pointer = dot_git ? read_line(dot_git) : NULL;
    char *git_dir = NULL;
    if (pointer && !strncmp(pointer, "gitdir: ", 8)) {
        const char *target = pointer + 8;
        git_dir = is_absolute(target) ? dup_span(target, strlen(target)) : join(directory, target, strlen(target));
    } else if (dot_git) {
        git_dir = dup_span(dot_git, strlen(dot_git));
    }
    char *head_path = git_dir ? join(git_dir, "HEAD", 4) : NULL;
    char *head = head_path ? read_line(head_path) : NULL;
    if (head && !strncmp(head, "ref: refs/heads/", 16)) {
        *branch = dup_span(head + 16, strlen(head + 16));
    } else if (head && head[0] && strncmp(head, "ref: ", 5)) {
        *detached = true;
    }
    free(head);
    free(head_path);
    free(git_dir);
    free(pointer);
    free(dot_git);
}

/** Report whether a file exists below git_dir. */
static bool has_file(const char *git_dir, const char *name)
{
    char *path = join(git_dir, name, strlen(name));
    FILE *file = path ? fopen(path, "rb") : NULL;
    free(path);
    if (file) fclose(file);
    return file != NULL;
}

Zist_GitOperation zist_git_detect_operation(const char *git_dir)
{
    if (!git_dir) return ZIST_GIT_IDLE;
    if (has_file(git_dir, "rebase-merge/head-name")) return ZIST_GIT_REBASING;
    if (has_file(git_dir, "rebase-apply/rebasing")) return ZIST_GIT_REBASING;
    if (has_file(git_dir, "rebase-apply/applying")) return ZIST_GIT_APPLYING;
    if (has_file(git_dir, "MERGE_HEAD")) return ZIST_GIT_MERGING;
    if (has_file(git_dir, "CHERRY_PICK_HEAD")) return ZIST_GIT_CHERRY_PICKING;
    if (has_file(git_dir, "REVERT_HEAD")) return ZIST_GIT_REVERTING;
    if (has_file(git_dir, "BISECT_LOG")) return ZIST_GIT_BISECTING;
    return ZIST_GIT_IDLE;
}

/** Return the length of a valid UTF-8 sequence at text, or 0. */
static size_t utf8_sequence(const unsigned char *text, size_t length)
{
    unsigned char c = text[0];
    if (c < 0x80) return 1;
    size_t size = c >= 0xC2 && c <= 0xDF ? 2 : c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
    if (!size || size > length) return 0;
    for (size_t i = 1; i < size; ++i) if ((text[i] & 0xC0) != 0x80) return 0;
    if (c == 0xE0 && text[1] < 0xA0) return 0;
    if (c == 0xED && text[1] > 0x9F) return 0;
    if (c == 0xF0 && text[1] < 0x90) return 0;
    if (c == 0xF4 && text[1] > 0x8F) return 0;
    return size;
}

char *zist_git_clean_text(const char *data, size_t length, size_t *clean_length)
{
    char *clean = malloc(length * 3 + 1);
    if (!clean) return NULL;
    size_t out = 0;
    const unsigned char *bytes = (const unsigned char *)data;
    for (size_t i = 0; i < length;) {
        if (bytes[i] == '\r') {
            ++i;
        } else if (bytes[i] == '\0') {
            clean[out++] = ' ';
            ++i;
        } else {
            size_t size = utf8_sequence(bytes + i, length - i);
            if (size) {
                memcpy(clean + out, data + i, size);
                out += size;
                i += size;
            } else {
                memcpy(clean + out, "\xEF\xBF\xBD", 3);
                out += 3;
                ++i;
            }
        }
    }
    clean[out] = '\0';
    if (clean_length) *clean_length = out;
    return clean;
}

void zist_git_status_clear(Zist_GitStatus *status)
{
    for (size_t i = 0; i < status->file_count; ++i) {
        free(status->files[i].path);
        free(status->files[i].original);
    }
    free(status->files);
    free(status->branch);
    free(status->oid);
    free(status->upstream);
    *status = (Zist_GitStatus){0};
}

void zist_git_location_clear(Zist_GitLocation *location)
{
    free(location->root);
    free(location->git_dir);
    free(location->common_dir);
    free(location->prefix);
    free(location->superproject);
    *location = (Zist_GitLocation){0};
}

void zist_git_snapshot_clear(Zist_GitSnapshot *snapshot)
{
    zist_git_location_clear(&snapshot->location);
    zist_git_status_clear(&snapshot->status);
    for (size_t i = 0; i < snapshot->branch_count; ++i) {
        Zist_GitBranch *branch = &snapshot->branches[i];
        free(branch->name);
        free(branch->upstream);
        free(branch->track);
        free(branch->oid);
        free(branch->subject);
    }
    for (size_t i = 0; i < snapshot->remote_count; ++i) {
        free(snapshot->remotes[i].name);
        free(snapshot->remotes[i].fetch_url);
        free(snapshot->remotes[i].push_url);
    }
    for (size_t i = 0; i < snapshot->stash_count; ++i) {
        free(snapshot->stashes[i].ref);
        free(snapshot->stashes[i].message);
        free(snapshot->stashes[i].date);
    }
    for (size_t i = 0; i < snapshot->commit_count; ++i) {
        Zist_GitCommit *commit = &snapshot->commits[i];
        free(commit->hash);
        free(commit->short_hash);
        free(commit->author);
        free(commit->date);
        free(commit->refs);
        free(commit->subject);
    }
    for (size_t i = 0; i < snapshot->submodule_count; ++i) {
        Zist_GitSubmodule *submodule = &snapshot->submodules[i];
        free(submodule->path);
        free(submodule->name);
        free(submodule->url);
        free(submodule->tracking_branch);
        free(submodule->recorded);
        free(submodule->checked_out);
        free(submodule->describe);
        free(submodule->branch);
    }
    free(snapshot->branches);
    free(snapshot->remotes);
    free(snapshot->stashes);
    free(snapshot->commits);
    free(snapshot->submodules);
    *snapshot = (Zist_GitSnapshot){0};
}
