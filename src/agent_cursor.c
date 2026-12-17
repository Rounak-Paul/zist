#include "agent_internal.h"
#include "attachment.h"
#include "cursor_usage.h"
#include "project.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

/*
 * Cursor CLI over the Agent Client Protocol: JSON-RPC 2.0 lines on stdio from `agent acp`.
 *
 * The CLI takes its approval mode and tool permissions from a configuration folder, not from the protocol, and
 * saves every model choice there as the new default. Sessions therefore run with folders of Zist's own under
 * ~/.zist/cursor, one for each access level: the user's configuration is never changed, and a "run everything"
 * setting in it cannot skip Zist's approvals. The sign-in is stored elsewhere and stays shared.
 */

/** A tool call of the active turn, collected from its updates until it can be described. */
typedef struct Call {
    struct Call *next;
    char *id, *label, *detail;
    bool announced, denied;
} Call;

typedef struct {
    Zist_AgentAccess access;
    char *executable, *directory;
    char *config, *data;     /* The access level's configuration folder, and the shared cache folder. */
    char *chosen_model;      /* Set on the session before it is ready. */
    Zist_CliProcess *about;  /* Reads the account, when the usage report was requested. */
    char *account;
    size_t account_length;
    Zist_CursorUsageReader *usage;  /* Reads the plan limits once the account is known. */
    Call *calls;
    char *refusal;           /* Text that ends a turn the service refused, held until the turn's end proves it. */
    bool separate, thinking_seen, thinking_break;
} CursorState;

enum { INITIALIZE = 1, SESSION, MODE, MODEL, PROMPT };

static const char config_file[] = "cli-config.json";
static const char switch_file[] = "grok-switch-opt-out.json";
static const char session_folder[] = "acp-sessions";
static const char automatic_model[] = "default[]";

static const char *const access_folders[ZIST_ACCESS_COUNT] = {"none", "read", "ask", "edit"};
static const char *const session_modes[ZIST_ACCESS_COUNT] = {"ask", "ask", "agent", "agent"};

/* The CLI asks before commands but never before its own edits, so ASK turns its edit tools off: files then change
   only through commands, each of which is approved. */
static const char *const denied_tools[ZIST_ACCESS_COUNT][6] = {
    {"Read(**)", "Write(**)", "Shell(**)", "WebFetch(*)", "Mcp(*:*)"},
    {"Write(**)", "Shell(**)", "Mcp(*:*)"},
    {"Write(**)"},
    {NULL},
};

/** Join a folder and a name into an owned path, or NULL on allocation failure. */
static char *join(const char *folder, const char *name)
{
    size_t size = strlen(folder) + strlen(name) + 2;
    char *path = malloc(size);
    if (path) snprintf(path, size, "%s/%s", folder, name);
    return path;
}

/** Allocate a JSON-RPC message; a zero ID makes it a notification. params receives its parameter object. */
static yyjson_mut_doc *request(const char *method, unsigned id, yyjson_mut_val **params)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return NULL;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    if (!root || !yyjson_mut_obj_add_str(doc, root, "jsonrpc", "2.0") ||
        !yyjson_mut_obj_add_str(doc, root, "method", method) ||
        (id && !yyjson_mut_obj_add_uint(doc, root, "id", id)) ||
        !(*params = yyjson_mut_obj_add_obj(doc, root, "params"))) {
        yyjson_mut_doc_free(doc);
        return NULL;
    }
    yyjson_mut_doc_set_root(doc, root);
    return doc;
}

/** Send a request about the open session with one further string parameter, unless key is NULL. */
static bool session_request(Zist_Agent *agent, const char *method, unsigned id, const char *key, const char *value)
{
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request(method, id, &params);
    if (!doc) return false;
    if (!yyjson_mut_obj_add_str(doc, params, "sessionId", agent->session) ||
        (key && !yyjson_mut_obj_add_str(doc, params, key, value))) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/* ---- Private configuration ---- */

/** Build the configuration of an access level: ask for everything that its permissions do not deny. */
static yyjson_mut_doc *access_config(Zist_AgentAccess access)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return NULL;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_val *permissions = root ? yyjson_mut_obj_add_obj(doc, root, "permissions") : NULL;
    yyjson_mut_val *allow = permissions ? yyjson_mut_obj_add_arr(doc, permissions, "allow") : NULL;
    yyjson_mut_val *deny = allow ? yyjson_mut_obj_add_arr(doc, permissions, "deny") : NULL;
    bool complete = deny != NULL;
    for (const char *const *tool = denied_tools[access]; complete && *tool; ++tool) {
        complete = yyjson_mut_arr_add_str(doc, deny, *tool);
    }
    yyjson_mut_val *editor = complete ? yyjson_mut_obj_add_obj(doc, root, "editor") : NULL;
    yyjson_mut_val *sandbox = editor ? yyjson_mut_obj_add_obj(doc, root, "sandbox") : NULL;
    if (sandbox && yyjson_mut_obj_add_bool(doc, editor, "vimMode", false) &&
        yyjson_mut_obj_add_str(doc, sandbox, "mode", "disabled") &&
        yyjson_mut_obj_add_uint(doc, root, "version", 1) &&
        yyjson_mut_obj_add_str(doc, root, "approvalMode", "allowlist")) {
        return doc;
    }
    yyjson_mut_doc_free(doc);
    return NULL;
}

/** Report whether a stored configuration still grants exactly what the expected one does. */
static bool same_permissions(const char *stored, yyjson_mut_doc *expected)
{
    yyjson_doc *doc = stored ? yyjson_read(stored, strlen(stored), 0) : NULL;
    if (!doc) return false;
    yyjson_val *root = yyjson_doc_get_root(doc);
    yyjson_mut_doc *copy = yyjson_mut_doc_new(NULL);
    const char *approval = zist_json_str(root, "approvalMode");
    const char *sandbox = zist_json_str(yyjson_obj_get(root, "sandbox"), "mode");
    bool same = copy && approval && !strcmp(approval, "allowlist") && sandbox && !strcmp(sandbox, "disabled") &&
                yyjson_mut_equals(yyjson_val_mut_copy(copy, yyjson_obj_get(root, "permissions")),
                                  yyjson_mut_obj_get(yyjson_mut_doc_get_root(expected), "permissions"));
    yyjson_mut_doc_free(copy);
    yyjson_doc_free(doc);
    return same;
}

/**
 * Create the access level's folder under the home folder and make its configuration enforce that level. The folder
 * also opts out of the CLI replacing itself with Grok Build in the background, which is the user's choice to make.
 */
static bool prepare_config(CursorState *state)
{
    Zist_Project home;
    if (!zist_project_open_home(&home, NULL)) return false;
    char folder[64], sessions[96], file[96], opt_out[96];
    snprintf(folder, sizeof(folder), ".zist/cursor/%s", access_folders[state->access]);
    snprintf(sessions, sizeof(sessions), "%s/%s", folder, session_folder);
    snprintf(file, sizeof(file), "%s/%s", folder, config_file);
    snprintf(opt_out, sizeof(opt_out), "%s/%s", folder, switch_file);
    const char *const folders[] = {".zist", ".zist/cursor", ".zist/cursor/data", folder, sessions};
    bool ready = true;
    for (size_t i = 0; ready && i < sizeof(folders) / sizeof(folders[0]); ++i) {
        ready = zist_project_ensure_directory(&home, folders[i]);
    }
    yyjson_mut_doc *expected = ready ? access_config(state->access) : NULL;
    char *stored = expected ? zist_project_read_data(&home, file) : NULL;
    ready = expected != NULL;
    if (ready && !same_permissions(stored, expected)) {
        char *json = yyjson_mut_write(expected, YYJSON_WRITE_PRETTY, NULL);
        ready = json && zist_project_write_data(&home, file, json);
        free(json);
    }
    free(stored);
    stored = ready ? zist_project_read_data(&home, opt_out) : NULL;
    if (ready && !stored) ready = zist_project_write_data(&home, opt_out, "{\"schema\":1}\n");
    free(stored);
    yyjson_mut_doc_free(expected);
    state->config = ready ? join(home.root, folder) : NULL;
    state->data = ready ? join(home.root, ".zist/cursor/data") : NULL;
    free(home.root);
    return state->config && state->data;
}

/** Bring a stored session over from the access level it last ran with. One that is nowhere fails to load later. */
static void adopt_session(const CursorState *state, const char *id)
{
    if (strpbrk(id, "/\\") || !strcmp(id, "..")) return;
    char *sessions = join(state->config, session_folder);
    char *target = sessions ? join(sessions, id) : NULL;
    uv_fs_t call;
    bool found = target && uv_fs_stat(NULL, &call, target, NULL) >= 0;
    uv_fs_req_cleanup(&call);
    for (int i = 0; target && !found && i < ZIST_ACCESS_COUNT; ++i) {
        char relative[64];
        snprintf(relative, sizeof(relative), "../%s/%s", access_folders[i], session_folder);
        char *folder = join(state->config, relative);
        char *source = folder ? join(folder, id) : NULL;
        found = source && uv_fs_rename(NULL, &call, source, target, NULL) >= 0;
        uv_fs_req_cleanup(&call);
        free(source);
        free(folder);
    }
    free(target);
    free(sessions);
}

/** Remove a session that only read the account or the models. One that ran a turn has more files and stays. */
static void discard_session(const CursorState *state, const char *id)
{
    char *sessions = join(state->config, session_folder);
    char *folder = sessions && !strpbrk(id, "/\\") ? join(sessions, id) : NULL;
    char *details = folder ? join(folder, "meta.json") : NULL;
    uv_fs_t call;
    if (details) {
        uv_fs_unlink(NULL, &call, details, NULL);
        uv_fs_req_cleanup(&call);
        uv_fs_rmdir(NULL, &call, folder, NULL);
        uv_fs_req_cleanup(&call);
    }
    free(details);
    free(folder);
    free(sessions);
}

/** Return the model ID chosen as the default in the user's own Cursor configuration, or NULL. */
static char *user_model(void)
{
    const char *folder = getenv("CURSOR_CONFIG_DIR"), *shared = getenv("XDG_CONFIG_HOME");
    char *owned = NULL;
    if (!folder || !*folder) {
        char home[4096];
        size_t size = sizeof(home);
        if (shared && *shared) owned = join(shared, "cursor");
        else if (uv_os_homedir(home, &size) >= 0) owned = join(home, ".cursor");
        folder = owned;
    }
    Zist_Project project;
    char *json = NULL, *model = NULL;
    if (folder && zist_project_open_home(&project, folder)) {
        json = zist_project_read_data(&project, config_file);
        free(project.root);
    }
    free(owned);
    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    yyjson_val *selected = yyjson_obj_get(yyjson_doc_get_root(doc), "selectedModel");
    const char *id = zist_json_str(selected, "modelId");
    if (id && *id) {
        size_t length = 0, index, count;
        yyjson_val *parameter;
        zist_agent_append(&model, &length, id);
        zist_agent_append(&model, &length, "[");
        yyjson_arr_foreach(yyjson_obj_get(selected, "parameters"), index, count, parameter) {
            const char *name = zist_json_str(parameter, "id"), *value = zist_json_str(parameter, "value");
            if (!name || !value) continue;
            if (index) zist_agent_append(&model, &length, ",");
            zist_agent_append(&model, &length, name);
            zist_agent_append(&model, &length, "=");
            zist_agent_append(&model, &length, value);
        }
        zist_agent_append(&model, &length, "]");
    }
    yyjson_doc_free(doc);
    free(json);
    return model;
}

/* ---- Account ---- */

/** Collect the pretty-printed account report. */
static void account_line(const char *line, void *context)
{
    CursorState *state = ((Zist_Agent *)context)->driver_state;
    zist_agent_append(&state->account, &state->account_length, line);
    zist_agent_append(&state->account, &state->account_length, "\n");
}

/** Publish the plan limits, or where to see them when they could not be read. */
static void limits_read(const Zist_CursorUsage *usage, void *context)
{
    Zist_Agent *agent = context;
    CursorState *state = agent->driver_state;
    state->usage = NULL;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ALLOWANCE, .allowance = {
        .on_demand = usage && usage->on_demand[0] ? usage->on_demand : NULL}});
    if (!usage) {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA_SNAPSHOT,
            .text = "Could not read the plan limits. See them at cursor.com/dashboard."});
        return;
    }
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA_SNAPSHOT});
    const struct { const char *id, *name; double used; } limits[] = {
        {"included", "Included", usage->included}, {"auto", "Auto", usage->automatic}, {"api", "API", usage->api},
    };
    for (size_t i = 0; i < sizeof(limits) / sizeof(limits[0]); ++i) {
        if (isnan(limits[i].used)) continue;
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA, .id = limits[i].id, .quota = {
            .name = limits[i].name, .used_percent = limits[i].used,
            .resets_on = usage->resets[0] ? usage->resets : NULL}});
    }
}

/** Publish the account, then read its plan limits if someone is signed in. */
static void account_ended(int status, void *context)
{
    (void)status;
    Zist_Agent *agent = context;
    CursorState *state = agent->driver_state;
    state->about = NULL;
    yyjson_doc *doc = state->account ? yyjson_read(state->account, state->account_length, 0) : NULL;
    yyjson_val *report = yyjson_doc_get_root(doc);
    bool signed_in = zist_json_str(report, "userEmail") != NULL;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACCOUNT, .text = signed_in ? "cursor" : NULL,
        .detail = signed_in ? zist_json_str(report, "subscriptionTier") : NULL});
    if (signed_in) {
        state->usage = zist_cursor_usage_read(state->executable, state->config, state->data, limits_read, agent);
        if (!state->usage) limits_read(NULL, agent);
    } else {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA_SNAPSHOT,
            .text = "Sign in to Cursor CLI to see the plan limits."});
    }
    yyjson_doc_free(doc);
    free(state->account);
    state->account = NULL;
    state->account_length = 0;
}

/** Start the CLI with arguments, in Zist's own configuration and cache folders. */
static Zist_CliProcess *launch(Zist_Agent *agent, char **args, void (*line)(const char *, void *),
                               void (*ended)(int, void *))
{
    CursorState *state = agent->driver_state;
    const Zist_CliVariable variables[] = {
        {"CURSOR_CONFIG_DIR", state->config}, {"CURSOR_DATA_DIR", state->data}, {NULL, NULL},
    };
    return zist_cli_start(state->executable, args, state->directory, variables, line, ended, agent);
}

/** Read the signed-in account, its plan, and its limits again. */
static bool refresh(Zist_Agent *agent)
{
    CursorState *state = agent->driver_state;
    if (state->about || state->usage) return true;
    char *args[] = {state->executable, "about", "--format", "json", NULL};
    state->about = launch(agent, args, account_line, account_ended);
    zist_cli_close_input(state->about);
    return state->about != NULL;
}

/* ---- Connecting ---- */

/** Start the ACP server and negotiate the protocol. */
static bool start(Zist_Agent *agent, const char *executable, const Zist_AgentOptions *options)
{
    CursorState *state = calloc(1, sizeof(*state));
    agent->driver_state = state;
    if (!state || (unsigned)options->access >= ZIST_ACCESS_COUNT) return false;
    state->access = options->access;
    state->executable = zist_agent_copy(executable);
    if (!state->executable || !prepare_config(state)) return false;
    state->directory = zist_agent_copy(options->directory ? options->directory : state->config);
    if (!state->directory) return false;
    if (agent->session) adopt_session(state, agent->session);

    /* Running an agent here already means trusting the folder; the answer is kept in Zist's own cache folder. */
    char *args[] = {state->executable, "--trust", "--sandbox", "disabled", "acp", NULL};
    agent->process = launch(agent, args, zist_agent_receive_line, zist_agent_process_ended);
    if (!agent->process) return false;
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request("initialize", INITIALIZE, &params);
    if (!doc) return false;
    yyjson_mut_val *capabilities = yyjson_mut_obj_add_obj(doc, params, "clientCapabilities");
    yyjson_mut_val *files = capabilities ? yyjson_mut_obj_add_obj(doc, capabilities, "fs") : NULL;
    yyjson_mut_val *client = files ? yyjson_mut_obj_add_obj(doc, params, "clientInfo") : NULL;
    if (!client || !yyjson_mut_obj_add_uint(doc, params, "protocolVersion", 1) ||
        !yyjson_mut_obj_add_bool(doc, files, "readTextFile", false) ||
        !yyjson_mut_obj_add_bool(doc, files, "writeTextFile", false) ||
        !yyjson_mut_obj_add_bool(doc, capabilities, "terminal", false) ||
        !yyjson_mut_obj_add_str(doc, client, "name", "zist") ||
        !yyjson_mut_obj_add_str(doc, client, "title", "Zist") ||
        !yyjson_mut_obj_add_str(doc, client, "version", "0.1.0")) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    if (!zist_agent_write(agent, doc)) return false;
    if (options->usage_report) refresh(agent);
    return true;
}

/** Report why the session cannot be used. Its process stays until the owner closes it. */
static void fail(Zist_Agent *agent, const char *text)
{
    zist_cli_ready(agent->process);
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ERROR, .text = text});
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_MODELS_END});
}

/** Return the most specific text of a failed reply. */
static const char *error_text(yyjson_val *message, const char *otherwise)
{
    enum { AUTHENTICATION_REQUIRED = -32000 };
    yyjson_val *error = yyjson_obj_get(message, "error");
    if (yyjson_get_int(yyjson_obj_get(error, "code")) == AUTHENTICATION_REQUIRED) {
        return "Cursor is not signed in. Run `agent login`, then try again.";
    }
    yyjson_val *data = yyjson_obj_get(error, "data");
    const char *text = zist_json_str(data, "details");
    if (!text) text = zist_json_str(data, "message");
    if (!text) text = zist_json_str(error, "message");
    return text ? text : otherwise;
}

/** Open a new session, or load the one being resumed. */
static bool open_session(Zist_Agent *agent)
{
    CursorState *state = agent->driver_state;
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request(agent->session ? "session/load" : "session/new", SESSION, &params);
    if (!doc) return false;
    if ((agent->session && !yyjson_mut_obj_add_str(doc, params, "sessionId", agent->session)) ||
        !yyjson_mut_obj_add_str(doc, params, "cwd", state->directory) ||
        !yyjson_mut_obj_add_arr(doc, params, "mcpServers")) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/**
 * Find a model among those offered. IDs carry settings in brackets that change between CLI versions, so a name
 * without an exact match takes the offered settings. Returns NULL when the model is not offered.
 */
static const char *offered_model(yyjson_val *models, const char *wanted)
{
    const char *close = NULL;
    size_t length = strcspn(wanted, "["), index, count;
    yyjson_val *model;
    yyjson_arr_foreach(models, index, count, model) {
        const char *id = zist_json_str(model, "modelId");
        if (!id) continue;
        if (!strcmp(id, wanted)) return id;
        if (!close && strcspn(id, "[") == length && !strncmp(id, wanted, length)) close = id;
    }
    return close;
}

/** Choose the session's model: the requested one, else the user's default in Cursor, else Cursor's automatic one. */
static char *choose_model(const Zist_Agent *agent, yyjson_val *models)
{
    if (agent->model) {
        const char *offered = offered_model(models, agent->model);
        return zist_agent_copy(offered ? offered : agent->model);
    }
    char *preferred = user_model();
    const char *offered = preferred ? offered_model(models, preferred) : NULL;
    char *chosen = zist_agent_copy(offered ? offered : offered_model(models, automatic_model));
    free(preferred);
    return chosen;
}

/** Publish the opened session and its models, then restrict it to the mode of its access level. */
static void session_opened(Zist_Agent *agent, yyjson_val *message)
{
    CursorState *state = agent->driver_state;
    yyjson_val *result = yyjson_obj_get(message, "result");
    const char *id = agent->session ? agent->session : zist_json_str(result, "sessionId");
    if (!result || !zist_agent_set_session(agent, id)) {
        fail(agent, error_text(message, "Could not open a Cursor session."));
        return;
    }
    yyjson_val *offered = yyjson_obj_get(result, "models");
    yyjson_val *models = yyjson_obj_get(offered, "availableModels"), *model;
    size_t index, count;
    free(state->chosen_model);
    state->chosen_model = choose_model(agent, models);
    yyjson_arr_foreach(models, index, count, model) {
        const char *name = zist_json_str(model, "modelId");
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_MODEL, .id = name,
            .text = zist_json_str(model, "name"),
            .success = name && state->chosen_model && !strcmp(name, state->chosen_model)});
    }
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_MODELS_END});
    if (!session_request(agent, "session/set_mode", MODE, "modeId", session_modes[state->access])) {
        fail(agent, "Could not set the Cursor session's mode.");
    }
}

/* ---- Turns ---- */

/** Release the tool calls and held text of the last turn. */
static void clear_turn(CursorState *state)
{
    while (state->calls) {
        Call *call = state->calls;
        state->calls = call->next;
        free(call->id);
        free(call->label);
        free(call->detail);
        free(call);
    }
    free(state->refusal);
    state->refusal = NULL;
    state->separate = state->thinking_seen = state->thinking_break = false;
}

/** Submit a turn: base64 images first, then the text. */
static bool send_prompt(Zist_Agent *agent, const Zist_AgentInput *input)
{
    clear_turn(agent->driver_state);
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request("session/prompt", PROMPT, &params);
    if (!doc) return false;
    yyjson_mut_val *prompt = yyjson_mut_obj_add_str(doc, params, "sessionId", agent->session) ?
                             yyjson_mut_obj_add_arr(doc, params, "prompt") : NULL;
    bool complete = prompt != NULL;
    for (size_t i = 0; complete && i < input->image_count; ++i) {
        const char *error;
        char *data = zist_attachment_base64(input->images[i].path, ZIST_ATTACHMENT_IMAGE_LIMIT, &error);
        yyjson_mut_val *image = data ? yyjson_mut_arr_add_obj(doc, prompt) : NULL;
        complete = image && yyjson_mut_obj_add_str(doc, image, "type", "image") &&
                   yyjson_mut_obj_add_strcpy(doc, image, "mimeType", input->images[i].media_type) &&
                   yyjson_mut_obj_add_strcpy(doc, image, "data", data);
        free(data);
    }
    yyjson_mut_val *text = complete ? yyjson_mut_arr_add_obj(doc, prompt) : NULL;
    if (!text || !yyjson_mut_obj_add_str(doc, text, "type", "text") ||
        !yyjson_mut_obj_add_str(doc, text, "text", input->text)) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/** Answer a permission request with one of its options, or as cancelled when option is NULL. */
static bool answer(Zist_Agent *agent, yyjson_val *incoming, const char *option)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return false;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_val *id = yyjson_val_mut_copy(doc, yyjson_obj_get(incoming, "id"));
    yyjson_mut_val *result = root ? yyjson_mut_obj_add_obj(doc, root, "result") : NULL;
    yyjson_mut_val *outcome = result ? yyjson_mut_obj_add_obj(doc, result, "outcome") : NULL;
    if (!outcome || !id || !yyjson_mut_obj_add_str(doc, root, "jsonrpc", "2.0") ||
        !yyjson_mut_obj_add_val(doc, root, "id", id) ||
        !yyjson_mut_obj_add_str(doc, outcome, "outcome", option ? "selected" : "cancelled") ||
        (option && !yyjson_mut_obj_add_str(doc, outcome, "optionId", option))) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    yyjson_mut_doc_set_root(doc, root);
    return zist_agent_write(agent, doc);
}

/** Return the active turn's tool call with an ID, or NULL. */
static Call *find_call(CursorState *state, const char *id)
{
    Call *call = state->calls;
    while (call && (!id || strcmp(call->id, id))) call = call->next;
    return call;
}

/** Allow or refuse one tool call, never anything beyond it. */
static bool approve(Zist_Agent *agent, yyjson_val *incoming, bool allow)
{
    yyjson_val *params = yyjson_obj_get(incoming, "params"), *option;
    const char *wanted = allow ? "allow_once" : "reject_once", *chosen = NULL;
    size_t index, count;
    yyjson_arr_foreach(yyjson_obj_get(params, "options"), index, count, option) {
        const char *kind = zist_json_str(option, "kind");
        if (!chosen && kind && !strcmp(kind, wanted)) chosen = zist_json_str(option, "optionId");
    }
    Call *call = find_call(agent->driver_state, zist_json_str(yyjson_obj_get(params, "toolCall"), "toolCallId"));
    if (call) call->denied = !allow;
    return answer(agent, incoming, chosen);
}

/** Cancel the active turn. The protocol wants every open permission request answered as cancelled first. */
static bool interrupt(Zist_Agent *agent)
{
    if (agent->cancelled) return true;
    for (Zist_Approval *entry = agent->approvals; entry; entry = entry->next) {
        answer(agent, yyjson_doc_get_root(entry->request), NULL);
    }
    agent->cancelled = session_request(agent, "session/cancel", 0, NULL, NULL);
    return agent->cancelled;
}

/** Emit reply text, separating passages split by tools or reasoning with a blank line. */
static void emit_reply(Zist_Agent *agent, CursorState *state, const char *text)
{
    if (state->separate || !agent->streamed) {
        while (*text == '\n') ++text;
        if (!*text) return;
        if (agent->streamed) zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_TEXT, .text = "\n\n"});
    }
    state->separate = false;
    agent->streamed = true;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_TEXT, .text = text});
}

/** Emit text held as a possible refusal, once the turn went on after it. */
static void release_refusal(Zist_Agent *agent, CursorState *state)
{
    char *text = state->refusal;
    if (!text) return;
    state->refusal = NULL;
    state->separate = true;
    emit_reply(agent, state, text);
    free(text);
}

/**
 * Recognize the text the CLI writes in place of a reply when the service refuses a turn; the turn itself still
 * reports success. limited is set when it was refused for the account's plan.
 */
static bool is_refusal(const char *text, bool *limited)
{
    static const struct { const char *text; bool limited; } refusals[] = {
        {"Upgrade your plan to continue", true}, {"Add a payment method to continue", true},
        {"Please sign in to continue", false}, {"Check your settings to continue", false},
    };
    *limited = false;
    for (size_t i = 0; i < sizeof(refusals) / sizeof(refusals[0]); ++i) {
        if (strcmp(text, refusals[i].text)) continue;
        *limited = refusals[i].limited;
        return true;
    }
    return !strncmp(text, "Error: ", 7);
}

/** Take a piece of the reply, holding back what may be a refusal. */
static void receive_reply(Zist_Agent *agent, CursorState *state, const char *text)
{
    bool limited;
    release_refusal(agent, state);
    if (!strncmp(text, "\n\n", 2) && is_refusal(text + 2, &limited)) state->refusal = zist_agent_copy(text + 2);
    if (!state->refusal) emit_reply(agent, state, text);
}

/** Publish a reasoning delta, separating it from an earlier passage of reasoning. */
static void receive_thought(Zist_Agent *agent, CursorState *state, const char *text)
{
    if (state->thinking_break && state->thinking_seen) {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = "\n\n"});
    }
    state->thinking_break = false;
    state->thinking_seen = true;
    state->separate = agent->streamed;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = text});
}

/** Name a tool call's kind the way the chat shows tool activity; NULL when its title says more. */
static const char *activity_label(const char *kind)
{
    static const char *const labels[][2] = {
        {"execute", "Command"}, {"edit", "Edit files"}, {"delete", "Delete"}, {"move", "Move"},
        {"read", "Read"}, {"search", "Search"}, {"fetch", "WebFetch"},
    };
    for (size_t i = 0; kind && i < sizeof(labels) / sizeof(labels[0]); ++i) {
        if (!strcmp(kind, labels[i][0])) return labels[i][1];
    }
    return NULL;
}

/** Replace an owned string with a copy, keeping the old one when the copy fails. */
static void replace(char **text, const char *value)
{
    char *copy = zist_agent_copy(value);
    if (!copy) return;
    free(*text);
    *text = copy;
}

/** Merge what an update says about a tool call into its record, which is added when new. */
static Call *track_call(CursorState *state, yyjson_val *update)
{
    const char *id = zist_json_str(update, "toolCallId");
    if (!id) return NULL;
    Call *call = find_call(state, id);
    if (!call) {
        call = calloc(1, sizeof(*call));
        if (!call || !(call->id = zist_agent_copy(id))) {
            free(call);
            return NULL;
        }
        call->next = state->calls;
        state->calls = call;
    }
    const char *title = zist_json_str(update, "title");
    const char *label = activity_label(zist_json_str(update, "kind"));
    if (label || (title && !call->label)) replace(&call->label, label ? label : title);
    static const char *const inputs[] = {"command", "path", "pattern", "query", "url"};
    yyjson_val *input = yyjson_obj_get(update, "rawInput");
    for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        const char *value = zist_json_str(input, inputs[i]);
        if (!value || !*value) continue;
        replace(&call->detail, value);
        break;
    }
    return call;
}

/** Publish that a tool call started, once. */
static void announce_call(Zist_Agent *agent, Call *call)
{
    if (call->announced) return;
    call->announced = true;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACTIVITY, .id = call->id,
        .text = call->label, .detail = call->detail});
}

/** Append each line of [text, end) after a sign. */
static void append_lines(char **output, size_t *length, const char *sign, const char *text, const char *end)
{
    while (text < end) {
        const char *newline = memchr(text, '\n', (size_t)(end - text));
        const char *next = newline ? newline + 1 : end;
        zist_agent_append(output, length, sign);
        zist_agent_append_bytes(output, length, text, (size_t)((newline ? newline : end) - text));
        zist_agent_append(output, length, "\n");
        text = next;
    }
}

/** Append the lines an edit removed and added, leaving out the unchanged ones around them. */
static void append_diff(char **output, size_t *length, yyjson_val *diff)
{
    const char *path = zist_json_str(diff, "path");
    const char *before = zist_json_str(diff, "oldText"), *after = zist_json_str(diff, "newText");
    if (!before) before = "";
    if (!after) after = "";
    if (!strncmp(before, "-- ", 3) && !strncmp(after, "++ ", 3)) {
        /* A created or deleted file comes with the header lines of a patch. */
        before += strcspn(before, "\n");
        after += strcspn(after, "\n");
        if (*before) ++before;
        if (*after) ++after;
    }
    const char *before_end = before + strlen(before), *after_end = after + strlen(after);
    for (;;) {
        size_t line = strcspn(before, "\n") + 1;
        if (line > (size_t)(before_end - before) || line > (size_t)(after_end - after) ||
            memcmp(before, after, line)) break;
        before += line;
        after += line;
    }
    const char *before_line = before_end, *after_line = after_end;
    while (before_line > before && after_line > after && before_line[-1] == after_line[-1]) {
        --before_line;
        --after_line;
        bool starts_before = before_line == before || before_line[-1] == '\n';
        bool starts_after = after_line == after || after_line[-1] == '\n';
        if (starts_before && starts_after) {
            before_end = before_line;
            after_end = after_line;
        }
    }
    if (*length) zist_agent_append(output, length, "\n");
    if (path) {
        zist_agent_append(output, length, path);
        zist_agent_append(output, length, "\n");
    }
    append_lines(output, length, "-", before, before_end);
    append_lines(output, length, "+", after, after_end);
}

/** Gather what a finished tool call printed, read, or changed; NULL when it reported nothing. */
static char *call_output(yyjson_val *update)
{
    static const char *const outputs[] = {"stdout", "stderr", "content", "error"};
    char *output = NULL;
    size_t length = 0, index, count;
    yyjson_val *raw = yyjson_obj_get(update, "rawOutput"), *part;
    for (size_t i = 0; i < sizeof(outputs) / sizeof(outputs[0]); ++i) {
        const char *text = zist_json_str(raw, outputs[i]);
        if (text && *text) zist_agent_append(&output, &length, text);
    }
    yyjson_arr_foreach(yyjson_obj_get(update, "content"), index, count, part) {
        const char *type = zist_json_str(part, "type");
        const char *text = zist_json_str(yyjson_obj_get(part, "content"), "text");
        if (type && !strcmp(type, "diff")) append_diff(&output, &length, part);
        else if (text && *text) zist_agent_append(&output, &length, text);
    }
    return output;
}

/** Follow a tool call from its first mention to its result. */
static void receive_call(Zist_Agent *agent, CursorState *state, yyjson_val *update)
{
    Call *call = track_call(state, update);
    if (!call) return;
    state->separate = agent->streamed;
    state->thinking_break = true;
    const char *status = zist_json_str(update, "status");
    if (!status || !strcmp(status, "pending")) return;
    announce_call(agent, call);
    bool failed = !strcmp(status, "failed");
    if (!failed && strcmp(status, "completed")) return;
    char *output = call_output(update);
    yyjson_val *code = yyjson_obj_get(yyjson_obj_get(update, "rawOutput"), "exitCode");
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACTIVITY, .id = call->id, .text = call->label,
        .detail = output ? output : call->denied ? "Denied." : NULL, .success = true,
        .error = failed || call->denied || (yyjson_is_int(code) && yyjson_get_int(code) != 0)});
    free(output);
}

/** Dispatch one update of the active turn. The history a loaded session replays arrives before any turn. */
static void receive_update(Zist_Agent *agent, yyjson_val *params)
{
    const char *session = zist_json_str(params, "sessionId");
    yyjson_val *update = yyjson_obj_get(params, "update");
    const char *type = zist_json_str(update, "sessionUpdate");
    if (!agent->busy || !type || !session || strcmp(session, agent->session)) return;
    CursorState *state = agent->driver_state;
    const char *text = zist_json_str(yyjson_obj_get(update, "content"), "text");
    if (!strcmp(type, "agent_message_chunk")) {
        if (text && *text) receive_reply(agent, state, text);
    } else if (!strcmp(type, "agent_thought_chunk")) {
        release_refusal(agent, state);
        if (text && *text) receive_thought(agent, state, text);
    } else if (!strcmp(type, "tool_call") || !strcmp(type, "tool_call_update")) {
        release_refusal(agent, state);
        receive_call(agent, state, update);
    }
}

/** Route a permission request to the observer, describing it with what its tool call has said so far. */
static void receive_permission(Zist_Agent *agent, yyjson_val *message)
{
    CursorState *state = agent->driver_state;
    yyjson_val *params = yyjson_obj_get(message, "params");
    yyjson_val *tool = yyjson_obj_get(params, "toolCall");
    const char *session = zist_json_str(params, "sessionId");
    if (!agent->busy || agent->cancelled || !session || strcmp(session, agent->session)) {
        answer(agent, message, NULL);
        return;
    }
    Call *call = track_call(state, tool);
    if (call) announce_call(agent, call);
    const char *detail = call && call->detail ? call->detail : zist_json_str(tool, "title");
    char *key = yyjson_val_write(yyjson_obj_get(message, "id"), 0, NULL);
    if (key) zist_agent_request_approval(agent, message, key, call && call->label ? call->label : "tool", detail);
    else answer(agent, message, NULL);
    free(key);
}

/** Decline a request Zist has no answer for, so that the CLI does not wait for one. */
static void reject_request(Zist_Agent *agent, yyjson_val *id, const char *method)
{
    char *key = yyjson_val_write(id, 0, NULL);
    if (!key) return;
    const char *reply = !strcmp(method, "cursor/ask_question") ?
        "\"result\":{\"outcome\":{\"outcome\":\"skipped\",\"reason\":\"Questions cannot be answered here. Ask in "
        "your reply instead.\"}}" :
        "\"error\":{\"code\":-32601,\"message\":\"Unsupported client request\"}";
    char response[512];
    int length = snprintf(response, sizeof(response), "{\"jsonrpc\":\"2.0\",\"id\":%s,%s}", key, reply);
    if (length > 0 && (size_t)length < sizeof(response)) zist_cli_write(agent->process, response);
    free(key);
}

/** Publish a turn's tokens, which newer CLI versions attach to its result. */
static void emit_usage(Zist_Agent *agent, yyjson_val *usage)
{
    if (!yyjson_is_obj(usage)) return;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_USAGE, .usage = {
        .input = zist_json_uint(usage, "inputTokens"),
        .output = zist_json_uint(usage, "outputTokens"),
        .cached_input = zist_json_uint(usage, "cachedReadTokens"),
        .cache_write = zist_json_uint(usage, "cachedWriteTokens"),
        .reasoning = zist_json_uint(usage, "thoughtTokens"),
    }});
}

/** Finish the turn its reply ends, as a failure when the service refused it. */
static void turn_ended(Zist_Agent *agent, yyjson_val *message)
{
    static const char *const reasons[][2] = {
        {"cancelled", "Cancelled"}, {"refusal", "The model refused this request."},
        {"max_tokens", "The reply reached the model's length limit."},
        {"max_turn_requests", "The turn reached Cursor's request limit."},
    };
    CursorState *state = agent->driver_state;
    yyjson_val *result = yyjson_obj_get(message, "result");
    if (!agent->busy) return;
    if (!result) {
        zist_agent_finish(agent, false, error_text(message, "The Cursor turn failed."));
        return;
    }
    emit_usage(agent, yyjson_obj_get(result, "usage"));
    const char *stop = zist_json_str(result, "stopReason"), *reason = NULL;
    for (size_t i = 0; stop && i < sizeof(reasons) / sizeof(reasons[0]); ++i) {
        if (!strcmp(stop, reasons[i][0])) reason = reasons[i][1];
    }
    if (!reason && state->refusal) {
        is_refusal(state->refusal, &agent->limited);
        reason = state->refusal;
    }
    zist_agent_finish(agent, reason == NULL, reason ? reason : stop);
}

/** Dispatch one protocol message and advance the session towards being ready. */
static void receive(Zist_Agent *agent, yyjson_val *message)
{
    CursorState *state = agent->driver_state;
    const char *method = zist_json_str(message, "method");
    yyjson_val *id = yyjson_obj_get(message, "id");
    if (method) {
        if (!strcmp(method, "session/update")) receive_update(agent, yyjson_obj_get(message, "params"));
        else if (!strcmp(method, "session/request_permission")) receive_permission(agent, message);
        else if (id) reject_request(agent, id, method);
        return;
    }
    bool succeeded = yyjson_obj_get(message, "result") != NULL;
    switch (yyjson_get_uint(id)) {
    case INITIALIZE:
        if (!succeeded || !open_session(agent)) fail(agent, error_text(message, "Cursor initialization failed."));
        break;
    case SESSION:
        session_opened(agent, message);
        break;
    case MODE:
        if (!succeeded) fail(agent, error_text(message, "Could not set the Cursor session's mode."));
        else if (!state->chosen_model) zist_agent_ready(agent);
        else if (!session_request(agent, "session/set_model", MODEL, "modelId", state->chosen_model)) {
            fail(agent, "Could not set the Cursor session's model.");
        }
        break;
    case MODEL:
        if (succeeded) zist_agent_ready(agent);
        else fail(agent, error_text(message, "Could not set the Cursor session's model."));
        break;
    case PROMPT:
        turn_ended(agent, message);
        break;
    default:
        break;
    }
}

/** Release state owned by the Cursor protocol adapter. */
static void dispose(Zist_Agent *agent)
{
    CursorState *state = agent->driver_state;
    if (!state) return;
    zist_cli_stop(state->about, true);
    zist_cursor_usage_cancel(state->usage);
    if (state->access == ZIST_ACCESS_NONE && state->config && agent->session) discard_session(state, agent->session);
    clear_turn(state);
    free(state->account);
    free(state->chosen_model);
    free(state->executable);
    free(state->directory);
    free(state->config);
    free(state->data);
    free(state);
}

const Zist_AgentDriver zist_cursor_driver = {
    .start = start, .receive = receive, .send = send_prompt, .interrupt = interrupt,
    .approve = approve, .refresh = refresh, .dispose = dispose,
};
