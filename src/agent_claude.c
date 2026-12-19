#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#endif

#include "agent_internal.h"
#include "attachment.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    char *executable;
    char *directory;
    Zist_CliProcess *usage_process;
    bool usage_report_seen;
    bool usage_result;
    bool has_quota_snapshot;
    bool usage_report;
    bool thinking_streamed, thinking_seen, thinking_break;
    bool text_break;  /* A new message or a non-text block came after the last reply text. */
} ClaudeState;

/** Create a streaming CLI record and return its root object. */
static yyjson_mut_doc *record(const char *type, yyjson_mut_val **root)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    if (!doc) return NULL;
    *root = yyjson_mut_obj(doc);
    if (!*root || !yyjson_mut_obj_add_str(doc, *root, "type", type)) {
        yyjson_mut_doc_free(doc);
        return NULL;
    }
    yyjson_mut_doc_set_root(doc, *root);
    return doc;
}

/** Send a named CLI control request over the same stream as user messages. */
static bool control(Zist_Agent *agent, const char *subtype)
{
    yyjson_mut_val *root;
    yyjson_mut_doc *doc = record("control_request", &root);
    if (!doc) return false;
    yyjson_mut_val *request = yyjson_mut_obj_add_obj(doc, root, "request");
    if (!request || !yyjson_mut_obj_add_str(doc, root, "request_id", subtype) ||
        !yyjson_mut_obj_add_str(doc, request, "subtype", subtype) ||
        (!strcmp(subtype, "initialize") && !yyjson_mut_obj_add_obj(doc, request, "hooks"))) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/** Launch Claude Code with structured input/output; sign-in is owned by the CLI. */
static bool start(Zist_Agent *agent, const char *executable, const Zist_AgentOptions *options)
{
    ClaudeState *state = calloc(1, sizeof(*state));
    if (!state) return false;
    agent->driver_state = state;
    state->executable = zist_agent_copy(executable);
    state->directory = zist_agent_copy(options->directory);
    if (!state->executable || (options->directory && !state->directory)) return false;

    state->usage_report = options->usage_report;

    char *args[32] = {(char *)executable, "-p", "--input-format", "stream-json", "--output-format",
                      "stream-json", "--verbose", "--include-partial-messages",
                      "--permission-prompt-tool", "stdio"};
    size_t count = 10;
    if (options->isolated) {
        args[count++] = "--setting-sources";
        args[count++] = "";
        args[count++] = "--disable-slash-commands";
    }
    if (options->isolated || options->access == ZIST_ACCESS_NONE) args[count++] = "--strict-mcp-config";
    switch (options->access) {
    case ZIST_ACCESS_NONE:
        args[count++] = "--tools";
        args[count++] = "";
        break;
    case ZIST_ACCESS_READ:
        args[count++] = "--allowedTools";
        args[count++] = "Read,Glob,Grep";
        break;
    case ZIST_ACCESS_EDIT:
        args[count++] = "--permission-mode";
        args[count++] = "acceptEdits";
        break;
    default:
        break;
    }
    if (options->resume_id) {
        args[count++] = "--resume";
        args[count++] = (char *)options->resume_id;
    }
    if (options->model) {
        args[count++] = "--model";
        args[count++] = (char *)options->model;
    }
    /* Claude Code compacts once a conversation comes within its reserved buffer of this window. */
    char window[24];
    snprintf(window, sizeof(window), "%" PRIu32, options->context_limit);
    const Zist_CliVariable variables[] = {{"CLAUDE_CODE_AUTO_COMPACT_WINDOW", window}, {NULL, NULL}};
    agent->process = zist_cli_start(executable, args, options->directory, options->context_limit ? variables : NULL,
                                  zist_agent_receive_line, zist_agent_process_ended, agent);
    return agent->process && control(agent, "initialize");
}

/** Convert a report reset timestamp to UTC seconds for the common quota interface. */
static int64_t report_reset(const char *value)
{
    if (!value) return 0;
    struct tm utc = {0};
    int consumed = 0;
    if (sscanf(value, "%4d-%2d-%2dT%2d:%2d:%2d%n", &utc.tm_year, &utc.tm_mon, &utc.tm_mday,
               &utc.tm_hour, &utc.tm_min, &utc.tm_sec, &consumed) != 6) return 0;
    utc.tm_year -= 1900;
    --utc.tm_mon;
    const char *zone = value + consumed;
    if (*zone == '.') {
        do { ++zone; } while (*zone >= '0' && *zone <= '9');
    }
    int offset = 0;
    if (*zone == '+' || *zone == '-') {
        int hours, minutes;
        if (sscanf(zone + 1, "%2d:%2d", &hours, &minutes) != 2 || hours > 23 || minutes > 59) return 0;
        offset = (hours * 60 + minutes) * 60;
        if (*zone == '-') offset = -offset;
    } else if (*zone != 'Z') {
        return 0;
    }
#ifdef _WIN32
    int64_t epoch = _mkgmtime64(&utc);
#else
    int64_t epoch = (int64_t)timegm(&utc);
#endif
    return epoch > 0 ? epoch - offset : 0;
}

/** Publish the ordered plan meters returned by the structured /usage report. */
static void publish_usage_snapshot(Zist_Agent *agent, yyjson_val *report)
{
    yyjson_val *rate_limits = yyjson_obj_get(report, "rate_limits");
    if (yyjson_is_obj(rate_limits)) {
        yyjson_val *extra = yyjson_obj_get(rate_limits, "extra_usage");
        yyjson_val *spent = yyjson_obj_get(extra, "used_credits");
        yyjson_val *limit = yyjson_obj_get(extra, "monthly_limit");
        yyjson_val *used = yyjson_obj_get(extra, "utilization");
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ALLOWANCE, .allowance = {
            .has_extra_usage = yyjson_is_obj(extra),
            .extra_usage_enabled = yyjson_is_true(yyjson_obj_get(extra, "is_enabled")),
            .usage_currency = zist_json_str(extra, "currency"),
            .extra_usage_percent = yyjson_is_num(used) ? yyjson_get_num(used) : NAN,
            .spent_minor = yyjson_is_num(spent) ? yyjson_get_num(spent) : NAN,
            .monthly_limit_minor = yyjson_is_num(limit) ? yyjson_get_num(limit) : NAN,
        }});
    }
    yyjson_val *limits = yyjson_obj_get(rate_limits, "limits");
    if (!yyjson_is_arr(limits)) return;
    ClaudeState *state = agent->driver_state;
    state->has_quota_snapshot = yyjson_arr_size(limits) > 0;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA_SNAPSHOT});

    size_t index, count;
    yyjson_val *row;
    yyjson_arr_foreach(limits, index, count, row) {
        const char *kind = zist_json_str(row, "kind");
        yyjson_val *scope = yyjson_obj_get(row, "scope");
        const char *label = zist_json_str(yyjson_obj_get(scope, "model"), "display_name");
        if (!label) label = zist_json_str(yyjson_obj_get(scope, "surface"), "display_name");
        char title[96];
        const char *group = zist_json_str(row, "group");
        if (kind && !strcmp(kind, "session")) label = "Current session";
        else if (kind && !strcmp(kind, "weekly_all")) label = "Current week (all models)";
        else if (label && group && !strcmp(group, "weekly")) {
            snprintf(title, sizeof(title), "Current week (%s)", label);
            label = title;
        }
        char id[32];
        snprintf(id, sizeof(id), "usage-%zu", index);
        yyjson_val *percent = yyjson_obj_get(row, "percent");
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA, .id = id, .quota = {
            .name = label ? label : "Plan limit",
            .used_percent = yyjson_is_num(percent) ? yyjson_get_num(percent) : NAN,
            .resets_at = report_reset(zist_json_str(row, "resets_at")),
        }});
    }
}

/** Decode the official /usage command's structured rows and printable report independently. */
static void usage_line(const char *line, void *context)
{
    Zist_Agent *agent = context;
    ClaudeState *state = agent->driver_state;
    yyjson_doc *doc = yyjson_read(line, strlen(line), 0);
    if (!doc) return;
    yyjson_val *message = yyjson_doc_get_root(doc);
    yyjson_val *report = yyjson_obj_get(message, "usage_report");
    if (yyjson_is_obj(report)) {
        state->usage_report_seen = true;
        publish_usage_snapshot(agent, report);
    }
    const char *type = zist_json_str(message, "type");
    if (type && !strcmp(type, "result")) {
        const char *result = zist_json_str(message, "result");
        const char *command = zist_json_str(message, "local_command");
        if ((state->usage_report_seen || (command && !strcmp(command, "usage"))) && result && *result &&
            !yyjson_is_true(yyjson_obj_get(message, "is_error"))) {
            state->usage_result = true;
            zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_USAGE_REPORT, .text = result, .success = true});
        }
    }
    yyjson_doc_free(doc);
}

/** Publish a failure if the one-shot usage command ended without a report. */
static void usage_ended(int exit_status, void *context)
{
    (void)exit_status;
    Zist_Agent *agent = context;
    ClaudeState *state = agent->driver_state;
    state->usage_process = NULL;
    if (!state->usage_result) {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_USAGE_REPORT,
            .text = "Claude Code did not return a usage breakdown."});
    }
}

/** Read the native usage report in a separate, non-persistent CLI session. */
static bool refresh(Zist_Agent *agent)
{
    ClaudeState *state = agent->driver_state;
    if (state->usage_process) return true;
    char *args[] = {state->executable, "-p", "--no-session-persistence", "--output-format", "stream-json",
                    "--verbose", "--tools", "", "--strict-mcp-config", "/usage", NULL};
    state->usage_report_seen = false;
    state->usage_result = false;
    state->usage_process = zist_cli_start(state->executable, args, state->directory, NULL,
                                         usage_line, usage_ended, agent);
    zist_cli_close_input(state->usage_process);
    return state->usage_process != NULL;
}

/** Submit a user turn on the persistent Claude Code stream. */
static bool send(Zist_Agent *agent, const Zist_AgentInput *input)
{
    ClaudeState *state = agent->driver_state;
    state->thinking_streamed = state->thinking_seen = state->thinking_break = state->text_break = false;
    yyjson_mut_val *root;
    yyjson_mut_doc *doc = record("user", &root);
    if (!doc) return false;
    yyjson_mut_val *message = yyjson_mut_obj_add_obj(doc, root, "message");
    yyjson_mut_val *content = message ? yyjson_mut_obj_add_arr(doc, message, "content") : NULL;
    bool complete = content != NULL;
    for (size_t i = 0; complete && i < input->image_count; ++i) {
        const char *error;
        char *data = zist_attachment_base64(input->images[i].path, ZIST_ATTACHMENT_IMAGE_LIMIT, &error);
        yyjson_mut_val *image = data ? yyjson_mut_arr_add_obj(doc, content) : NULL;
        yyjson_mut_val *source = image ? yyjson_mut_obj_add_obj(doc, image, "source") : NULL;
        complete = source && yyjson_mut_obj_add_str(doc, image, "type", "image") &&
                   yyjson_mut_obj_add_str(doc, source, "type", "base64") &&
                   yyjson_mut_obj_add_strcpy(doc, source, "media_type", input->images[i].media_type) &&
                   yyjson_mut_obj_add_strcpy(doc, source, "data", data);
        free(data);
    }
    yyjson_mut_val *text = complete ? yyjson_mut_arr_add_obj(doc, content) : NULL;
    if (!text || !yyjson_mut_obj_add_str(doc, message, "role", "user") ||
        !yyjson_mut_obj_add_str(doc, text, "type", "text") ||
        !yyjson_mut_obj_add_str(doc, text, "text", input->text) ||
        !yyjson_mut_obj_add_null(doc, root, "parent_tool_use_id") ||
        !yyjson_mut_obj_add_str(doc, root, "session_id", agent->session ? agent->session : "")) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/** Interrupt the active Claude Code turn. */
static bool interrupt(Zist_Agent *agent)
{
    if (agent->cancelled) return true;
    agent->cancelled = control(agent, "interrupt");
    return agent->cancelled;
}

/** Answer a Claude tool request using its unchanged input or a denial message. */
static bool approve(Zist_Agent *agent, yyjson_val *incoming, bool allow)
{
    const char *id = zist_json_str(incoming, "request_id");
    if (!id) return false;
    yyjson_mut_val *root;
    yyjson_mut_doc *doc = record("control_response", &root);
    if (!doc) return false;
    yyjson_mut_val *response = yyjson_mut_obj_add_obj(doc, root, "response");
    yyjson_mut_val *decision = response ? yyjson_mut_obj_add_obj(doc, response, "response") : NULL;
    if (!decision || !yyjson_mut_obj_add_str(doc, response, "request_id", id) ||
        !yyjson_mut_obj_add_str(doc, response, "subtype", "success") ||
        !yyjson_mut_obj_add_str(doc, decision, "behavior", allow ? "allow" : "deny") ||
        (allow && !yyjson_mut_obj_add_val(doc, decision, "updatedInput", yyjson_val_mut_copy(doc,
            yyjson_obj_get(yyjson_obj_get(incoming, "request"), "input")))) ||
        (!allow && !yyjson_mut_obj_add_str(doc, decision, "message", "Permission denied in Zist."))) {
        yyjson_mut_doc_free(doc);
        return false;
    }
    return zist_agent_write(agent, doc);
}

/** Publish metadata returned by the CLI's initialize handshake. */
static void initialized(Zist_Agent *agent, yyjson_val *response)
{
    yyjson_val *data = yyjson_obj_get(response, "response");
    const char *status = zist_json_str(response, "subtype");
    if (!data || !status || strcmp(status, "success")) {
        const char *error = zist_json_str(response, "error");
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ERROR,
            .text = error ? error : "Claude Code initialization failed."});
        return;
    }
    yyjson_val *account = yyjson_obj_get(data, "account");
    const char *plan = zist_json_str(account, "subscriptionType");
    const char *auth = zist_json_str(account, "tokenSource");
    if (!auth) auth = zist_json_str(account, "apiKeySource");
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACCOUNT, .text = auth, .detail = plan});
    size_t index, count;
    yyjson_val *model;
    yyjson_arr_foreach(yyjson_obj_get(data, "models"), index, count, model) {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_MODEL,
            .id = zist_json_str(model, "value"), .text = zist_json_str(model, "displayName")});
    }
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_MODELS_END});
    zist_agent_ready(agent);
    ClaudeState *state = agent->driver_state;
    if (state->usage_report && !refresh(agent)) {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_USAGE_REPORT,
            .text = "Could not start the Claude usage command."});
    }
}

/** Publish the normalized token counts and estimated usage cost from a result. */
static void emit_usage(Zist_Agent *agent, yyjson_val *message)
{
    yyjson_val *usage = yyjson_obj_get(message, "usage");
    if (!yyjson_is_obj(usage)) return;
    uint64_t cache_read = zist_json_uint(usage, "cache_read_input_tokens");
    uint64_t cache_write = zist_json_uint(usage, "cache_creation_input_tokens");
    yyjson_val *cost = yyjson_obj_get(message, "total_cost_usd");
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_USAGE, .usage = {
        .input = zist_json_uint(usage, "input_tokens") + cache_read + cache_write,
        .output = zist_json_uint(usage, "output_tokens"),
        .cached_input = cache_read, .cache_write = cache_write,
        .estimated_cost_usd = yyjson_get_num(cost), .has_cost = yyjson_is_num(cost),
    }});
}

/** Publish the portion of the Claude quota event that the CLI disclosed. */
static void emit_quota(Zist_Agent *agent, yyjson_val *rate)
{
    const char *id = zist_json_str(rate, "rateLimitType");
    if (!id) id = zist_json_str(rate, "rate_limit_type");
    const char *reported_status = zist_json_str(rate, "status");
    Zist_AgentQuotaStatus status = ZIST_QUOTA_UNKNOWN;
    if (reported_status) {
        if (!strcmp(reported_status, "allowed")) status = ZIST_QUOTA_AVAILABLE;
        else if (!strcmp(reported_status, "allowed_warning")) status = ZIST_QUOTA_NEAR_LIMIT;
        else if (!strcmp(reported_status, "rejected")) status = ZIST_QUOTA_LIMIT_REACHED;
    }
    yyjson_val *used = yyjson_obj_get(rate, "utilization");
    uint64_t reset = zist_json_uint(rate, "resetsAt");
    if (!reset) reset = zist_json_uint(rate, "resets_at");
    if (!id && status == ZIST_QUOTA_UNKNOWN && !reset && !yyjson_is_num(used)) return;
    uint32_t minutes = 0;
    if (id && !strcmp(id, "five_hour")) minutes = 300;
    if (id && !strncmp(id, "seven_day", 9)) minutes = 10080;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_QUOTA, .id = id ? id : "plan", .quota = {
        .name = id, .used_percent = yyjson_is_num(used) ? 100.0 * yyjson_get_num(used) : NAN,
        .window_minutes = minutes, .resets_at = (int64_t)reset, .status = status,
    }});
}

/** Pick the field of a tool's input that best says what it does. */
static const char *tool_summary(yyjson_val *input)
{
    static const char *const keys[] = {"command", "file_path", "path", "pattern", "url", "query", "notebook_path",
                                       "description", "prompt"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        const char *value = zist_json_str(input, keys[i]);
        if (value && *value) return value;
    }
    return NULL;
}

/** Join the text of a tool result, which is either a string or an array of text blocks. Returns an owned string. */
static char *result_text(yyjson_val *content)
{
    if (yyjson_is_str(content)) return zist_agent_copy(yyjson_get_str(content));
    if (!yyjson_is_arr(content)) return NULL;
    size_t length = 0, index, count;
    yyjson_val *part;
    yyjson_arr_foreach(content, index, count, part) {
        const char *text = zist_json_str(part, "text");
        if (text) length += strlen(text) + 1;
    }
    char *joined = length ? malloc(length + 1) : NULL;
    if (!joined) return NULL;
    length = 0;
    yyjson_arr_foreach(content, index, count, part) {
        const char *text = zist_json_str(part, "text");
        if (!text) continue;
        size_t size = strlen(text);
        if (length) joined[length++] = '\n';
        memcpy(joined + length, text, size);
        length += size;
    }
    joined[length] = '\0';
    return joined;
}

/** Translate Claude thinking, tool-use, and tool-result blocks into events. */
static void emit_activity(Zist_Agent *agent, yyjson_val *message, bool completed)
{
    ClaudeState *state = agent->driver_state;
    size_t index, count;
    yyjson_val *block;
    yyjson_arr_foreach(yyjson_obj_get(yyjson_obj_get(message, "message"), "content"), index, count, block) {
        const char *type = zist_json_str(block, "type");
        if (!type) continue;
        if (!strcmp(type, "thinking") && !completed) {
            const char *text = zist_json_str(block, "thinking");
            if (text && *text && !state->thinking_streamed) {
                if (state->thinking_seen) zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = "\n\n"});
                state->thinking_seen = true;
                zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = text});
            }
        } else if (!strcmp(type, "tool_use") && !completed) {
            zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACTIVITY, .id = zist_json_str(block, "id"),
                .text = zist_json_str(block, "name"), .detail = tool_summary(yyjson_obj_get(block, "input"))});
        } else if (!strcmp(type, "tool_result") && completed) {
            char *output = result_text(yyjson_obj_get(block, "content"));
            zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ACTIVITY,
                .id = zist_json_str(block, "tool_use_id"), .detail = output, .success = true,
                .error = yyjson_is_true(yyjson_obj_get(block, "is_error"))});
            free(output);
        }
    }
}

/** Emit a streamed thinking delta, separating it from an earlier thinking block. */
static void emit_thinking(Zist_Agent *agent, const char *text)
{
    ClaudeState *state = agent->driver_state;
    if (state->thinking_break) {
        state->thinking_break = false;
        if (state->thinking_seen) zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = "\n\n"});
    }
    state->thinking_seen = state->thinking_streamed = true;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_THINKING, .text = text});
}

/**
 * Emit a streamed reply delta, separating it by a blank line from text before a tool call, thinking, or an earlier
 * message. Without it a verdict after progress text would not start its own line, which Decision rules look for.
 */
static void emit_reply(Zist_Agent *agent, const char *text)
{
    ClaudeState *state = agent->driver_state;
    if (state->text_break && agent->streamed) {
        zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_TEXT, .text = "\n\n"});
    }
    state->text_break = false;
    agent->streamed = true;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_TEXT, .text = text});
}

/** Report a compaction of the conversation as one finished activity, with the size it had before. */
static void emit_compaction(Zist_Agent *agent, yyjson_val *message)
{
    const char *id = zist_json_str(message, "uuid");
    uint64_t before = zist_json_uint(yyjson_obj_get(message, "compact_metadata"), "pre_tokens");
    char detail[64] = "";
    if (before) snprintf(detail, sizeof(detail), "%" PRIu64 " tokens before", before);
    Zist_AgentEvent event = {.type = ZIST_AGENT_ACTIVITY, .id = id ? id : "compact", .text = "Compact context",
                             .detail = before ? detail : NULL};
    zist_agent_emit(agent, event);
    event.success = true;
    event.detail = NULL;
    zist_agent_emit(agent, event);
}

/** Decode CLI control replies, streamed text, activity, and end-of-turn usage. */
static void receive(Zist_Agent *agent, yyjson_val *message)
{
    const char *type = zist_json_str(message, "type");
    if (!type) return;
    if (!strcmp(type, "control_response")) {
        yyjson_val *response = yyjson_obj_get(message, "response");
        const char *id = zist_json_str(response, "request_id");
        if (id && !strcmp(id, "initialize")) initialized(agent, response);
        if (id && !strcmp(id, "interrupt") && agent->busy) {
            const char *status = zist_json_str(response, "subtype");
            if (status && strcmp(status, "success")) {
                agent->cancelled = false;
                zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_ERROR,
                    .text = "Claude Code could not interrupt the turn."});
            }
        }
        return;
    }
    if (!strcmp(type, "control_request")) {
        yyjson_val *request = yyjson_obj_get(message, "request");
        const char *subtype = zist_json_str(request, "subtype");
        if (subtype && !strcmp(subtype, "can_use_tool")) {
            const char *tool = zist_json_str(request, "tool_name");
            yyjson_val *arguments = yyjson_obj_get(request, "input");
            const char *detail = zist_json_str(arguments, "command");
            if (!detail) detail = zist_json_str(arguments, "file_path");
            if (!detail) detail = zist_json_str(request, "description");
            char *input = detail ? NULL : yyjson_val_write(arguments, 0, NULL);
            zist_agent_request_approval(agent, message, zist_json_str(message, "request_id"), tool,
                                        detail ? detail : input);
            free(input);
        }
        return;
    }
    if (!strcmp(type, "rate_limit_event")) {
        ClaudeState *state = agent->driver_state;
        if (!state->has_quota_snapshot) emit_quota(agent, yyjson_obj_get(message, "rate_limit_info"));
        return;
    }
    if (!agent->busy) return;
    const char *id = zist_json_str(message, "session_id");
    if (id) zist_agent_set_session(agent, id);
    if (!strcmp(type, "stream_event")) {
        ClaudeState *state = agent->driver_state;
        yyjson_val *event = yyjson_obj_get(message, "event");
        const char *kind = zist_json_str(event, "type");
        if (kind && !strcmp(kind, "message_start")) state->text_break = true;
        if (kind && !strcmp(kind, "content_block_start")) {
            const char *block = zist_json_str(yyjson_obj_get(event, "content_block"), "type");
            if (block && !strcmp(block, "thinking")) state->thinking_break = true;
            if (block && strcmp(block, "text")) state->text_break = true;
        }
        yyjson_val *delta = yyjson_obj_get(event, "delta");
        const char *text = zist_json_str(delta, "text");
        const char *thought = zist_json_str(delta, "thinking");
        if (text && *text) {
            emit_reply(agent, text);
        } else if (thought && *thought) {
            emit_thinking(agent, thought);
        }
    } else if (!strcmp(type, "assistant") || !strcmp(type, "user")) {
        emit_activity(agent, message, !strcmp(type, "user"));
    } else if (!strcmp(type, "system")) {
        const char *subtype = zist_json_str(message, "subtype");
        if (subtype && !strcmp(subtype, "compact_boundary")) emit_compaction(agent, message);
    } else if (!strcmp(type, "result")) {
        bool success = !yyjson_is_true(yyjson_obj_get(message, "is_error"));
        const char *text = zist_json_str(message, "result");
        if (success && !agent->streamed && text) {
            zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_TEXT, .text = text});
        }
        emit_usage(agent, message);
        zist_agent_finish(agent, success && !agent->cancelled, agent->cancelled ? "Cancelled" :
                          success ? NULL : text ? text : zist_json_str(message, "subtype"));
    }
}

/** Stop any independent usage refresh and release this provider's state. */
static void dispose(Zist_Agent *agent)
{
    ClaudeState *state = agent->driver_state;
    if (!state) return;
    zist_cli_stop(state->usage_process, true);
    free(state->executable);
    free(state->directory);
    free(state);
}

const Zist_AgentDriver zist_claude_driver = {
    .start = start, .receive = receive, .send = send, .interrupt = interrupt, .approve = approve,
    .refresh = refresh, .dispose = dispose,
};
