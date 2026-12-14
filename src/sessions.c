#include "sessions.h"
#include "project.h"

#include <ca_array.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <uv.h>
#include <yyjson.h>

static const char session_folder[] = ".zist/sessions";
static const uint64_t save_delay_ns = 300000000ULL;

enum {
    SUMMARY_LIMIT = 64 * 1024,                /* A session's summary file: title, project, flow, times, counts. */
    CONVERSATION_LIMIT = 64 * 1024 * 1024,    /* A session's conversation file. */
};

typedef struct {
    Zist_SessionsObserver observe;
    void *context;
} Observer;

struct Zist_Sessions {
    Zist_Project home;
    Zist_Runner *runner;
    Ca_DynArray all;      /* Zist_SessionInfo of every project, newest first. */
    Ca_DynArray visible;  /* Zist_SessionInfo copies (borrowed strings) of the current project. */
    Ca_DynArray observers;
    char *project, *flow;
    char active[ZIST_SESSION_ID_SIZE];
    char *title;          /* The active session's title. */
    int64_t created;      /* The active session's creation time. */
    uint64_t save_due;    /* uv_hrtime when a pending change is written; 0 when nothing is pending. */
    bool dirty;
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

/** Report whether an ID is safe to use as a file name: letters, digits, and dashes only. */
static bool valid_id(const char *id)
{
    if (!id || !*id || strlen(id) >= ZIST_SESSION_ID_SIZE) return false;
    for (const char *at = id; *at; ++at) {
        if (!((*at >= 'a' && *at <= 'z') || (*at >= '0' && *at <= '9') || *at == '-')) return false;
    }
    return true;
}

/**
 * Write the path of a session's file relative to home. Each session has a small summary file, listed at startup,
 * and a conversation file read only when the session is opened.
 * @param conversation Name the conversation file instead of the summary.
 */
static void session_path(const char *id, bool conversation, char *out, size_t size)
{
    snprintf(out, size, "%s/%s%s.json", session_folder, id, conversation ? ".conversation" : "");
}

/** Read and parse a session file, or return NULL when it is missing, too large, or not JSON. */
static yyjson_doc *read_document(const Zist_Sessions *sessions, const char *id, bool conversation)
{
    char path[96];
    session_path(id, conversation, path, sizeof(path));
    char *json = zist_project_read_data_limited(&sessions->home, path, conversation ? CONVERSATION_LIMIT : SUMMARY_LIMIT);
    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    free(json);
    return doc;
}

/** Release an entry's strings. */
static void free_info(Zist_SessionInfo *info)
{
    free(info->title);
    free(info->project);
    free(info->flow);
}

/** Notify observers. */
static void emit(Zist_Sessions *sessions, Zist_SessionsEventType type)
{
    const Observer *observers = sessions->observers.data;
    for (size_t i = 0; i < sessions->observers.count; ++i) observers[i].observe(type, observers[i].context);
}

/** Find an entry's index by ID, or SIZE_MAX. */
static size_t find_index(const Zist_Sessions *sessions, const char *id)
{
    const Zist_SessionInfo *all = sessions->all.data;
    for (size_t i = 0; id && i < sessions->all.count; ++i) {
        if (!strcmp(all[i].id, id)) return i;
    }
    return SIZE_MAX;
}

/** Rebuild the current project's list, newest first. */
static void rebuild_visible(Zist_Sessions *sessions)
{
    ca_dyn_array_clear(&sessions->visible);
    const Zist_SessionInfo *all = sessions->all.data;
    for (size_t i = 0; sessions->project && i < sessions->all.count; ++i) {
        if (all[i].project && !strcmp(all[i].project, sessions->project)) ca_dyn_array_push(&sessions->visible, &all[i]);
    }
}

/** Insert or replace an entry, keeping the list ordered by update time, newest first. Takes ownership of info. */
static bool store_info(Zist_Sessions *sessions, Zist_SessionInfo *info)
{
    size_t existing = find_index(sessions, info->id);
    if (existing != SIZE_MAX) {
        free_info(ca_dyn_array_at(&sessions->all, existing));
        ca_dyn_array_erase(&sessions->all, existing, 1);
    }
    size_t at = 0;
    const Zist_SessionInfo *all = sessions->all.data;
    while (at < sessions->all.count && all[at].updated >= info->updated) ++at;
    if (!ca_dyn_array_insert(&sessions->all, at, info, 1)) {
        free_info(info);
        return false;
    }
    rebuild_visible(sessions);
    return true;
}

/** Read a session file's summary. Returns false when it is not a session. */
static bool read_info(yyjson_val *root, const char *id, Zist_SessionInfo *info)
{
    const char *title = yyjson_get_str(yyjson_obj_get(root, "title"));
    const char *project = yyjson_get_str(yyjson_obj_get(root, "project"));
    const char *flow = yyjson_get_str(yyjson_obj_get(root, "flow"));
    const char *status = yyjson_get_str(yyjson_obj_get(root, "status"));
    yyjson_val *created = yyjson_obj_get(root, "created"), *updated = yyjson_obj_get(root, "updated");
    yyjson_val *messages = yyjson_obj_get(root, "messages");
    if (!title || !project || !flow) return false;
    *info = (Zist_SessionInfo){
        .title = copy_text(title), .project = copy_text(project), .flow = copy_text(flow),
        .created = yyjson_is_int(created) ? yyjson_get_int(created) : 0,
        .updated = yyjson_is_int(updated) ? yyjson_get_int(updated) : 0,
        .messages = yyjson_is_uint(messages) ? (size_t)yyjson_get_uint(messages) : 0,
        .status = status && !strcmp(status, "paused") ? ZIST_SESSION_PAUSED :
                  status && !strcmp(status, "failed") ? ZIST_SESSION_FAILED : ZIST_SESSION_IDLE,
    };
    snprintf(info->id, sizeof(info->id), "%s", id);
    if (!info->title || !info->project || !info->flow) {
        free_info(info);
        return false;
    }
    return true;
}

/** Read every session file's summary. */
static void scan(Zist_Sessions *sessions)
{
    char *folder = malloc(strlen(sessions->home.root) + sizeof(session_folder) + 2);
    if (!folder) return;
    sprintf(folder, "%s/%s", sessions->home.root, session_folder);
    uv_fs_t request;
    uv_dirent_t entry;
    if (uv_fs_scandir(NULL, &request, folder, 0, NULL) >= 0) {
        while (uv_fs_scandir_next(&request, &entry) != UV_EOF) {
            size_t length = strlen(entry.name);
            if (entry.type != UV_DIRENT_FILE || length < 6 || strcmp(entry.name + length - 5, ".json")) continue;
            char id[ZIST_SESSION_ID_SIZE];
            if (length - 5 >= sizeof(id)) continue;
            snprintf(id, sizeof(id), "%.*s", (int)(length - 5), entry.name);
            if (!valid_id(id)) continue;
            yyjson_doc *doc = read_document(sessions, id, false);
            Zist_SessionInfo info;
            if (doc && read_info(yyjson_doc_get_root(doc), id, &info)) store_info(sessions, &info);
            yyjson_doc_free(doc);
        }
    }
    uv_fs_req_cleanup(&request);
    free(folder);
}

/** Return a title from a message: its first non-blank line, shortened on a UTF-8 boundary. */
static char *title_from(const char *message)
{
    const char *start = message ? message + strspn(message, " \t\r\n") : "";
    size_t length = strcspn(start, "\r\n");
    while (length && (start[length - 1] == ' ' || start[length - 1] == '\t')) --length;
    if (!length) return copy_text("Attachments");
    bool cut = length > ZIST_SESSION_TITLE_LIMIT;
    if (cut) {
        length = ZIST_SESSION_TITLE_LIMIT;
        while (length && ((unsigned char)start[length] & 0xC0) == 0x80) --length;
    }
    char *title = malloc(length + 4);
    if (!title) return NULL;
    memcpy(title, start, length);
    strcpy(title + length, cut ? "…" : "");
    return title;
}

/** Return the status a session file records for the runner's current state. */
static const char *status_id(const Zist_Runner *runner)
{
    if (zist_runner_phase(runner) == ZIST_RUN_HALTED) return "paused";
    if (zist_runner_phase(runner) == ZIST_RUN_IDLE && zist_runner_can_resume(runner)) return "failed";
    return "idle";
}

/** Write the active session, with the runner's conversation, and update its entry. */
static bool save_active(Zist_Sessions *sessions)
{
    if (!sessions->active[0] || !sessions->project || !sessions->flow) return false;
    int64_t now = (int64_t)time(NULL);
    const char *status = status_id(sessions->runner);
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    if (root) yyjson_mut_doc_set_root(doc, root);
    char *conversation = root && zist_runner_save(sessions->runner, doc, root) ? yyjson_mut_write(doc, 0, NULL) : NULL;
    yyjson_mut_doc_free(doc);
    doc = conversation ? yyjson_mut_doc_new(NULL) : NULL;
    root = doc ? yyjson_mut_obj(doc) : NULL;
    bool ok = root != NULL;
    if (ok) {
        yyjson_mut_doc_set_root(doc, root);
        ok = yyjson_mut_obj_add_uint(doc, root, "version", 2) &&
             yyjson_mut_obj_add_strcpy(doc, root, "id", sessions->active) &&
             yyjson_mut_obj_add_strcpy(doc, root, "title", sessions->title ? sessions->title : "Conversation") &&
             yyjson_mut_obj_add_strcpy(doc, root, "project", sessions->project) &&
             yyjson_mut_obj_add_strcpy(doc, root, "flow", sessions->flow) &&
             yyjson_mut_obj_add_int(doc, root, "created", sessions->created) &&
             yyjson_mut_obj_add_int(doc, root, "updated", now) &&
             yyjson_mut_obj_add_uint(doc, root, "messages", zist_runner_turn_count(sessions->runner)) &&
             yyjson_mut_obj_add_str(doc, root, "status", status);
    }
    char *summary = ok ? yyjson_mut_write(doc, 0, NULL) : NULL;
    yyjson_mut_doc_free(doc);
    char summary_path[96], conversation_path[96];
    session_path(sessions->active, false, summary_path, sizeof(summary_path));
    session_path(sessions->active, true, conversation_path, sizeof(conversation_path));
    bool saved = summary && zist_project_ensure_directory(&sessions->home, ".zist") &&
                 zist_project_ensure_directory(&sessions->home, session_folder) &&
                 zist_project_write_data(&sessions->home, conversation_path, conversation) &&
                 zist_project_write_data(&sessions->home, summary_path, summary);
    free(conversation);
    free(summary);
    if (!saved) return false;
    sessions->dirty = false;
    sessions->save_due = 0;
    Zist_SessionInfo info = {
        .title = copy_text(sessions->title ? sessions->title : "Conversation"), .project = copy_text(sessions->project),
        .flow = copy_text(sessions->flow), .created = sessions->created, .updated = now,
        .messages = zist_runner_turn_count(sessions->runner),
        .status = !strcmp(status, "paused") ? ZIST_SESSION_PAUSED : !strcmp(status, "failed") ? ZIST_SESSION_FAILED :
                  ZIST_SESSION_IDLE,
    };
    snprintf(info.id, sizeof(info.id), "%s", sessions->active);
    if (info.title && info.project && info.flow && store_info(sessions, &info)) emit(sessions, ZIST_SESSIONS_CHANGED);
    else if (!info.title || !info.project || !info.flow) free_info(&info);
    return true;
}

/** Make a new, unused session ID from the time and a counter. */
static void new_id(const Zist_Sessions *sessions, char *out, size_t size)
{
    uint64_t stamp = (uint64_t)time(NULL);
    uint32_t salt = (uint32_t)(uv_hrtime() & 0xFFFFF);
    do {
        snprintf(out, size, "s%" PRIx64 "-%05" PRIx32, stamp, salt++ & 0xFFFFF);
    } while (find_index(sessions, out) != SIZE_MAX);
}

/** Forget the active session without saving it. */
static void detach(Zist_Sessions *sessions)
{
    bool had = sessions->active[0] != '\0';
    sessions->active[0] = '\0';
    free(sessions->title);
    sessions->title = NULL;
    sessions->dirty = false;
    sessions->save_due = 0;
    if (had) emit(sessions, ZIST_SESSIONS_ACTIVATED);
}

/** Follow the runner: create a session on a conversation's first message and save its changes. */
static void run_event(const Zist_RunEvent *event, void *context)
{
    Zist_Sessions *sessions = context;
    if (event->replay) return;
    switch (event->type) {
    case ZIST_RUN_STARTED:
        if (!sessions->active[0] && sessions->project && sessions->flow) {
            new_id(sessions, sessions->active, sizeof(sessions->active));
            free(sessions->title);
            sessions->title = title_from(event->text);
            sessions->created = (int64_t)time(NULL);
            emit(sessions, ZIST_SESSIONS_ACTIVATED);
        }
        sessions->dirty = true;
        sessions->save_due = uv_hrtime();
        break;
    case ZIST_RUN_CHECKPOINT:
        if (!sessions->active[0]) break;
        sessions->dirty = true;
        if (!sessions->save_due) sessions->save_due = uv_hrtime() + save_delay_ns;
        break;
    case ZIST_RUN_PAUSED:
    case ZIST_RUN_FINISHED:
        if (!sessions->active[0]) break;
        sessions->dirty = true;
        sessions->save_due = uv_hrtime();
        break;
    case ZIST_RUN_CLEARING:
        zist_sessions_flush(sessions);
        detach(sessions);
        break;
    default:
        break;
    }
}

Zist_Sessions *zist_sessions_create(const char *home, Zist_Runner *runner)
{
    Zist_Sessions *sessions = calloc(1, sizeof(*sessions));
    if (!sessions) return NULL;
    sessions->runner = runner;
    ca_dyn_array_init(&sessions->all, sizeof(Zist_SessionInfo));
    ca_dyn_array_init(&sessions->visible, sizeof(Zist_SessionInfo));
    ca_dyn_array_init(&sessions->observers, sizeof(Observer));
    if (!zist_project_open_home(&sessions->home, home) || !zist_runner_observe(runner, run_event, sessions)) {
        zist_sessions_destroy(sessions);
        return NULL;
    }
    scan(sessions);
    return sessions;
}

bool zist_sessions_observe(Zist_Sessions *sessions, Zist_SessionsObserver observer, void *context)
{
    Observer entry = {.observe = observer, .context = context};
    return observer && ca_dyn_array_push(&sessions->observers, &entry);
}

bool zist_sessions_set_scope(Zist_Sessions *sessions, const char *project, const char *flow)
{
    char *project_copy = copy_text(project), *flow_copy = copy_text(flow);
    if ((project && !project_copy) || (flow && !flow_copy)) {
        free(project_copy);
        free(flow_copy);
        return false;
    }
    zist_sessions_flush(sessions);
    detach(sessions);
    free(sessions->project);
    free(sessions->flow);
    sessions->project = project_copy;
    sessions->flow = flow_copy;
    rebuild_visible(sessions);
    emit(sessions, ZIST_SESSIONS_CHANGED);
    return true;
}

/** Rewrite one stored session file with a new title or flow name. */
static bool rewrite_file(Zist_Sessions *sessions, const char *id, const char *key, const char *value)
{
    char path[96];
    session_path(id, false, path, sizeof(path));
    yyjson_doc *doc = read_document(sessions, id, false);
    yyjson_mut_doc *copy = doc ? yyjson_doc_mut_copy(doc, NULL) : NULL;
    yyjson_doc_free(doc);
    yyjson_mut_val *root = copy ? yyjson_mut_doc_get_root(copy) : NULL;
    bool ok = yyjson_mut_is_obj(root);
    if (ok) {
        yyjson_mut_obj_remove_key(root, key);
        ok = yyjson_mut_obj_add_strcpy(copy, root, key, value);
    }
    char *written = ok ? yyjson_mut_write(copy, 0, NULL) : NULL;
    yyjson_mut_doc_free(copy);
    bool saved = written && zist_project_write_data(&sessions->home, path, written);
    free(written);
    return saved;
}

void zist_sessions_rename_flow(Zist_Sessions *sessions, const char *previous, const char *name)
{
    if (sessions->flow && !strcmp(sessions->flow, previous)) {
        char *flow = copy_text(name);
        if (!flow) return;
        free(sessions->flow);
        sessions->flow = flow;
    }
    Zist_SessionInfo *all = sessions->all.data;
    for (size_t i = 0; i < sessions->all.count; ++i) {
        if (strcmp(all[i].flow, previous) || !rewrite_file(sessions, all[i].id, "flow", name)) continue;
        char *flow = copy_text(name);
        if (!flow) continue;
        free(all[i].flow);
        all[i].flow = flow;
    }
    if (sessions->active[0]) sessions->dirty = true;
    rebuild_visible(sessions);
    emit(sessions, ZIST_SESSIONS_CHANGED);
}

const Zist_SessionInfo *zist_sessions_list(const Zist_Sessions *sessions, size_t *count)
{
    *count = sessions->visible.count;
    return sessions->visible.data;
}

const Zist_SessionInfo *zist_sessions_find(const Zist_Sessions *sessions, const char *id)
{
    return ca_dyn_array_at_const(&sessions->all, find_index(sessions, id));
}

const char *zist_sessions_active(const Zist_Sessions *sessions)
{
    return sessions->active[0] ? sessions->active : NULL;
}

bool zist_sessions_open(Zist_Sessions *sessions, const char *id, const char **error)
{
    *error = NULL;
    const Zist_SessionInfo *info = zist_sessions_find(sessions, id);
    if (!info || !valid_id(id)) {
        *error = "This session no longer exists.";
        return false;
    }
    if (sessions->active[0] && !strcmp(sessions->active, id)) return true;
    if (zist_runner_busy(sessions->runner)) {
        *error = "Wait for the current message to finish, or stop it, before opening another session.";
        return false;
    }
    char *title = copy_text(info->title);
    int64_t created = info->created ? info->created : (int64_t)time(NULL);
    yyjson_doc *doc = title ? read_document(sessions, id, true) : NULL;
    if (!doc) {
        free(title);
        *error = "This session's conversation file is missing or could not be read.";
        return false;
    }
    zist_sessions_flush(sessions);
    bool loaded = zist_runner_load(sessions->runner, yyjson_doc_get_root(doc), error);
    if (loaded) {
        snprintf(sessions->active, sizeof(sessions->active), "%s", id);
        free(sessions->title);
        sessions->title = title;
        sessions->created = created;
        sessions->dirty = false;
        sessions->save_due = 0;
        emit(sessions, ZIST_SESSIONS_ACTIVATED);
    } else {
        free(title);
    }
    yyjson_doc_free(doc);
    return loaded;
}

bool zist_sessions_start_new(Zist_Sessions *sessions)
{
    if (zist_runner_busy(sessions->runner)) return false;
    zist_sessions_flush(sessions);
    if (!zist_runner_reset(sessions->runner)) return false;
    detach(sessions);
    return true;
}

/** Make a title from the first message stored in a session's conversation file, or NULL when it cannot be read. */
static char *stored_title(const Zist_Sessions *sessions, const char *id)
{
    yyjson_doc *doc = read_document(sessions, id, true);
    if (!doc) return NULL;
    yyjson_val *turns = yyjson_obj_get(yyjson_doc_get_root(doc), "turns");
    const char *message = yyjson_get_str(yyjson_obj_get(yyjson_arr_get_first(turns), "message"));
    char *title = message ? title_from(message) : copy_text("Conversation");
    yyjson_doc_free(doc);
    return title;
}

bool zist_sessions_rename(Zist_Sessions *sessions, const char *id, const char *title)
{
    size_t index = find_index(sessions, id);
    if (index == SIZE_MAX || !title) return false;
    bool active = sessions->active[0] && !strcmp(sessions->active, id);
    bool blank = !title[strspn(title, " \t\r\n")];
    char *named = NULL;
    if (!blank) named = title_from(title);
    else if (active) named = title_from(zist_runner_first_message(sessions->runner));
    else named = stored_title(sessions, id);
    if (!named) return false;
    bool saved = active || rewrite_file(sessions, id, "title", named);
    if (!saved) {
        free(named);
        return false;
    }
    Zist_SessionInfo *info = ca_dyn_array_at(&sessions->all, index);
    free(info->title);
    info->title = named;
    if (active) {
        free(sessions->title);
        sessions->title = copy_text(named);
        sessions->dirty = true;
        sessions->save_due = uv_hrtime();
    }
    rebuild_visible(sessions);
    emit(sessions, ZIST_SESSIONS_CHANGED);
    return true;
}

bool zist_sessions_remove(Zist_Sessions *sessions, const char *id)
{
    size_t index = find_index(sessions, id);
    if (index == SIZE_MAX || !valid_id(id)) return false;
    bool active = sessions->active[0] && !strcmp(sessions->active, id);
    if (active && zist_runner_busy(sessions->runner)) return false;
    size_t size = strlen(sessions->home.root) + 128;
    char *path = malloc(size);
    if (!path) return false;
    for (int conversation = 0; conversation < 2; ++conversation) {
        char relative[96];
        session_path(id, !conversation, relative, sizeof(relative));
        snprintf(path, size, "%s/%s", sessions->home.root, relative);
        uv_fs_t request;
        int status = uv_fs_unlink(NULL, &request, path, NULL);
        uv_fs_req_cleanup(&request);
        if (status < 0 && status != UV_ENOENT) {
            free(path);
            return false;
        }
    }
    free(path);
    if (active) {
        detach(sessions);
        zist_runner_reset(sessions->runner);
    }
    free_info(ca_dyn_array_at(&sessions->all, index));
    ca_dyn_array_erase(&sessions->all, index, 1);
    rebuild_visible(sessions);
    emit(sessions, ZIST_SESSIONS_CHANGED);
    return true;
}

bool zist_sessions_tick(Zist_Sessions *sessions)
{
    if (!sessions->dirty || !sessions->save_due) return false;
    if (uv_hrtime() < sessions->save_due) return true;
    if (!save_active(sessions)) {
        sessions->save_due = uv_hrtime() + 10 * save_delay_ns;
        return true;
    }
    return false;
}

bool zist_sessions_flush(Zist_Sessions *sessions)
{
    return !sessions->dirty || !sessions->active[0] || save_active(sessions);
}

void zist_sessions_destroy(Zist_Sessions *sessions)
{
    if (!sessions) return;
    Zist_SessionInfo *all = sessions->all.data;
    for (size_t i = 0; i < sessions->all.count; ++i) free_info(&all[i]);
    ca_dyn_array_destroy(&sessions->all);
    ca_dyn_array_destroy(&sessions->visible);
    ca_dyn_array_destroy(&sessions->observers);
    free(sessions->home.root);
    free(sessions->project);
    free(sessions->flow);
    free(sessions->title);
    free(sessions);
}
