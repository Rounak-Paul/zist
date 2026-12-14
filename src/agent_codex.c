#include "agent_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *turn;
    Zist_AgentInput *pending;
    Zist_AgentAccess access;
    bool isolated, thread_open, quota_pending;
    bool item_streamed, separate;
    bool thinking_seen, thinking_break, reasoning_streamed;
} CodexState;

static const char *const sandbox_modes[ZIST_ACCESS_COUNT] = {
    "read-only", "read-only", "workspace-write", "workspace-write",
};
static const char *const approval_policies[ZIST_ACCESS_COUNT] = {
    "never", "never", "untrusted", "on-request",
};

enum {
    INITIALIZE = 1, ACCOUNT, MODELS, QUOTAS, THREAD, TURN, INTERRUPT
};

/** Allocate a JSON-RPC request with an optional numeric ID. Codex rejects a request without "params", so one is
 * always present; params receives it when the caller has fields to add. */
static yyjson_mut_doc *request(const char *method, unsigned id, yyjson_mut_val **params)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return NULL;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_val *object = NULL;
    if (!root || !yyjson_mut_obj_add_str(doc, root, "method", method) ||
        (id && !yyjson_mut_obj_add_uint(doc, root, "id", id)) ||
        !(object = yyjson_mut_obj_add_obj(doc, root, "params"))) {
        yyjson_mut_doc_free(doc);
        return NULL;
    }
    if (params) *params = object;
    yyjson_mut_doc_set_root(doc, root);
    return doc;
}

/** Start the local app-server and negotiate the stdio protocol. */
static bool start(Zist_Agent *agent, const char *executable, const Zist_AgentOptions *options)
{
    CodexState *state = calloc(1, sizeof(CodexState));
    agent->driver_state = state;
    if (!state || options->access >= ZIST_ACCESS_COUNT) return false;
    state->access = options->access;
    state->isolated = options->isolated;
    char *isolated_args[] = {(char *)executable, "app-server", "--listen", "stdio://", "--disable", "hooks",
                             "--disable", "apps", "--disable", "plugins", "--disable", "memories", NULL};
    char *default_args[] = {(char *)executable, "app-server", "--listen", "stdio://", NULL};
    char **args = options->isolated ? isolated_args : default_args;
    agent->process = zist_cli_start(executable, args, options->directory,
                                  zist_agent_receive_line, zist_agent_process_ended, agent);
    if (!agent->process) return false;
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request("initialize", INITIALIZE, &params);
    if (!doc) return false;
    yyjson_mut_val *client = yyjson_mut_obj_add_obj(doc, params, "clientInfo");
    if (!client || !yyjson_mut_obj_add_str(doc, client, "name", "zist") ||
        !yyjson_mut_obj_add_str(doc, client, "title", "Zist") ||
        !yyjson_mut_obj_add_str(doc, client, "version", "0.1.0")) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/** Request the current Codex plan quota windows. */
static bool refresh(Zist_Agent *agent)
{
    CodexState *state = agent->driver_state;
    if (state->quota_pending) return true;
    state->quota_pending = zist_agent_write(agent, request("account/rateLimits/read", QUOTAS, NULL));
    return state->quota_pending;
}

/** Submit a turn in an opened Codex thread; images go first as local image inputs. */
static bool start_turn(Zist_Agent *agent, const Zist_AgentInput *turn)
{
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request("turn/start", TURN, &params);
    if (!doc) return false;
    yyjson_mut_val *input = yyjson_mut_obj_add_arr(doc, params, "input");
    bool complete = input != NULL;
    for (size_t i = 0; complete && i < turn->image_count; ++i) {
        yyjson_mut_val *image = yyjson_mut_arr_add_obj(doc, input);
        complete = image && yyjson_mut_obj_add_str(doc, image, "type", "localImage") &&
                   yyjson_mut_obj_add_strcpy(doc, image, "path", turn->images[i].path);
    }
    yyjson_mut_val *text = complete ? yyjson_mut_arr_add_obj(doc, input) : NULL;
    if (!text || !yyjson_mut_obj_add_str(doc, text, "type", "text") ||
        !yyjson_mut_obj_add_str(doc, text, "text", turn->text) ||
        !yyjson_mut_obj_add_str(doc, params, "threadId", agent->session)) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/** Open or resume a Codex thread on demand, then submit the queued prompt. */
static bool send(Zist_Agent *agent, const Zist_AgentInput *input)
{
    CodexState *state = agent->driver_state;
    free(state->turn);
    state->turn = NULL;
    state->thinking_seen = state->thinking_break = state->reasoning_streamed = false;
    if (state->thread_open) return start_turn(agent, input);
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request(agent->session ? "thread/resume" : "thread/start", THREAD, &params);
    if (!doc) return false;
    yyjson_mut_val *config = state->isolated ? yyjson_mut_obj_add_obj(doc, params, "config") : NULL;
    if ((agent->session && !yyjson_mut_obj_add_str(doc, params, "threadId", agent->session)) ||
        (agent->model && !yyjson_mut_obj_add_str(doc, params, "model", agent->model)) ||
        !yyjson_mut_obj_add_str(doc, params, "sandbox", sandbox_modes[state->access]) ||
        !yyjson_mut_obj_add_str(doc, params, "approvalPolicy", approval_policies[state->access]) ||
        (state->isolated && (!config || !yyjson_mut_obj_add_uint(doc, config, "project_doc_max_bytes", 0) ||
                             !yyjson_mut_obj_add_obj(doc, config, "mcp_servers")))) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    zist_agent_input_free(state->pending);
    state->pending = zist_agent_input_copy(input);
    if (state->pending && zist_agent_write(agent, doc)) return true;
    if (!state->pending) yyjson_mut_doc_free(doc);
    zist_agent_input_free(state->pending);
    state->pending = NULL;
    return false;
}

/** Interrupt the current turn, deferring until its ID arrives if necessary. */
static bool interrupt(Zist_Agent *agent)
{
    CodexState *state = agent->driver_state;
    if (!state->turn) {
        agent->cancelled = true;
        return true;
    }
    yyjson_mut_val *params;
    yyjson_mut_doc *doc = request("turn/interrupt", INTERRUPT, &params);
    if (!doc) return false;
    if (!yyjson_mut_obj_add_str(doc, params, "threadId", agent->session) ||
        !yyjson_mut_obj_add_str(doc, params, "turnId", state->turn)) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/** Send a single-use approval decision for command or file-change requests. */
static bool approve(Zist_Agent *agent, yyjson_val *incoming, bool allow)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return false;
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_val *id = yyjson_val_mut_copy(doc, yyjson_obj_get(incoming, "id"));
    yyjson_mut_val *result = root ? yyjson_mut_obj_add_obj(doc, root, "result") : NULL;
    if (!result || !id || !yyjson_mut_obj_add_val(doc, root, "id", id) ||
        !yyjson_mut_obj_add_str(doc, result, "decision", allow ? "accept" : "decline")) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    yyjson_mut_doc_set_root(doc, root);
    return zist_agent_write(agent, doc);
}

/** Normalize a Codex quota snapshot's primary and secondary windows. */
static void emit_quota(Zist_Agent *agent, yyjson_val *limits, const char *fallback_id)
{
    const char *bucket_id = zist_json_str(limits, "limitId");
    if (!bucket_id) bucket_id = fallback_id;
    const char *name = zist_json_str(limits, "limitName");
    if (!name && strcmp(bucket_id, "codex")) name = bucket_id;
    const char *keys[] = {"primary", "secondary"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        yyjson_val *window = yyjson_obj_get(limits, keys[i]);
        yyjson_val *used = yyjson_obj_get(window, "usedPercent");
        if (!yyjson_is_num(used)) continue;
        char id[128];
        snprintf(id, sizeof(id), "%s/%s", bucket_id, keys[i]);
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA, .id = id, .quota = {
            .name = name,
            .used_percent = yyjson_get_num(used),
            .window_minutes = (uint32_t)zist_json_uint(window, "windowDurationMins"),
            .resets_at = (int64_t)zist_json_uint(window, "resetsAt"),
        }});
    }
}

/** Publish distinct Codex buckets and the earned reset and credit balances for the account. */
static void emit_quota_snapshot(Zist_Agent *agent, yyjson_val *snapshot)
{
    yyjson_val *base = yyjson_obj_get(snapshot, "rateLimits");
    yyjson_val *buckets = yyjson_obj_get(snapshot, "rateLimitsByLimitId");
    const char *base_id = zist_json_str(base, "limitId");
    if (!base_id) base_id = "codex";
    yyjson_val *metered_base = yyjson_obj_get(buckets, base_id);
    if (yyjson_is_obj(metered_base)) base = metered_base;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA_SNAPSHOT});
    emit_quota(agent, base, base_id);

    yyjson_val *key, *bucket;
    size_t index, count;
    yyjson_obj_foreach(buckets, index, count, key, bucket) {
        const char *id = yyjson_get_str(key);
        if (strcmp(id, base_id)) emit_quota(agent, bucket, id);
    }

    yyjson_val *credits = yyjson_obj_get(base, "credits");
    yyjson_val *spend = yyjson_obj_get(base, "individualLimit");
    const char *unit = zist_json_str(spend, "unit");
    yyjson_val *earned = yyjson_obj_get(snapshot, "rateLimitResetCredits");
    yyjson_val *available = yyjson_obj_get(earned, "availableCount");
    int64_t expiry = 0;
    yyjson_val *offer;
    yyjson_arr_foreach(yyjson_obj_get(earned, "credits"), index, count, offer) {
        const char *status = zist_json_str(offer, "status");
        if (!status || strcmp(status, "available")) continue;
        int64_t timestamp = (int64_t)zist_json_uint(offer, "expiresAt");
        if (timestamp > 0 && (!expiry || timestamp < expiry)) expiry = timestamp;
    }
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ALLOWANCE, .allowance = {
        .has_reset_count = yyjson_is_uint(available), .resets_available = yyjson_get_uint(available),
        .next_reset_expiry = expiry, .credit_balance = zist_json_str(credits, "balance"),
        .unlimited_credits = yyjson_is_true(yyjson_obj_get(credits, "unlimited")),
        .monthly_spend = zist_json_str(spend, "used"), .monthly_cap = zist_json_str(spend, "limit"),
        .monthly_spend_in_usd = unit && !strcmp(unit, "usd"),
        .spend_cap_reached = yyjson_is_true(yyjson_obj_get(base, "spendControlReached")),
        .monthly_resets_at = (int64_t)zist_json_uint(spend, "resetsAt"),
    }});
}

/** Publish the last reported Codex model request's tokens. */
static void emit_usage(Zist_Agent *agent, yyjson_val *usage)
{
    if (!yyjson_is_obj(usage)) return;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_USAGE, .usage = {
        .input = zist_json_uint(usage, "inputTokens"),
        .output = zist_json_uint(usage, "outputTokens"),
        .cached_input = zist_json_uint(usage, "cachedInputTokens"),
        .reasoning = zist_json_uint(usage, "reasoningOutputTokens"),
    }});
}


/** Emit reply text, separating consecutive agent messages within one turn by a blank line. */
static void emit_message_text(Zist_Agent *agent, CodexState *state, const char *text)
{
    if (state->separate) {
        state->separate = false;
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_TEXT, .text = "\n\n"});
    }
    agent->streamed = true;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_TEXT, .text = text});
}

/** Name a Codex thread item kind the way the chat shows tool activity. */
static const char *activity_label(const char *type)
{
    static const char *const labels[][2] = {
        {"commandExecution", "Command"}, {"fileChange", "Edit files"}, {"mcpToolCall", "Tool"},
        {"webSearch", "Web search"}, {"imageView", "View image"},
    };
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        if (!strcmp(type, labels[i][0])) return labels[i][1];
    }
    return type;
}

/** Append text to an owned, growing buffer; a NULL buffer on failure. */
static void buffer_add(char **buffer, size_t *length, const char *text)
{
    if (!*buffer && *length == SIZE_MAX) return;
    size_t size = strlen(text);
    char *grown = realloc(*buffer, *length + size + 1);
    if (!grown) {
        free(*buffer);
        *buffer = NULL;
        *length = SIZE_MAX;
        return;
    }
    memcpy(grown + *length, text, size + 1);
    *buffer = grown;
    *length += size;
}

/** Summarize a file change item's paths, or gather its diffs as the output. */
static char *file_changes(yyjson_val *item, bool diffs)
{
    char *text = NULL;
    size_t length = 0, index, count;
    yyjson_val *change;
    yyjson_arr_foreach(yyjson_obj_get(item, "changes"), index, count, change) {
        const char *path = zist_json_str(change, "path");
        const char *diff = zist_json_str(change, "diff");
        if (!diffs) {
            if (path) {
                if (length) buffer_add(&text, &length, ", ");
                buffer_add(&text, &length, path);
            }
        } else if (diff && *diff) {
            if (length) buffer_add(&text, &length, "\n");
            if (path) {
                buffer_add(&text, &length, path);
                buffer_add(&text, &length, "\n");
            }
            buffer_add(&text, &length, diff);
        }
    }
    return text;
}

/** Publish a started or finished item as tool activity, with what it ran and, once done, what it printed. */
static void emit_item_activity(Zist_Agent *agent, yyjson_val *item, const char *type, bool completed)
{
    const char *name = activity_label(type);
    char label[160];
    char *summary = NULL, *output = NULL;
    const char *detail = NULL;
    bool error = false;
    const char *status = zist_json_str(item, "status");
    if (!strcmp(type, "commandExecution")) {
        detail = zist_json_str(item, "command");
        output = zist_agent_copy(zist_json_str(item, "aggregatedOutput"));
        yyjson_val *code = yyjson_obj_get(item, "exitCode");
        error = (yyjson_is_int(code) && yyjson_get_int(code) != 0) || (status && !strcmp(status, "failed"));
    } else if (!strcmp(type, "fileChange")) {
        summary = file_changes(item, false);
        detail = summary;
        if (completed) output = file_changes(item, true);
        error = status && !strcmp(status, "failed");
    } else if (!strcmp(type, "mcpToolCall")) {
        const char *server = zist_json_str(item, "server"), *tool = zist_json_str(item, "tool");
        if (tool) {
            snprintf(label, sizeof(label), "%s%s%s", server ? server : "", server ? ":" : "", tool);
            name = label;
        }
        error = status && !strcmp(status, "failed");
    } else if (!strcmp(type, "webSearch")) {
        detail = zist_json_str(item, "query");
    } else if (!strcmp(type, "imageView")) {
        detail = zist_json_str(item, "path");
    }
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACTIVITY, .id = zist_json_str(item, "id"),
        .text = name, .detail = completed ? (output && *output ? output : NULL) : detail,
        .success = completed, .error = completed && error});
    free(summary);
    free(output);
}

/** Publish a reasoning delta, separating it from an earlier reasoning block. */
static void emit_thinking(Zist_Agent *agent, CodexState *state, const char *text)
{
    if (state->thinking_break) {
        state->thinking_break = false;
        if (state->thinking_seen) zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = "\n\n"});
    }
    state->thinking_seen = state->reasoning_streamed = true;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = text});
}

/** Dispatch one app-server notification or server-initiated request. */
static void receive_event(Zist_Agent *agent, yyjson_val *message, const char *method)
{
    CodexState *state = agent->driver_state;
    yyjson_val *params = yyjson_obj_get(message, "params");
    yyjson_val *id = yyjson_obj_get(message, "id");
    const char *thread = zist_json_str(params, "threadId");
    const char *turn_id = zist_json_str(params, "turnId");
    bool same_thread = !thread || (agent->session && !strcmp(thread, agent->session));
    bool same_turn = !turn_id || !state->turn || !strcmp(turn_id, state->turn);
    if (id) {
        if (same_thread && same_turn && agent->busy &&
            (!strcmp(method, "item/commandExecution/requestApproval") ||
             !strcmp(method, "item/fileChange/requestApproval"))) {
            char *key = yyjson_val_write(id, 0, NULL);
            const char *detail = zist_json_str(params, "command");
            if (!detail) detail = zist_json_str(params, "reason");
            const char *tool = strstr(method, "fileChange") ? "file changes" : "command";
            zist_agent_request_approval(agent, message, key, tool, detail);
            free(key);
        } else {
            const char *json = yyjson_val_write(id, 0, NULL);
            if (json) {
                char response[512];
                int length = snprintf(response, sizeof(response), "{\"id\":%s,\"error\":{\"code\":-32601,\"message\":\"Unsupported client request\"}}", json);
                if (length > 0 && (size_t)length < sizeof(response)) zist_cli_write(agent->process, response);
                free((void *)json);
            }
        }
        return;
    }
    if (!strcmp(method, "account/rateLimits/updated")) {
        emit_quota(agent, yyjson_obj_get(params, "rateLimits"), "codex");
    } else if (!strcmp(method, "account/updated")) {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACCOUNT,
            .text = zist_json_str(params, "authMode"), .detail = zist_json_str(params, "planType")});
    } else if (!same_thread || !same_turn) {
        return;
    } else if (!strcmp(method, "thread/tokenUsage/updated")) {
        emit_usage(agent, yyjson_obj_get(yyjson_obj_get(params, "tokenUsage"), "last"));
    } else if (!agent->busy) {
        return;
    } else if (!strcmp(method, "item/agentMessage/delta")) {
        const char *text = zist_json_str(params, "delta");
        if (text && *text) {
            emit_message_text(agent, state, text);
            state->item_streamed = true;
        }
    } else if (!strcmp(method, "item/reasoning/summaryTextDelta") || !strcmp(method, "item/reasoning/textDelta")) {
        const char *text = zist_json_str(params, "delta");
        if (text && *text) emit_thinking(agent, state, text);
    } else if (!strcmp(method, "item/reasoning/summaryPartAdded")) {
        state->thinking_break = true;
    } else if (!strcmp(method, "turn/completed")) {
        yyjson_val *turn = yyjson_obj_get(params, "turn");
        const char *id = zist_json_str(turn, "id");
        if (id && state->turn && strcmp(id, state->turn)) return;
        const char *status = zist_json_str(turn, "status");
        yyjson_val *failure = yyjson_obj_get(turn, "error");
        const char *error = zist_json_str(failure, "message");
        yyjson_val *info = yyjson_obj_get(failure, "codexErrorInfo");
        const char *kind = yyjson_get_str(info);
        agent->limited = (kind && !strcmp(kind, "usageLimitExceeded")) ||
                         yyjson_obj_get(info, "usageLimitExceeded") != NULL;
        zist_agent_finish(agent, status && !strcmp(status, "completed"), error ? error : status);
    } else if (!strcmp(method, "item/started") || !strcmp(method, "item/completed")) {
        yyjson_val *item = yyjson_obj_get(params, "item");
        const char *type = zist_json_str(item, "type");
        if (!type) return;
        if (!strcmp(type, "agentMessage")) {
            const char *text = zist_json_str(item, "text");
            if (!strcmp(method, "item/started")) {
                state->item_streamed = false;
                state->separate = agent->streamed;
            } else if (!state->item_streamed && text && *text) {
                emit_message_text(agent, state, text);
            }
        } else if (!strcmp(type, "reasoning")) {
            if (!strcmp(method, "item/started")) {
                state->reasoning_streamed = false;
                state->thinking_break = true;
            } else if (!state->reasoning_streamed) {
                size_t index, count;
                yyjson_val *part;
                yyjson_arr_foreach(yyjson_obj_get(item, "summary"), index, count, part) {
                    const char *text = yyjson_get_str(part);
                    if (text && *text) {
                        state->thinking_break = true;
                        emit_thinking(agent, state, text);
                    }
                }
            }
        } else if (strcmp(type, "userMessage")) {
            emit_item_activity(agent, item, type, !strcmp(method, "item/completed"));
        }
    }
}

/** Resolve app-server replies and advance the session's request state. */
static void receive(Zist_Agent *agent, yyjson_val *message)
{
    const char *method = zist_json_str(message, "method");
    if (method) {
        receive_event(agent, message, method);
        return;
    }
    CodexState *state = agent->driver_state;
    uint64_t id = zist_json_uint(message, "id");
    yyjson_val *result = yyjson_obj_get(message, "result");
    yyjson_val *error = yyjson_obj_get(message, "error");
    const char *detail = zist_json_str(error, "message");

    switch (id) {
    case INITIALIZE:
        if (!result || !zist_agent_write(agent, request("initialized", 0, NULL))) {
            zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ERROR,
                .text = detail ? detail : "Codex initialization failed."});
            return;
        }
        zist_agent_write(agent, request("account/read", ACCOUNT, NULL));
        zist_agent_write(agent, request("model/list", MODELS, NULL));
        refresh(agent);
        zist_agent_ready(agent);
        break;
    case ACCOUNT: {
        yyjson_val *account = yyjson_obj_get(result, "account");
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACCOUNT,
            .text = zist_json_str(account, "type"), .detail = zist_json_str(account, "planType")});
        break;
    }
    case MODELS: {
        size_t index, count;
        yyjson_val *model;
        yyjson_arr_foreach(yyjson_obj_get(result, "data"), index, count, model) {
            zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_MODEL,
                .id = zist_json_str(model, "model"), .text = zist_json_str(model, "displayName"),
                .success = yyjson_is_true(yyjson_obj_get(model, "isDefault"))});
        }
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_MODELS_END});
        break;
    }
    case QUOTAS:
        state->quota_pending = false;
        if (result) emit_quota_snapshot(agent, result);
        else zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA_SNAPSHOT,
            .text = detail ? detail : "Plan limits are unavailable."});
        break;
    case THREAD: {
        Zist_AgentInput *pending = state->pending;
        state->pending = NULL;
        const char *session = zist_json_str(yyjson_obj_get(result, "thread"), "id");
        if (!zist_agent_set_session(agent, session)) {
            zist_agent_finish(agent, false, detail ? detail : "Could not open Codex thread.");
            zist_agent_input_free(pending);
            break;
        }
        state->thread_open = true;
        if (agent->cancelled || !pending || !start_turn(agent, pending)) {
            zist_agent_finish(agent, false, agent->cancelled ? "Cancelled" : "Could not start Codex turn.");
        }
        zist_agent_input_free(pending);
        break;
    }
    case TURN:
        if (!agent->busy) break;
        state->turn = zist_agent_copy(zist_json_str(yyjson_obj_get(result, "turn"), "id"));
        if (!state->turn) zist_agent_finish(agent, false, detail ? detail : "Codex did not return a turn ID.");
        else if (agent->cancelled) interrupt(agent);
        break;
    case INTERRUPT:
        if (error && detail) zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ERROR, .text = detail});
        break;
    }
}

/** Release state owned by the Codex protocol adapter. */
static void dispose(Zist_Agent *agent)
{
    CodexState *state = agent->driver_state;
    if (!state) return;
    free(state->turn);
    zist_agent_input_free(state->pending);
    free(state);
}

const Zist_AgentDriver zist_codex_driver = {
    .start = start, .receive = receive, .send = send, .interrupt = interrupt,
    .approve = approve, .refresh = refresh, .dispose = dispose,
};
