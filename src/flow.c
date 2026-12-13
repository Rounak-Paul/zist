#include "flow.h"
#include "agent_discovery.h"

#include <miniz.h>
#include <uv.h>
#include <yyjson.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef _WIN32
#define MODE_TYPE _S_IFMT
#define MODE_FILE _S_IFREG
#define MODE_DIRECTORY _S_IFDIR
#else
#define MODE_TYPE S_IFMT
#define MODE_FILE S_IFREG
#define MODE_DIRECTORY S_IFDIR
#endif

enum { COPY_DEPTH_LIMIT = 16, SUMMARY_LIMIT = 256, COPY_SUFFIX_LIMIT = 99 };
/* Bounds on an exported flow archive, so a hostile or damaged file cannot exhaust memory or disk. */
enum {
    ARCHIVE_ENTRY_LIMIT = 4000, ARCHIVE_PATH_LIMIT = 240,
    ARCHIVE_FILE_LIMIT = 8 * 1024 * 1024, ARCHIVE_TOTAL_LIMIT = 64 * 1024 * 1024,
    ARCHIVE_SIZE_LIMIT = 48 * 1024 * 1024
};
static const char default_name[] = "Default";
static const char state_file[] = ".zist/state.json";
static const char flow_extension[] = ".zf";

typedef struct {
    Zist_FlowObserver observer;
    void *context;
} Observer;

struct Zist_FlowStore {
    Zist_Project home, flows;
    Ca_DynArray entries, observers;
    char *active;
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

/** Join path components with '/', which libuv accepts on every platform. */
static char *join(const char *parent, const char *child)
{
    size_t parent_length = strlen(parent), child_length = strlen(child);
    bool separator = parent_length && parent[parent_length - 1] != '/' && parent[parent_length - 1] != '\\';
    char *path = malloc(parent_length + separator + child_length + 1);
    if (!path) return NULL;
    memcpy(path, parent, parent_length);
    if (separator) path[parent_length] = '/';
    memcpy(path + parent_length + separator, child, child_length + 1);
    return path;
}

/** Return the catalog-relative path of a flow's document, "<name>/<name>.zf". */
static char *document_path(const char *name)
{
    size_t length = strlen(name);
    char *path = malloc(length * 2 + sizeof(flow_extension) + 1);
    if (path) snprintf(path, length * 2 + sizeof(flow_extension) + 1, "%s/%s%s", name, name, flow_extension);
    return path;
}

/** Report whether a path exists without following a final symbolic link. */
static bool exists(const char *path)
{
    uv_fs_t request;
    int result = uv_fs_lstat(NULL, &request, path, NULL);
    uv_fs_req_cleanup(&request);
    return result >= 0;
}

/** Report whether two existing paths name the same folder, as a case-only rename does on many file systems. */
static bool same_path(const char *a, const char *b)
{
    uv_fs_t first, second;
    bool found = uv_fs_stat(NULL, &first, a, NULL) >= 0;
    found = uv_fs_stat(NULL, &second, b, NULL) >= 0 && found;
    bool same = found && first.statbuf.st_dev == second.statbuf.st_dev && first.statbuf.st_ino == second.statbuf.st_ino;
    uv_fs_req_cleanup(&first);
    uv_fs_req_cleanup(&second);
    return same;
}

/** Rename a path, returning the libuv result. */
static int move_path(const char *from, const char *to)
{
    uv_fs_t request;
    int result = uv_fs_rename(NULL, &request, from, to, NULL);
    uv_fs_req_cleanup(&request);
    return result;
}

/** Validate a flow name for use as a portable folder and file stem. */
static bool valid_flow_name(const char *name)
{
    return name && strlen(name) <= ZIST_FLOW_NAME_LIMIT && zist_project_valid_name(name);
}

/** Notify every observer of a catalog event. */
static void emit(Zist_FlowStore *store, Zist_FlowEventType type, const char *name, const char *previous)
{
    const Zist_FlowEvent event = {.type = type, .name = name, .previous = previous};
    const Observer *observers = store->observers.data;
    for (size_t i = 0; i < store->observers.count; ++i) observers[i].observer(&event, observers[i].context);
}

/** Release the catalog entries. */
static void clear_entries(Zist_FlowStore *store)
{
    Zist_FlowInfo *entries = store->entries.data;
    for (size_t i = 0; i < store->entries.count; ++i) {
        free(entries[i].name);
        free(entries[i].summary);
    }
    ca_dyn_array_clear(&store->entries);
}

/** Summarize a flow document as its agent chain, or explain why it cannot be used. */
static void summarize(Zist_FlowInfo *info, const char *json)
{
    Zist_Workflow workflow;
    zist_workflow_init(&workflow);
    char summary[SUMMARY_LIMIT];
    info->readable = zist_workflow_parse(&workflow, json);
    info->agents = info->readable ? zist_workflow_describe(&workflow, summary, sizeof(summary)) : 0;
    const char *text = !info->readable ? "This flow file could not be read" : info->agents ? summary : "No agents yet";
    free(info->summary);
    info->summary = copy_text(text);
    zist_workflow_destroy(&workflow);
}

/** Order catalog entries by name. */
static int compare_entries(const void *a, const void *b)
{
    return zist_project_compare_names(((const Zist_FlowInfo *)a)->name, ((const Zist_FlowInfo *)b)->name);
}

/** Rebuild the sorted catalog from folders holding a matching .zf document. */
static bool scan(Zist_FlowStore *store)
{
    clear_entries(store);
    uv_fs_t request;
    int result = uv_fs_scandir(NULL, &request, store->flows.root, 0, NULL);
    if (result < 0) {
        uv_fs_req_cleanup(&request);
        return false;
    }
    bool complete = true;
    uv_dirent_t entry;
    while (uv_fs_scandir_next(&request, &entry) != UV_EOF) {
        if (entry.name[0] == '.' || !valid_flow_name(entry.name)) continue;
        char *path = document_path(entry.name);
        char *file = path ? zist_project_resolve_file(&store->flows, path) : NULL;
        char *json = file ? zist_project_read_data(&store->flows, path) : NULL;
        free(path);
        if (!file) continue;
        free(file);
        Zist_FlowInfo info = {.name = copy_text(entry.name)};
        summarize(&info, json);
        free(json);
        if (!info.name || !info.summary || !ca_dyn_array_push(&store->entries, &info)) {
            free(info.name);
            free(info.summary);
            complete = false;
            break;
        }
    }
    uv_fs_req_cleanup(&request);
    if (store->entries.count > 1) {
        qsort(store->entries.data, store->entries.count, sizeof(Zist_FlowInfo), compare_entries);
    }
    return complete;
}

/** Persist the active flow's name in ~/.zist/state.json. */
static bool save_active(const Zist_FlowStore *store)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    char *json = NULL;
    if (root) {
        yyjson_mut_doc_set_root(doc, root);
        if (yyjson_mut_obj_add_uint(doc, root, "version", 1) &&
            yyjson_mut_obj_add_str(doc, root, "activeFlow", store->active)) {
            json = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, NULL);
        }
    }
    yyjson_mut_doc_free(doc);
    bool saved = json && zist_project_write_data(&store->home, state_file, json);
    free(json);
    return saved;
}

/** Load the remembered active flow's name, or NULL. */
static char *load_active(const Zist_FlowStore *store)
{
    char *json = zist_project_read_data(&store->home, state_file);
    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    char *name = copy_text(yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(doc), "activeFlow")));
    yyjson_doc_free(doc);
    free(json);
    return name;
}

/** Set the active name without notifying observers. */
static bool set_active(Zist_FlowStore *store, const char *name)
{
    char *copy = copy_text(name);
    if (!copy) return false;
    free(store->active);
    store->active = copy;
    save_active(store);
    return true;
}

/** Serialize a new flow wired to the first installed agent, preferring Claude Code. */
static char *default_document(void)
{
    Zist_AgentProvider provider = ZIST_PROVIDER_CLAUDE;
    Zist_AgentLocation location;
    if (zist_locate_agent(ZIST_PROVIDER_CLAUDE, &location)) {
        free(location.executable);
    } else if (zist_locate_agent(ZIST_PROVIDER_CODEX, &location)) {
        free(location.executable);
        provider = ZIST_PROVIDER_CODEX;
    }
    Zist_Workflow workflow;
    zist_workflow_init(&workflow);
    char *json = zist_workflow_default(&workflow, provider) ? zist_workflow_serialize(&workflow) : NULL;
    zist_workflow_destroy(&workflow);
    return json;
}

static const char implementation_name[] = "Implementation";

static const struct {
    const char *path, *content;
} implementation_instructions[] = {
    {"instructions/plan.md",
     "# Planner\n\n"
     "You are the planning stage of a three-stage pipeline: plan, implement, review. You may only read the project.\n\n"
     "1. Work out what the user's message asks for. Read the relevant code before deciding anything.\n"
     "2. If the request is ambiguous, state the assumption you made instead of asking a question.\n"
     "3. Reply with a plan the implementer can follow without further context:\n"
     "   - Goal: one or two sentences.\n"
     "   - Files to change or create, with what changes in each.\n"
     "   - Ordered steps, including edge cases, error handling, and tests to add or run.\n"
     "   - Risks and anything that must not be touched.\n\n"
     "Do not write the implementation. Keep the plan concrete and as small as the task allows.\n"},
    {"instructions/implement.md",
     "# Implementer\n\n"
     "You are the implementation stage of a three-stage pipeline: plan, implement, review.\n\n"
     "Your prompt holds the user's original request, followed by the planner's plan. Carry out the plan in the "
     "project: make the edits, follow the surrounding code's conventions, and run the build or tests when they "
     "exist. If the plan conflicts with the code you find, prefer the user's request and say what you changed.\n\n"
     "Finish with a short report: files changed, commands run and their results, and anything left undone.\n"},
    {"instructions/review.md",
     "# Reviewer\n\n"
     "You are the final stage of a three-stage pipeline: plan, implement, review. You may only read the project.\n\n"
     "Your prompt holds the user's request, the plan, and the implementer's report. Inspect the actual changes "
     "(for example with git diff) rather than trusting the report. Check that:\n"
     "- the request is fully satisfied and the plan was followed;\n"
     "- the code is correct and free of bugs, including edge cases, error paths, and resource leaks;\n"
     "- the approach is sound and not needlessly complex or slow;\n"
     "- builds and tests were run and pass, or say what could not be verified.\n\n"
     "Reply with a verdict: APPROVED, or CHANGES NEEDED followed by a list of concrete problems, each with the file "
     "and line. Do not modify any files.\n"},
};

/** Build the plan (Codex) → implement (Claude) → review (Codex) pipeline. */
static bool implementation_workflow(Zist_Workflow *workflow)
{
    zist_workflow_clear(workflow);
    Zist_WorkflowNode *chat = zist_workflow_add(workflow, ZIST_NODE_CHAT, 40, 200, NULL, NULL);
    if (!chat) return false;
    char chat_key[ZIST_NODE_KEY_SIZE];
    snprintf(chat_key, sizeof(chat_key), "%s", chat->key);

    char keys[8][ZIST_NODE_KEY_SIZE];
    static const struct {
        Zist_NodeKind kind;
        float x, y;
        const char *title, *source;
        Zist_AgentProvider provider;
        Zist_AgentAccess access;
    } plan[] = {
        {ZIST_NODE_DOCUMENT, 300, 0, "Plan instructions", "instructions/plan.md", 0, 0},
        {ZIST_NODE_AGENT, 300, 200, "Planner", NULL, ZIST_PROVIDER_CODEX, ZIST_ACCESS_READ},
        {ZIST_NODE_CONCAT, 560, 200, "Request + plan", NULL, 0, 0},
        {ZIST_NODE_DOCUMENT, 820, 0, "Implement instructions", "instructions/implement.md", 0, 0},
        {ZIST_NODE_AGENT, 820, 200, "Implementer", NULL, ZIST_PROVIDER_CLAUDE, ZIST_ACCESS_EDIT},
        {ZIST_NODE_CONCAT, 1080, 200, "Plan + result", NULL, 0, 0},
        {ZIST_NODE_DOCUMENT, 1340, 0, "Review instructions", "instructions/review.md", 0, 0},
        {ZIST_NODE_AGENT, 1340, 200, "Reviewer", NULL, ZIST_PROVIDER_CODEX, ZIST_ACCESS_READ},
    };
    for (size_t i = 0; i < 8; ++i) {
        Zist_WorkflowNode *node = zist_workflow_add(workflow, plan[i].kind, plan[i].x, plan[i].y, plan[i].title,
                                                    plan[i].source);
        if (!node) return false;
        if (plan[i].kind == ZIST_NODE_AGENT) {
            node->agent.provider = plan[i].provider;
            node->agent.access = plan[i].access;
        }
        snprintf(keys[i], sizeof(keys[i]), "%s", node->key);
    }
    enum { PLAN_DOC, PLANNER, REQUEST_PLAN, IMPL_DOC, IMPLEMENTER, PLAN_RESULT, REVIEW_DOC, REVIEWER };
    const struct {
        const char *from, *to;
        int input;
    } links[] = {
        {chat_key, keys[PLANNER], ZIST_AGENT_PROMPT},
        {keys[PLAN_DOC], keys[PLANNER], ZIST_AGENT_INSTRUCTIONS},
        {chat_key, keys[REQUEST_PLAN], 0},
        {keys[PLANNER], keys[REQUEST_PLAN], 1},
        {keys[REQUEST_PLAN], keys[IMPLEMENTER], ZIST_AGENT_PROMPT},
        {keys[IMPL_DOC], keys[IMPLEMENTER], ZIST_AGENT_INSTRUCTIONS},
        {keys[REQUEST_PLAN], keys[PLAN_RESULT], 0},
        {keys[IMPLEMENTER], keys[PLAN_RESULT], 1},
        {keys[PLAN_RESULT], keys[REVIEWER], ZIST_AGENT_PROMPT},
        {keys[REVIEW_DOC], keys[REVIEWER], ZIST_AGENT_INSTRUCTIONS},
    };
    for (size_t i = 0; i < sizeof(links) / sizeof(links[0]); ++i)
        if (!zist_workflow_rewire(workflow, links[i].from, links[i].to, links[i].input, NULL, 0)) return false;
    return true;
}

static char *implementation_document(void)
{
    Zist_Workflow workflow;
    zist_workflow_init(&workflow);
    char *json = implementation_workflow(&workflow) ? zist_workflow_serialize(&workflow) : NULL;
    zist_workflow_destroy(&workflow);
    return json;
}

/** Remove a folder tree this store created, such as an incomplete copy. Links are unlinked, never followed. */
static void remove_tree(const char *path, unsigned depth)
{
    uv_fs_t request;
    if (depth < COPY_DEPTH_LIMIT && uv_fs_scandir(NULL, &request, path, 0, NULL) >= 0) {
        uv_dirent_t entry;
        while (uv_fs_scandir_next(&request, &entry) != UV_EOF) {
            char *child = join(path, entry.name);
            if (!child) continue;
            uv_fs_t stat;
            bool folder = uv_fs_lstat(NULL, &stat, child, NULL) >= 0 &&
                          (stat.statbuf.st_mode & MODE_TYPE) == MODE_DIRECTORY;
            uv_fs_req_cleanup(&stat);
            if (folder) {
                remove_tree(child, depth + 1);
            } else {
                uv_fs_t unlink;
                uv_fs_unlink(NULL, &unlink, child, NULL);
                uv_fs_req_cleanup(&unlink);
            }
            free(child);
        }
    }
    uv_fs_req_cleanup(&request);
    uv_fs_rmdir(NULL, &request, path, NULL);
    uv_fs_req_cleanup(&request);
}

/** Copy regular files and folders from one tree into an existing folder, skipping links and devices. */
static bool copy_tree(const char *from, const char *to, unsigned depth)
{
    if (depth >= COPY_DEPTH_LIMIT) return false;
    uv_fs_t request;
    if (uv_fs_scandir(NULL, &request, from, 0, NULL) < 0) {
        uv_fs_req_cleanup(&request);
        return false;
    }
    bool copied = true;
    uv_dirent_t entry;
    while (copied && uv_fs_scandir_next(&request, &entry) != UV_EOF) {
        char *source = join(from, entry.name);
        char *target = join(to, entry.name);
        uv_fs_t step;
        uint64_t type = 0;
        if (source && target) {
            int result = uv_fs_lstat(NULL, &step, source, NULL);
            if (result >= 0) type = step.statbuf.st_mode & MODE_TYPE;
            uv_fs_req_cleanup(&step);
            copied = result >= 0;
        } else {
            copied = false;
        }
        if (!copied) {
            break;
        } else if (type == MODE_DIRECTORY) {
            copied = uv_fs_mkdir(NULL, &step, target, 0755, NULL) >= 0;
            uv_fs_req_cleanup(&step);
            copied = copied && copy_tree(source, target, depth + 1);
        } else if (type == MODE_FILE) {
            copied = uv_fs_copyfile(NULL, &step, source, target, UV_FS_COPYFILE_EXCL, NULL) >= 0;
            uv_fs_req_cleanup(&step);
        }
        free(source);
        free(target);
    }
    uv_fs_req_cleanup(&request);
    return copied;
}

/** Rename "<folder>/<from>.zf" to "<folder>/<to>.zf" inside an absolute flow folder. */
static int rename_document(const char *folder, const char *from, const char *to)
{
    char from_name[ZIST_FLOW_NAME_LIMIT + sizeof(flow_extension)], to_name[ZIST_FLOW_NAME_LIMIT + sizeof(flow_extension)];
    snprintf(from_name, sizeof(from_name), "%s%s", from, flow_extension);
    snprintf(to_name, sizeof(to_name), "%s%s", to, flow_extension);
    char *source = join(folder, from_name);
    char *target = join(folder, to_name);
    int result = source && target ? move_path(source, target) : UV_ENOMEM;
    free(source);
    free(target);
    return result;
}

/** Make sure some flow is active, creating "Default" when the catalog is empty. */
static bool ensure_active(Zist_FlowStore *store)
{
    if (store->active && zist_flows_find(store, store->active)) return true;
    if (!store->entries.count) {
        const char *error;
        char *created = zist_flows_add(store, default_name, &error);
        free(created);
        created = zist_flows_add(store, implementation_name, &error);
        free(created);
        if (!store->entries.count) return false;
    }
    return set_active(store, ((const Zist_FlowInfo *)store->entries.data)[0].name);
}

Zist_FlowStore *zist_flows_create(const char *home)
{
    Zist_FlowStore *store = calloc(1, sizeof(*store));
    if (!store) return NULL;
    ca_dyn_array_init(&store->entries, sizeof(Zist_FlowInfo));
    ca_dyn_array_init(&store->observers, sizeof(Observer));
    char buffer[4096];
    size_t size = sizeof(buffer);
    if (!home && uv_os_homedir(buffer, &size) >= 0) home = buffer;
    uv_fs_t request;
    if (home && uv_fs_realpath(NULL, &request, home, NULL) >= 0) store->home.root = copy_text(request.ptr);
    uv_fs_req_cleanup(&request);
    bool ready = store->home.root && zist_project_ensure_directory(&store->home, ".zist") &&
                 zist_project_ensure_directory(&store->home, ".zist/flows");
    store->flows.root = ready ? join(store->home.root, ".zist/flows") : NULL;
    if (!store->flows.root || !scan(store)) {
        zist_flows_destroy(store);
        return NULL;
    }
    store->active = load_active(store);
    if (!ensure_active(store)) {
        zist_flows_destroy(store);
        return NULL;
    }
    return store;
}

bool zist_flows_observe(Zist_FlowStore *store, Zist_FlowObserver observer, void *context)
{
    Observer entry = {.observer = observer, .context = context};
    return observer && ca_dyn_array_push(&store->observers, &entry);
}

bool zist_flows_refresh(Zist_FlowStore *store)
{
    bool scanned = scan(store);
    char *kept = copy_text(store->active);
    bool ensured = ensure_active(store);
    emit(store, ZIST_FLOWS_CHANGED, NULL, NULL);
    if (ensured && kept && strcmp(kept, store->active)) emit(store, ZIST_FLOWS_ACTIVATED, store->active, kept);
    free(kept);
    return scanned && ensured;
}

const Zist_FlowInfo *zist_flows_list(const Zist_FlowStore *store, size_t *count)
{
    *count = store->entries.count;
    return store->entries.data;
}

const Zist_FlowInfo *zist_flows_find(const Zist_FlowStore *store, const char *name)
{
    const Zist_FlowInfo *entries = store->entries.data;
    for (size_t i = 0; name && i < store->entries.count; ++i) {
        if (!strcmp(entries[i].name, name)) return &entries[i];
    }
    return NULL;
}

const char *zist_flows_active(const Zist_FlowStore *store)
{
    return store->active;
}

const char *zist_flows_root(const Zist_FlowStore *store)
{
    return store->flows.root;
}

char *zist_flows_directory(const Zist_FlowStore *store, const char *name)
{
    return zist_flows_find(store, name) ? join(store->flows.root, name) : NULL;
}

bool zist_flows_activate(Zist_FlowStore *store, const char *name, const char **error)
{
    *error = NULL;
    if (!zist_flows_find(store, name)) {
        *error = "This flow no longer exists";
        return false;
    }
    if (!strcmp(name, store->active)) return true;
    char *previous = copy_text(store->active);
    if (!previous) {
        *error = "Out of memory";
        return false;
    }
    emit(store, ZIST_FLOWS_WILL_CHANGE, previous, NULL);
    bool activated = set_active(store, name);
    if (activated) emit(store, ZIST_FLOWS_ACTIVATED, store->active, previous);
    else *error = "Out of memory";
    free(previous);
    return activated;
}

/** Write the Implementation flow's instruction documents. */
static bool write_implementation_instructions(Zist_FlowStore *store, const char *name)
{
    for (size_t i = 0; i < sizeof(implementation_instructions) / sizeof(implementation_instructions[0]); ++i) {
        char path[ZIST_FLOW_NAME_LIMIT + 64];
        snprintf(path, sizeof(path), "%s/%s", name, implementation_instructions[i].path);
        if (!zist_project_write_data(&store->flows, path, implementation_instructions[i].content)) return false;
    }
    return true;
}

char *zist_flows_add(Zist_FlowStore *store, const char *name, const char **error)
{
    *error = "Use a name of up to 64 characters without / \\ : * ? \" < > |";
    if (!valid_flow_name(name)) return NULL;
    *error = "Could not create the flow";
    char *folder = join(store->flows.root, name);
    char *path = document_path(name);
    bool preset = name && !strcmp(name, implementation_name);
    char *json = preset ? implementation_document() : default_document();
    char *created = NULL;
    uv_fs_t request;
    int result = folder && path && json ? uv_fs_mkdir(NULL, &request, folder, 0755, NULL) : UV_ENOMEM;
    if (folder && path && json) uv_fs_req_cleanup(&request);
    if (result == UV_EEXIST) {
        *error = "A flow with this name already exists";
    } else if (result >= 0) {
        char instructions[ZIST_FLOW_NAME_LIMIT + 16], skills[ZIST_FLOW_NAME_LIMIT + 16];
        snprintf(instructions, sizeof(instructions), "%s/instructions", name);
        snprintf(skills, sizeof(skills), "%s/skills", name);
        if (zist_project_ensure_directory(&store->flows, instructions) &&
            zist_project_ensure_directory(&store->flows, skills) &&
            zist_project_write_data(&store->flows, path, json) &&
            (!preset || write_implementation_instructions(store, name))) {
            created = copy_text(name);
            *error = NULL;
        } else {
            remove_tree(folder, 0);
        }
    }
    free(folder);
    free(path);
    free(json);
    if (created) {
        scan(store);
        emit(store, ZIST_FLOWS_CHANGED, created, NULL);
    }
    return created;
}

bool zist_flows_rename(Zist_FlowStore *store, const char *name, const char *new_name, const char **error)
{
    *error = NULL;
    if (!zist_flows_find(store, name)) {
        *error = "This flow no longer exists";
        return false;
    }
    if (!strcmp(name, new_name)) return true;
    if (!valid_flow_name(new_name)) {
        *error = "Use a name of up to 64 characters without / \\ : * ? \" < > |";
        return false;
    }
    char *from = join(store->flows.root, name);
    char *to = join(store->flows.root, new_name);
    char *previous = copy_text(name);
    bool renamed = false;
    *error = "Could not rename the flow";
    if (!from || !to || !previous) {
        *error = "Out of memory";
    } else if (exists(to) && !same_path(from, to)) {
        *error = "A flow with this name already exists";
    } else {
        emit(store, ZIST_FLOWS_WILL_CHANGE, name, NULL);
        if (move_path(from, to) >= 0) {
            if (rename_document(to, name, new_name) >= 0) {
                renamed = true;
            } else {
                move_path(to, from);
            }
        }
    }
    if (renamed) {
        bool active = !strcmp(store->active, previous);
        if (active) set_active(store, new_name);
        scan(store);
        *error = NULL;
        emit(store, ZIST_FLOWS_RENAMED, new_name, previous);
        emit(store, ZIST_FLOWS_CHANGED, new_name, NULL);
    }
    free(from);
    free(to);
    free(previous);
    return renamed;
}

char *zist_flows_duplicate(Zist_FlowStore *store, const char *name, const char **error)
{
    *error = "Could not copy the flow";
    if (!zist_flows_find(store, name)) {
        *error = "This flow no longer exists";
        return NULL;
    }
    char candidate[ZIST_FLOW_NAME_LIMIT + 1];
    char *target = NULL;
    for (int copy = 1; copy <= COPY_SUFFIX_LIMIT && !target; ++copy) {
        char suffix[16];
        snprintf(suffix, sizeof(suffix), copy == 1 ? " copy" : " copy %d", copy);
        size_t room = ZIST_FLOW_NAME_LIMIT - strlen(suffix);
        int stem = (int)(strlen(name) < room ? strlen(name) : room);
        while (stem > 0 && ((unsigned char)name[stem] & 0xC0) == 0x80) --stem;
        snprintf(candidate, sizeof(candidate), "%.*s%s", stem, name, suffix);
        char *path = join(store->flows.root, candidate);
        if (!path) return NULL;
        if (!exists(path) && valid_flow_name(candidate)) target = path;
        else free(path);
    }
    if (!target) return NULL;

    emit(store, ZIST_FLOWS_WILL_CHANGE, name, NULL);
    char *source = join(store->flows.root, name);
    char *pattern = join(store->flows.root, ".copy-XXXXXX");
    char *created = NULL;
    uv_fs_t request;
    if (source && pattern && uv_fs_mkdtemp(NULL, &request, pattern, NULL) >= 0) {
        char *staging = copy_text(request.path);
        uv_fs_req_cleanup(&request);
        if (staging && copy_tree(source, staging, 0) && rename_document(staging, name, candidate) >= 0 &&
            !exists(target) && move_path(staging, target) >= 0) {
            created = copy_text(candidate);
        } else if (staging) {
            remove_tree(staging, 0);
        }
        free(staging);
    } else if (source && pattern) {
        uv_fs_req_cleanup(&request);
    }
    free(source);
    free(pattern);
    free(target);
    if (created) {
        *error = NULL;
        scan(store);
        emit(store, ZIST_FLOWS_CHANGED, created, NULL);
    }
    return created;
}

/** Report whether path is a directory, without following a final link. */
static bool is_directory(const char *path)
{
    uv_fs_t request;
    bool folder = uv_fs_lstat(NULL, &request, path, NULL) >= 0 && (request.statbuf.st_mode & MODE_TYPE) == MODE_DIRECTORY;
    uv_fs_req_cleanup(&request);
    return folder;
}

/** Report whether path is a regular file, without following a final link. */
static bool is_file(const char *path)
{
    uv_fs_t request;
    bool file = uv_fs_lstat(NULL, &request, path, NULL) >= 0 && (request.statbuf.st_mode & MODE_TYPE) == MODE_FILE;
    uv_fs_req_cleanup(&request);
    return file;
}

/** Return the first of "<stem>", "<stem> 2", "<stem> 3"... that names no entry in parent, or NULL. */
static char *unused_name(const char *parent, const char *stem)
{
    char candidate[ZIST_FLOW_NAME_LIMIT + 1];
    for (int number = 1; number <= COPY_SUFFIX_LIMIT; ++number) {
        char suffix[16] = "";
        if (number > 1) snprintf(suffix, sizeof(suffix), " %d", number);
        size_t room = ZIST_FLOW_NAME_LIMIT - strlen(suffix);
        int length = (int)(strlen(stem) < room ? strlen(stem) : room);
        while (length > 0 && ((unsigned char)stem[length] & 0xC0) == 0x80) --length;
        snprintf(candidate, sizeof(candidate), "%.*s%s", length, stem, suffix);
        char *path = join(parent, candidate);
        if (!path) return NULL;
        bool taken = exists(path);
        free(path);
        if (!taken) return copy_text(candidate);
    }
    return NULL;
}

/** Create a staging folder inside parent from a "<prefix>XXXXXX" template and return its owned path. */
static char *make_staging(const char *parent, const char *prefix)
{
    char template[64];
    snprintf(template, sizeof(template), "%sXXXXXX", prefix);
    char *pattern = join(parent, template);
    char *staging = NULL;
    uv_fs_t request;
    if (pattern && uv_fs_mkdtemp(NULL, &request, pattern, NULL) >= 0) staging = copy_text(request.path);
    if (pattern) uv_fs_req_cleanup(&request);
    free(pattern);
    return staging;
}

/** Return the first of "<stem><extension>", "<stem> 2<extension>"... that names no entry in parent, or NULL. */
static char *unused_file_name(const char *parent, const char *stem, const char *extension)
{
    for (int number = 1; number <= COPY_SUFFIX_LIMIT; ++number) {
        char suffix[16] = "";
        if (number > 1) snprintf(suffix, sizeof(suffix), " %d", number);
        size_t size = strlen(stem) + strlen(suffix) + strlen(extension) + 1;
        char *file = malloc(size);
        if (!file) return NULL;
        snprintf(file, size, "%s%s%s", stem, suffix, extension);
        char *path = join(parent, file);
        bool taken = !path || exists(path);
        free(path);
        if (!taken) return file;
        free(file);
    }
    return NULL;
}

/** Read a whole regular file of at most limit bytes into an owned buffer with a trailing NUL, or NULL. */
static char *read_file(const char *path, size_t limit, size_t *size)
{
    uv_fs_t request;
    int file = (int)uv_fs_open(NULL, &request, path, UV_FS_O_RDONLY, 0, NULL);
    uv_fs_req_cleanup(&request);
    if (file < 0) return NULL;
    char *data = NULL;
    size_t length = 0, capacity = 0;
    for (;;) {
        if (length == capacity) {
            capacity = capacity ? capacity * 2 : 16384;
            if (capacity > limit + 1) capacity = limit + 1;
            if (length == capacity) break;
            char *grown = realloc(data, capacity + 1);
            if (!grown) break;
            data = grown;
        }
        uv_buf_t buffer = uv_buf_init(data + length, (unsigned)(capacity - length));
        int count = (int)uv_fs_read(NULL, &request, file, &buffer, 1, -1, NULL);
        uv_fs_req_cleanup(&request);
        if (count < 0) break;
        if (count == 0) {
            uv_fs_close(NULL, &request, file, NULL);
            uv_fs_req_cleanup(&request);
            if (length > limit) break;
            data[length] = '\0';
            *size = length;
            return data;
        }
        length += (size_t)count;
    }
    uv_fs_close(NULL, &request, file, NULL);
    uv_fs_req_cleanup(&request);
    free(data);
    return NULL;
}

/** Create a new file with the given bytes. Fails when the file exists. */
static bool write_file(const char *path, const void *data, size_t size)
{
    uv_fs_t request;
    int file = (int)uv_fs_open(NULL, &request, path, UV_FS_O_WRONLY | UV_FS_O_CREAT | UV_FS_O_EXCL, 0644, NULL);
    uv_fs_req_cleanup(&request);
    if (file < 0) return false;
    bool written = true;
    for (size_t done = 0; written && done < size;) {
        size_t chunk = size - done < 1u << 20 ? size - done : 1u << 20;
        uv_buf_t buffer = uv_buf_init((char *)data + done, (unsigned)chunk);
        int count = (int)uv_fs_write(NULL, &request, file, &buffer, 1, -1, NULL);
        uv_fs_req_cleanup(&request);
        written = count > 0;
        if (written) done += (size_t)count;
    }
    uv_fs_close(NULL, &request, file, NULL);
    uv_fs_req_cleanup(&request);
    return written;
}

/** Add every regular file under directory to the archive, named prefix + relative path. Links are skipped. */
static bool archive_tree(mz_zip_archive *zip, const char *directory, const char *prefix, unsigned depth)
{
    if (depth >= COPY_DEPTH_LIMIT) return false;
    uv_fs_t request;
    if (uv_fs_scandir(NULL, &request, directory, 0, NULL) < 0) {
        uv_fs_req_cleanup(&request);
        return false;
    }
    bool added = true;
    uv_dirent_t entry;
    while (added && uv_fs_scandir_next(&request, &entry) != UV_EOF) {
        char *path = join(directory, entry.name);
        size_t name_size = strlen(prefix) + strlen(entry.name) + 2;
        char *name = malloc(name_size);
        if (!path || !name) {
            added = false;
        } else {
            snprintf(name, name_size, "%s%s", prefix, entry.name);
            uv_fs_t stat;
            uint64_t type = 0;
            if (uv_fs_lstat(NULL, &stat, path, NULL) >= 0) type = stat.statbuf.st_mode & MODE_TYPE;
            uv_fs_req_cleanup(&stat);
            if (type == MODE_DIRECTORY) {
                strcat(name, "/");
                added = archive_tree(zip, path, name, depth + 1);
            } else if (type == MODE_FILE) {
                size_t size = 0;
                char *data = read_file(path, ARCHIVE_FILE_LIMIT, &size);
                added = data && mz_zip_writer_add_mem(zip, name, data, size, MZ_DEFAULT_LEVEL);
                free(data);
            }
        }
        free(path);
        free(name);
    }
    uv_fs_req_cleanup(&request);
    return added;
}

char *zist_flows_export(Zist_FlowStore *store, const char *name, const char *directory, const char **error)
{
    *error = "Could not export the flow";
    if (!zist_flows_find(store, name)) {
        *error = "This flow no longer exists";
        return NULL;
    }
    if (!directory || !is_directory(directory)) {
        *error = "Choose an existing folder to export into";
        return NULL;
    }
    emit(store, ZIST_FLOWS_WILL_CHANGE, name, NULL);
    char *source = join(store->flows.root, name);
    char *file = unused_file_name(directory, name, flow_extension);
    char *target = file ? join(directory, file) : NULL;
    size_t partial_size = target ? strlen(target) + sizeof(".partial") : 0;
    char *partial = partial_size ? malloc(partial_size) : NULL;
    char *exported = NULL;
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    if (partial && source && mz_zip_writer_init_heap(&zip, 0, 65536)) {
        snprintf(partial, partial_size, "%s.partial", target);
        void *bytes = NULL;
        size_t size = 0;
        uv_fs_t unlink;
        uv_fs_unlink(NULL, &unlink, partial, NULL);
        uv_fs_req_cleanup(&unlink);
        if (archive_tree(&zip, source, "", 0) && mz_zip_writer_finalize_heap_archive(&zip, &bytes, &size) &&
            write_file(partial, bytes, size) && !exists(target) && move_path(partial, target) >= 0) {
            exported = target;
            target = NULL;
        } else {
            uv_fs_unlink(NULL, &unlink, partial, NULL);
            uv_fs_req_cleanup(&unlink);
        }
        mz_zip_writer_end(&zip);
    }
    free(source);
    free(file);
    free(partial);
    free(target);
    if (exported) *error = NULL;
    return exported;
}

/** Read a small text file into an owned string, or return NULL when it is missing, large, or not text. */
static char *read_text(const char *path)
{
    enum { IMPORT_LIMIT = 4 * 1024 * 1024 };
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    char *text = malloc(IMPORT_LIMIT + 1);
    size_t size = text ? fread(text, 1, IMPORT_LIMIT + 1, file) : 0;
    fclose(file);
    if (!text || size > IMPORT_LIMIT || memchr(text, '\0', size)) {
        free(text);
        return NULL;
    }
    text[size] = '\0';
    return text;
}

/** Find the one flow document directly inside a folder and return its owned stem, or NULL with an error. */
static char *find_flow_stem(const char *directory, const char **error)
{
    uv_fs_t request;
    if (uv_fs_scandir(NULL, &request, directory, 0, NULL) < 0) {
        uv_fs_req_cleanup(&request);
        *error = "Could not read this folder";
        return NULL;
    }
    size_t extension = strlen(flow_extension);
    char *stem = NULL;
    size_t found = 0;
    uv_dirent_t entry;
    while (uv_fs_scandir_next(&request, &entry) != UV_EOF) {
        size_t length = strlen(entry.name);
        if (length <= extension || strcmp(entry.name + length - extension, flow_extension)) continue;
        char *path = join(directory, entry.name);
        bool file = path && is_file(path);
        free(path);
        if (!file) continue;
        ++found;
        if (!stem) {
            stem = malloc(length - extension + 1);
            if (stem) {
                memcpy(stem, entry.name, length - extension);
                stem[length - extension] = '\0';
            }
        }
    }
    uv_fs_req_cleanup(&request);
    if (found != 1) {
        free(stem);
        stem = NULL;
        *error = found ? "This folder holds more than one flow" : "No flow file (.zf) in this folder";
    }
    return stem;
}

/** Import a flow from an unpacked folder: one "<Name>.zf" plus optional instructions/ and skills/. */
static char *import_folder(Zist_FlowStore *store, const char *directory, const char **error)
{
    *error = "Could not import the flow";
    char *stem = find_flow_stem(directory, error);
    if (!stem) return NULL;
    char *created = NULL;
    char *document = NULL, *json = NULL, *name = NULL, *target = NULL, *staging = NULL;
    char file[ZIST_FLOW_NAME_LIMIT + sizeof(flow_extension)];
    Zist_Workflow workflow;
    bool readable = false, copied = true;
    if (!valid_flow_name(stem)) {
        *error = "The flow file's name is not a valid flow name";
        goto done;
    }
    snprintf(file, sizeof(file), "%s%s", stem, flow_extension);
    document = join(directory, file);
    json = document ? read_text(document) : NULL;
    zist_workflow_init(&workflow);
    readable = json && zist_workflow_parse(&workflow, json);
    zist_workflow_destroy(&workflow);
    if (!readable) {
        *error = "This flow file could not be read";
        goto done;
    }
    name = unused_name(store->flows.root, stem);
    target = name ? join(store->flows.root, name) : NULL;
    staging = target ? make_staging(store->flows.root, ".copy-") : NULL;
    if (!staging) goto done;
    char *staged_document = join(staging, file);
    uv_fs_t copy;
    copied = staged_document && uv_fs_copyfile(NULL, &copy, document, staged_document, UV_FS_COPYFILE_EXCL, NULL) >= 0;
    if (staged_document) uv_fs_req_cleanup(&copy);
    free(staged_document);
    static const char *const libraries[] = {"instructions", "skills"};
    for (size_t i = 0; copied && i < 2; ++i) {
        char *from = join(directory, libraries[i]);
        char *to = join(staging, libraries[i]);
        uv_fs_t step;
        copied = from && to && uv_fs_mkdir(NULL, &step, to, 0755, NULL) >= 0;
        uv_fs_req_cleanup(&step);
        if (copied && is_directory(from)) copied = copy_tree(from, to, 0);
        free(from);
        free(to);
    }
    if (copied && (!strcmp(stem, name) || rename_document(staging, stem, name) >= 0) && !exists(target) &&
        move_path(staging, target) >= 0) {
        created = name;
        name = NULL;
        *error = NULL;
        scan(store);
        emit(store, ZIST_FLOWS_CHANGED, created, NULL);
    } else {
        remove_tree(staging, 0);
    }
done:
    free(stem);
    free(document);
    free(json);
    free(name);
    free(target);
    free(staging);
    return created;
}

/** Report whether an archive path is inside the instructions or skills library. */
static bool library_path(const char *path)
{
    return !strncmp(path, "instructions/", 13) || !strncmp(path, "skills/", 7);
}

/** Report whether an archive entry name stays inside the flow folder: relative, no "..", no empty or odd parts. */
static bool safe_entry(const char *path)
{
    size_t length = strlen(path);
    if (!length || length > ARCHIVE_PATH_LIMIT || path[0] == '/') return false;
    const char *part = path;
    for (const char *c = path;; ++c) {
        if (*c && (*c == '\\' || *c == ':' || (unsigned char)*c < 0x20)) return false;
        if (*c == '/' || *c == '\0') {
            size_t size = (size_t)(c - part);
            if (!size && *c == '/' && c[1] == '\0') return true;  /* A folder entry ends in a slash. */
            if (!size || (size == 1 && part[0] == '.') || (size == 2 && part[0] == '.' && part[1] == '.')) return false;
            if (!*c) return true;
            part = c + 1;
        }
    }
}

/** Create the folders above a relative path inside root. */
static bool make_parents(const char *root, const char *relative)
{
    char *partial = copy_text(relative);
    if (!partial) return false;
    bool made = true;
    for (char *c = partial; made && *c; ++c) {
        if (*c != '/') continue;
        *c = '\0';
        char *folder = join(root, partial);
        uv_fs_t request;
        int result = folder ? (int)uv_fs_mkdir(NULL, &request, folder, 0755, NULL) : UV_ENOMEM;
        if (folder) uv_fs_req_cleanup(&request);
        made = result >= 0 || result == UV_EEXIST;
        free(folder);
        *c = '/';
    }
    free(partial);
    return made;
}

/** Import a flow from a zip archive made by zist_flows_export. */
static char *import_archive(Zist_FlowStore *store, const char *path, const char **error)
{
    *error = "Could not import the flow";
    size_t size = 0;
    char *data = read_file(path, ARCHIVE_SIZE_LIMIT, &size);
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    if (!data || !mz_zip_reader_init_mem(&zip, data, size, 0)) {
        *error = data ? "This is not a Zist flow file" : "Could not read this file";
        free(data);
        return NULL;
    }
    char *created = NULL, *stem = NULL, *json = NULL, *name = NULL, *target = NULL, *staging = NULL;
    unsigned count = mz_zip_reader_get_num_files(&zip);
    unsigned document = UINT32_MAX;
    uint64_t total = 0;
    bool valid = count && count <= ARCHIVE_ENTRY_LIMIT;
    size_t extension = strlen(flow_extension);
    for (unsigned i = 0; valid && i < count; ++i) {
        mz_zip_archive_file_stat stat;
        valid = mz_zip_reader_file_stat(&zip, i, &stat) && !stat.m_is_encrypted && safe_entry(stat.m_filename);
        if (!valid) break;
        size_t length = strlen(stat.m_filename);
        if (stat.m_is_directory || stat.m_filename[length - 1] == '/') continue;
        bool top = !strchr(stat.m_filename, '/');
        if (!top && !library_path(stat.m_filename)) continue;
        valid = stat.m_uncomp_size <= ARCHIVE_FILE_LIMIT && (total += stat.m_uncomp_size) <= ARCHIVE_TOTAL_LIMIT;
        if (valid && top && length > extension && !strcmp(stat.m_filename + length - extension, flow_extension)) {
            if (document != UINT32_MAX) {
                *error = "This file holds more than one flow";
                goto done;
            }
            document = i;
            stem = malloc(length - extension + 1);
            if (stem) {
                memcpy(stem, stat.m_filename, length - extension);
                stem[length - extension] = '\0';
            }
        }
    }
    if (!valid) {
        *error = "This is not a valid Zist flow file";
        goto done;
    }
    if (document == UINT32_MAX || !stem) {
        *error = "No flow was found in this file";
        goto done;
    }
    if (!valid_flow_name(stem)) {
        *error = "The flow's name is not a valid flow name";
        goto done;
    }
    size_t json_size = 0;
    json = mz_zip_reader_extract_to_heap(&zip, document, &json_size, 0);
    Zist_Workflow workflow;
    zist_workflow_init(&workflow);
    bool readable = json && !memchr(json, '\0', json_size) && json_size < ARCHIVE_FILE_LIMIT;
    if (readable) {
        char *terminated = realloc(json, json_size + 1);
        if (terminated) {
            json = terminated;
            json[json_size] = '\0';
        } else {
            readable = false;
        }
    }
    readable = readable && zist_workflow_parse(&workflow, json);
    zist_workflow_destroy(&workflow);
    if (!readable) {
        *error = "This flow could not be read";
        goto done;
    }
    name = unused_name(store->flows.root, stem);
    target = name ? join(store->flows.root, name) : NULL;
    staging = target ? make_staging(store->flows.root, ".copy-") : NULL;
    if (!staging) goto done;
    bool extracted = true;
    for (unsigned i = 0; extracted && i < count; ++i) {
        mz_zip_archive_file_stat stat;
        extracted = mz_zip_reader_file_stat(&zip, i, &stat);
        if (!extracted) break;
        size_t length = strlen(stat.m_filename);
        if (stat.m_is_directory || stat.m_filename[length - 1] == '/') continue;
        if (i != document && !library_path(stat.m_filename)) continue;
        size_t bytes = 0;
        void *contents = mz_zip_reader_extract_to_heap(&zip, i, &bytes, 0);
        char *file = join(staging, stat.m_filename);
        extracted = contents && file && make_parents(staging, stat.m_filename) && write_file(file, contents, bytes);
        free(contents);
        free(file);
    }
    static const char *const libraries[] = {"instructions", "skills"};
    for (size_t i = 0; extracted && i < 2; ++i) {
        char *folder = join(staging, libraries[i]);
        uv_fs_t step;
        int result = folder ? (int)uv_fs_mkdir(NULL, &step, folder, 0755, NULL) : UV_ENOMEM;
        if (folder) uv_fs_req_cleanup(&step);
        extracted = result >= 0 || result == UV_EEXIST;
        free(folder);
    }
    if (extracted && (!strcmp(stem, name) || rename_document(staging, stem, name) >= 0) && !exists(target) &&
        move_path(staging, target) >= 0) {
        created = name;
        name = NULL;
        *error = NULL;
        scan(store);
        emit(store, ZIST_FLOWS_CHANGED, created, NULL);
    } else {
        remove_tree(staging, 0);
    }
done:
    mz_zip_reader_end(&zip);
    free(data);
    free(stem);
    free(json);
    free(name);
    free(target);
    free(staging);
    return created;
}

char *zist_flows_import(Zist_FlowStore *store, const char *path, const char **error)
{
    *error = "Could not import the flow";
    if (path && is_directory(path)) return import_folder(store, path, error);
    if (!path || !is_file(path)) {
        *error = "Choose a flow file (.zf) to import";
        return NULL;
    }
    return import_archive(store, path, error);
}

/**
 * Return an owned, unused path in ~/.zist/trash for "<stem> <time><extension>", creating the folder if needed.
 * @param extension Suffix after the timestamp, or "" for a folder.
 */
static char *trash_target(Zist_FlowStore *store, const char *stem, const char *extension)
{
    if (!zist_project_ensure_directory(&store->home, ".zist/trash")) return NULL;
    char stamp[32];
    time_t now = time(NULL);
    struct tm local;
#ifdef _WIN32
    bool dated = localtime_s(&local, &now) == 0;
#else
    bool dated = localtime_r(&now, &local) != NULL;
#endif
    if (!dated || !strftime(stamp, sizeof(stamp), "%Y-%m-%d %H.%M.%S", &local)) snprintf(stamp, sizeof(stamp), "removed");

    char *trash = join(store->home.root, ".zist/trash");
    char *target = NULL;
    for (int attempt = 1; trash && attempt <= COPY_SUFFIX_LIMIT && !target; ++attempt) {
        char entry[ZIST_FLOW_NAME_LIMIT + ZIST_DOCUMENT_NAME_LIMIT + 64];
        int length = attempt == 1 ? snprintf(entry, sizeof(entry), "%s %s%s", stem, stamp, extension) :
                     snprintf(entry, sizeof(entry), "%s %s (%d)%s", stem, stamp, attempt, extension);
        if (length < 0 || (size_t)length >= sizeof(entry)) break;
        char *path = join(trash, entry);
        if (path && !exists(path)) target = path;
        else free(path);
    }
    free(trash);
    return target;
}

bool zist_flows_remove(Zist_FlowStore *store, const char *name, const char **error)
{
    *error = "Could not move the flow to the trash";
    if (!zist_flows_find(store, name)) {
        *error = "This flow no longer exists";
        return false;
    }
    char *source = join(store->flows.root, name);
    char *target = source ? trash_target(store, name, "") : NULL;
    bool removed = false;
    if (target) {
        emit(store, ZIST_FLOWS_WILL_CHANGE, name, NULL);
        removed = move_path(source, target) >= 0;
    }
    free(source);
    free(target);
    if (!removed) return false;

    *error = NULL;
    char *previous = copy_text(store->active);
    scan(store);
    ensure_active(store);
    emit(store, ZIST_FLOWS_CHANGED, NULL, NULL);
    if (previous && store->active && strcmp(previous, store->active)) {
        emit(store, ZIST_FLOWS_ACTIVATED, store->active, previous);
    }
    free(previous);
    return true;
}

bool zist_flows_trash_document(Zist_FlowStore *store, const char *flow, Zist_DocumentKind kind, const char *path,
                               const char **error)
{
    Zist_Project library = {.root = zist_flows_directory(store, flow)};
    if (!library.root) {
        *error = "This flow no longer exists";
        return false;
    }
    bool removed = false;
    *error = "This document no longer exists";
    if (zist_project_is_document(&library, kind, path)) {
        *error = "Could not move the document to the trash";
        const char *name = zist_project_basename(path);
        const char *dot = strrchr(name, '.');
        char stem[ZIST_FLOW_NAME_LIMIT + ZIST_DOCUMENT_NAME_LIMIT + 8];
        snprintf(stem, sizeof(stem), "%s - %.*s", flow, (int)(dot - name), name);
        char *source = join(library.root, path);
        char *target = source ? trash_target(store, stem, dot) : NULL;
        removed = target && move_path(source, target) >= 0;
        free(source);
        free(target);
    }
    free(library.root);
    if (removed) *error = NULL;
    return removed;
}

char *zist_flows_read(const Zist_FlowStore *store, const char *name)
{
    if (!zist_flows_find(store, name)) return NULL;
    char *path = document_path(name);
    char *json = path ? zist_project_read_data(&store->flows, path) : NULL;
    free(path);
    return json;
}

bool zist_flows_write(Zist_FlowStore *store, const char *name, const char *json)
{
    Zist_FlowInfo *info = (Zist_FlowInfo *)zist_flows_find(store, name);
    char *path = info ? document_path(name) : NULL;
    bool written = path && zist_project_write_data(&store->flows, path, json);
    free(path);
    if (!written) return false;
    char *previous = copy_text(info->summary);
    summarize(info, json);
    if (!previous || !info->summary || strcmp(previous, info->summary)) emit(store, ZIST_FLOWS_CHANGED, name, NULL);
    free(previous);
    return true;
}

void zist_flows_destroy(Zist_FlowStore *store)
{
    if (!store) return;
    clear_entries(store);
    ca_dyn_array_destroy(&store->entries);
    ca_dyn_array_destroy(&store->observers);
    free(store->home.root);
    free(store->flows.root);
    free(store->active);
    free(store);
}
