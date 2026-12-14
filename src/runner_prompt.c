#include "runner_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char memory_protocol[] =
    "To save a durable fact for later sessions on this project, such as a convention, a decision, or a command that "
    "works, write it in your reply as <remember>the fact</remember>: one short sentence per fact, at most three per "
    "reply. Save only what stays true beyond this task and is not already listed above. Never save secrets, tokens, "
    "passwords, or personal data.";

uint64_t runner_hash(const char *text)
{
    uint64_t hash = 0xCBF29CE484222325ULL;
    for (const unsigned char *at = (const unsigned char *)text; at && *at; ++at) {
        hash ^= *at;
        hash *= 0x100000001B3ULL;
    }
    return hash ? hash : 1;
}

/** Append formatted text, growing the buffer as needed. */
static bool append_format(RunnerText *text, const char *format, const char *a, const char *b)
{
    int length = snprintf(NULL, 0, format, a ? a : "", b ? b : "");
    if (length < 0) return false;
    char *chunk = malloc((size_t)length + 1);
    if (!chunk) return false;
    snprintf(chunk, (size_t)length + 1, format, a ? a : "", b ? b : "");
    bool appended = runner_text_append(text, chunk);
    free(chunk);
    return appended;
}

/** Append at most RUNNER_ITEM_LIMIT bytes of a reply, noting when it was cut. */
static bool append_excerpt(RunnerText *text, const char *value)
{
    char *excerpt = runner_copy_prefix(value, RUNNER_ITEM_LIMIT);
    if (!excerpt) return false;
    bool appended = runner_text_append(text, excerpt) &&
                    (strlen(value) <= RUNNER_ITEM_LIMIT || runner_text_append(text, "\n[… shortened]"));
    free(excerpt);
    return appended;
}

/**
 * Describe one earlier message: what the user wrote and each agent's final reply. Replies a continued session wrote
 * itself are left out because its CLI already has them.
 */
static bool describe_turn(const RunnerTurn *turn, size_t number, const Step *step, bool fresh, RunnerText *out)
{
    char heading[48 + RUNNER_FLOW_SIZE];
    snprintf(heading, sizeof(heading), "## Message %zu (flow: %s)\n", number, *turn->flow ? turn->flow : "unknown");
    if (!runner_text_append(out, heading) || !runner_text_append(out, "User: ") ||
        !append_excerpt(out, *turn->message ? turn->message : "(attachments only)") || !runner_text_append(out, "\n"))
        return false;
    const HistoryItem *items = turn->items.data;
    for (size_t i = 0; i < turn->items.count; ++i) {
        const HistoryItem *item = &items[i];
        if (item->kind == HISTORY_DECISION) {
            if (!append_format(out, "\nDecision %s: %s\n", item->title, item->success ? "Pass" : "Fail")) return false;
            continue;
        }
        if (item->kind != HISTORY_AGENT || item->state != ZIST_STEP_DONE || !item->text || !*item->text) continue;
        bool later = false;
        for (size_t j = i + 1; j < turn->items.count && !later; ++j) {
            later = items[j].kind == HISTORY_AGENT && items[j].state == ZIST_STEP_DONE && !strcmp(items[j].key, item->key);
        }
        bool own = !fresh && !strcmp(item->key, step->key) && item->provider == step->config.provider &&
                   !strcmp(turn->flow, step->session->flow);
        if (later || own) continue;
        if (!append_format(out, "\n### %s (%s)\n", item->title, zist_agent_provider_name(item->provider)) ||
            !append_excerpt(out, item->text) || !runner_text_append(out, "\n"))
            return false;
    }
    return runner_text_append(out, "\n");
}

/**
 * Build the block of earlier messages from first up to the current one, keeping the newest that fit the budget.
 * @return An owned block, NULL when there is nothing to tell, or NULL with failed set on allocation failure.
 */
static char *conversation_history(const Zist_Runner *runner, const Step *step, size_t first, bool fresh, bool *failed)
{
    *failed = false;
    size_t current = runner->turns.count ? runner->turns.count - 1 : 0;
    if (first >= current) return NULL;
    RunnerTurn *const *turns = runner->turns.data;
    size_t count = current - first;
    char **chunks = calloc(count, sizeof(*chunks));
    if (!chunks) {
        *failed = true;
        return NULL;
    }
    size_t total = 0, kept = 0;
    for (size_t i = count; i-- > 0;) {
        RunnerText chunk = {0};
        if (!describe_turn(turns[first + i], first + i + 1, step, fresh, &chunk)) {
            free(chunk.data);
            *failed = true;
            break;
        }
        if (kept && total + chunk.length > RUNNER_HISTORY_LIMIT) {
            free(chunk.data);
            break;
        }
        total += chunk.length;
        chunks[i] = chunk.data;
        ++kept;
    }
    RunnerText block = {0};
    bool ok = !*failed && runner_text_append(&block, "<conversation_history>\nEarlier messages of this conversation, "
        "oldest first, with the final reply of each agent in the workflow. You may not have seen all of them. Use them "
        "as context; your task is the prompt after this block.\n\n");
    if (ok && kept < count) {
        char omitted[96];
        snprintf(omitted, sizeof(omitted), "(%zu earlier messages are not shown.)\n\n", count - kept);
        ok = runner_text_append(&block, omitted);
    }
    for (size_t i = 0; i < count; ++i) {
        if (ok && chunks[i]) ok = runner_text_append(&block, chunks[i]);
        free(chunks[i]);
    }
    free(chunks);
    ok = ok && runner_text_append(&block, "</conversation_history>\n\n");
    if (!ok) {
        free(block.data);
        *failed = true;
        return NULL;
    }
    return block.data;
}

enum { WORKFLOW_LABEL_LIMIT = 63 };
_Static_assert(WORKFLOW_LABEL_LIMIT < ZIST_PATTERN_SIZE, "Workflow literal buffer must fit a node label.");

/** Append graph metadata as a quoted string, escaping controls and workflow block delimiters. */
static bool append_workflow_literal(RunnerText *out, const char *value, size_t length)
{
    static const char hex[] = "0123456789abcdef";
    char quoted[6 * ZIST_PATTERN_SIZE + 3];
    char *at = quoted;
    *at++ = '"';
    for (size_t i = 0; i < length; ++i) {
        unsigned char byte = (unsigned char)value[i];
        if (byte < 0x20 || byte == 0x7f || byte == '<' || byte == '>' || byte == '&') {
            memcpy(at, "\\u00", 4);
            at += 4;
            *at++ = hex[byte >> 4];
            *at++ = hex[byte & 15];
        } else {
            if (byte == '"' || byte == '\\') *at++ = '\\';
            *at++ = (char)byte;
        }
    }
    *at++ = '"';
    *at = '\0';
    return runner_text_append(out, quoted);
}

/** Append a node's display label, shortening oversized imported titles on a UTF-8 boundary. */
static bool append_workflow_label(RunnerText *out, const Step *node, const Zist_NodeType *type)
{
    const char *label = node->title && *node->title ? node->title : type->name;
    size_t length = 0;
    while (length < WORKFLOW_LABEL_LIMIT && label[length]) ++length;
    bool shortened = label[length] != '\0';
    while (length && ((unsigned char)label[length] & 0xc0) == 0x80) --length;
    return append_workflow_literal(out, label, length) && (!shortened || runner_text_append(out, "…"));
}

/** Return the pattern and byte length used by the automatic Decision matcher. */
static const char *decision_pattern(const Zist_DecisionConfig *decision, size_t *length)
{
    const char *pattern = decision->pattern + strspn(decision->pattern, " \t\r\n");
    *length = strlen(pattern);
    while (*length && isspace((unsigned char)pattern[*length - 1])) --*length;
    return pattern;
}

/** Describe which outcome a direct Decision consumer takes for the agent's reply. */
static bool append_workflow_rule(RunnerText *out, const Zist_DecisionConfig *decision)
{
    if (decision->mode == ZIST_DECISION_ASK) return runner_text_append(out, "A human chooses Pass or Fail.\n");
    size_t length;
    const char *pattern = decision_pattern(decision, &length);
    const char *details = decision->mode == ZIST_DECISION_STARTS_WITH ?
        ", ignoring leading Markdown markers and indentation" :
        decision->mode == ZIST_DECISION_EQUALS ? ", ignoring surrounding whitespace" : "";
    return runner_text_append(out, zist_decision_mode_name(decision->mode)) &&
           runner_text_append(out, " ") && append_workflow_literal(out, pattern, length) &&
           append_format(out, " (%s%s).", decision->case_sensitive ? "case-sensitive" : "case-insensitive", details) &&
           runner_text_append(out, length ? "\n" : " An empty pattern cannot pass.\n");
}

/** Append immediate input wiring and the Decision rules applied directly to this step's reply. */
static bool append_workflow_context(RunnerText *out, const Zist_Runner *runner, const Step *step)
{
    RunnerText context = {0};
    const Zist_NodeType *agent = zist_node_type(ZIST_NODE_AGENT);
    const Zist_NodeType *gate = zist_node_type(ZIST_NODE_DECISION);
    bool ok = true;
    for (size_t i = 0; ok && i < agent->input_count; ++i) {
        StepInput link = step->inputs[i];
        if (link.step >= runner->step_count) continue;
        const Step *source = &runner->steps[link.step];
        const Zist_NodeType *type = zist_node_type(source->kind);
        if (link.port < 0 || (size_t)link.port >= type->output_count) continue;
        ok = append_format(&context, "%s comes from %s ", agent->inputs[i], type->name) &&
             append_workflow_label(&context, source, type) &&
             append_format(&context, " (%s output).\n", type->outputs[link.port], NULL);
    }
    bool has_gates = false;
    for (size_t i = 0; ok && i < runner->step_count; ++i) {
        const Step *consumer = &runner->steps[i];
        if (consumer->kind != ZIST_NODE_DECISION) continue;
        StepInput link = consumer->inputs[ZIST_DECISION_VALUE];
        if (link.step >= runner->step_count || &runner->steps[link.step] != step || link.port != 0) continue;
        if (!has_gates) {
            ok = (!context.length || runner_text_append(&context, "\n")) &&
                 runner_text_append(&context, "Your final reply goes directly to the Decisions below. "
                "An automatic Decision takes Pass only if its rule matches your reply. "
                "Use a passing pattern only when your findings support that outcome.\n");
            has_gates = true;
        }
        ok = ok && runner_text_append(&context, "Decision ") && append_workflow_label(&context, consumer, gate) &&
             append_format(&context, " (%s input): ", gate->inputs[ZIST_DECISION_VALUE], NULL) &&
             append_workflow_rule(&context, &consumer->decision);
    }
    if (ok && context.length) {
        ok = runner_text_append(out, "<workflow_context>\nQuoted labels and patterns use JSON string escaping.\n") &&
             runner_text_append(out, context.data) &&
             runner_text_append(out, "</workflow_context>\n\n");
    }
    free(context.data);
    return ok;
}

bool runner_compose_prompt(Zist_Runner *runner, Step *step, const char *prompt)
{
    SessionLane *lane = &step->session->lanes[step->config.provider];
    bool fresh = !lane->resume;
    size_t current = runner->turns.count ? runner->turns.count - 1 : 0;
    step->pending = (SessionLane){.seen = fresh ? 0 : lane->seen, .context_hash = fresh ? 0 : lane->context_hash,
                                  .memory_hash = fresh ? 0 : lane->memory_hash};
    RunnerText out = {0};
    bool ok = true;

    const char *instructions = runner_input_value(runner, step, ZIST_AGENT_INSTRUCTIONS);
    const char *skills = runner_input_value(runner, step, ZIST_AGENT_SKILLS);
    if (instructions || skills) {
        RunnerText context = {0};
        ok = (!instructions || append_format(&context, "<instructions>\n%s\n</instructions>\n\n", instructions, NULL)) &&
             (!skills || append_format(&context, "<skills>\n%s\n</skills>\n\n", skills, NULL));
        uint64_t hash = ok ? runner_hash(context.data) : 0;
        if (ok && hash != step->pending.context_hash) ok = runner_text_append(&out, context.data);
        step->pending.context_hash = hash;
        free(context.data);
    } else {
        step->pending.context_hash = 0;
    }

    if (ok && step->config.use_memory && runner->memory) {
        char *facts = zist_memory_compose(runner->memory);
        RunnerText memory = {0};
        ok = append_format(&memory, "<project_memory>\n%s%s\n", facts ? "Facts saved in earlier sessions on this project:\n" :
                           "No facts have been saved for this project yet.\n", facts) &&
             append_format(&memory, "%s\n</project_memory>\n\n", memory_protocol, NULL);
        uint64_t hash = ok ? runner_hash(memory.data) : 0;
        if (ok && hash != step->pending.memory_hash) ok = runner_text_append(&out, memory.data);
        step->pending.memory_hash = hash;
        free(memory.data);
        free(facts);
    }

    if (ok && step->config.share_history) {
        bool failed;
        char *history = conversation_history(runner, step, step->pending.seen, fresh, &failed);
        ok = !failed && (!history || runner_text_append(&out, history));
        free(history);
    }
    step->pending.seen = current;

    if (ok && step->interrupted) {
        ok = runner_text_append(&out, "<resumed>\nYour previous attempt at this prompt was stopped before it finished. "
                                "Check what was already done, then finish the task.\n</resumed>\n\n");
    }
    ok = ok && append_workflow_context(&out, runner, step) && runner_text_append(&out, prompt);
    if (!ok) {
        free(out.data);
        return false;
    }
    free(step->prompt);
    step->prompt = out.data;
    return true;
}

/** Find needle in haystack, optionally ignoring ASCII case. */
static const char *find_text(const char *haystack, const char *needle, bool case_sensitive)
{
    if (case_sensitive) return strstr(haystack, needle);
    size_t length = strlen(needle);
    for (const char *at = haystack; *at; ++at) {
        size_t i = 0;
        while (i < length && at[i] && tolower((unsigned char)at[i]) == tolower((unsigned char)needle[i])) ++i;
        if (i == length) return at;
    }
    return length ? NULL : haystack;
}

/** Compare length bytes, optionally ignoring ASCII case. */
static bool same_prefix(const char *a, const char *b, size_t length, bool case_sensitive)
{
    for (size_t i = 0; i < length; ++i) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (!x || !y) return false;
        if (case_sensitive ? x != y : tolower(x) != tolower(y)) return false;
    }
    return true;
}

bool runner_decision_passes(const Zist_DecisionConfig *decision, const char *value)
{
    if (!value) return false;
    size_t pattern_length;
    const char *pattern = decision_pattern(decision, &pattern_length);
    if (!pattern_length) return false;
    char *needle = runner_copy_prefix(pattern, pattern_length);
    if (!needle) return false;
    const char *start = value + strspn(value, " \t\r\n");
    bool passes = false;
    switch (decision->mode) {
    case ZIST_DECISION_CONTAINS:
        passes = find_text(value, needle, decision->case_sensitive) != NULL;
        break;
    case ZIST_DECISION_STARTS_WITH:
        for (const char *line = value; line && !passes; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
            const char *text = line;
            while (*text == '*' || *text == '#' || *text == '>' || *text == '`' || *text == '-' || *text == ' ' ||
                   *text == '\t') {
                ++text;
            }
            passes = same_prefix(text, needle, pattern_length, decision->case_sensitive);
        }
        break;
    case ZIST_DECISION_EQUALS: {
        size_t length = strlen(start);
        while (length && isspace((unsigned char)start[length - 1])) --length;
        passes = length == pattern_length && same_prefix(start, needle, length, decision->case_sensitive);
        break;
    }
    default:
        break;
    }
    free(needle);
    return passes;
}

bool runner_usage_limited(const char *text)
{
    static const char *const phrases[] = {
        "usage limit", "rate limit", "limit reached", "hit your limit", "reached your limit", "quota",
        "out of credits", "insufficient credits", "too many requests", "usagelimitexceeded", "limit exceeded",
    };
    if (!text) return false;
    for (size_t i = 0; i < sizeof(phrases) / sizeof(phrases[0]); ++i) {
        if (find_text(text, phrases[i], false)) return true;
    }
    return false;
}

bool runner_missing_session(const char *text)
{
    if (!text) return false;
    if (find_text(text, "no conversation found", false) || find_text(text, "no rollout found", false)) return true;
    bool subject = find_text(text, "session", false) || find_text(text, "thread", false) ||
                   find_text(text, "conversation", false);
    return subject && (find_text(text, "not found", false) || find_text(text, "does not exist", false));
}
