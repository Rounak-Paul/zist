#include "agent_internal.h"
#include "cursor_usage.h"
#include "memory.h"
#include "runner_internal.h"
#include "sessions.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>
#include <yyjson.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/*
 * Two messages: the first ran through Default, where a planner and a worker answered and a gate judged; the second,
 * current one runs through Review.
 */
static const char conversation[] =
    "{\"turns\":["
    "{\"message\":\"Plan the login page\",\"flow\":\"Default\",\"outcome\":\"done\",\"items\":["
    "{\"kind\":\"agent\",\"key\":\"planner\",\"title\":\"Planner\",\"provider\":\"claude\",\"state\":\"done\","
    "\"text\":\"PLAN-ALPHA\"},"
    "{\"kind\":\"agent\",\"key\":\"worker\",\"title\":\"Worker\",\"provider\":\"claude\",\"state\":\"done\","
    "\"text\":\"WORK-ALPHA\"},"
    "{\"kind\":\"decision\",\"key\":\"gate\",\"title\":\"Gate\",\"success\":false}]},"
    "{\"message\":\"Now add tests\",\"flow\":\"Review\",\"outcome\":\"done\",\"items\":[]}],"
    "\"agents\":[{\"key\":\"worker\",\"flow\":\"Default\",\"provider\":\"claude\",\"lanes\":["
    "{\"provider\":\"claude\",\"resume\":\"session-1\",\"seen\":0}]}]}";

/** Load a conversation into a runner from JSON text. */
static bool load(Zist_Runner *runner, const char *json)
{
    yyjson_doc *doc = yyjson_read(json, strlen(json), 0);
    const char *error = NULL;
    bool loaded = doc && zist_runner_load(runner, yyjson_doc_get_root(doc), &error);
    if (!loaded) fprintf(stderr, "load failed: %s\n", error ? error : "invalid JSON");
    yyjson_doc_free(doc);
    return loaded;
}

/** Serialize a runner's conversation as owned JSON text. */
static char *save(const Zist_Runner *runner)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    if (root) yyjson_mut_doc_set_root(doc, root);
    char *json = root && zist_runner_save(runner, doc, root) ? yyjson_mut_write(doc, 0, NULL) : NULL;
    yyjson_mut_doc_free(doc);
    return json;
}

/** Find the runner's stored session for a node. */
static Session *session_of(const Zist_Runner *runner, const char *key)
{
    Session *const *sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) {
        if (!strcmp(sessions[i]->key, key)) return sessions[i];
    }
    return NULL;
}

/** Make an unconnected agent step for a node, so only the conversation and memory shape its prompt. */
static Step agent_step(const char *key, Session *session, Zist_AgentProvider provider)
{
    Step step = {.kind = ZIST_NODE_AGENT, .session = session, .branch = -1};
    snprintf(step.key, sizeof(step.key), "%s", key);
    step.config = (Zist_AgentConfig){.provider = provider, .share_history = true, .use_memory = true};
    for (int i = 0; i < ZIST_NODE_INPUT_LIMIT; ++i) step.inputs[i] = (StepInput){.step = SIZE_MAX};
    return step;
}

/** A continued session is told what other agents said in earlier messages, once, but never its own replies. */
static void test_history(Zist_Runner *runner)
{
    Session *worker = session_of(runner, "worker");
    CHECK(worker && worker->lanes[ZIST_PROVIDER_CLAUDE].resume);
    if (!worker) return;

    Step step = agent_step("worker", worker, ZIST_PROVIDER_CLAUDE);
    CHECK(runner_compose_prompt(runner, &step, "Write the tests"));
    const char *prompt = step.prompt ? step.prompt : "";
    CHECK(strstr(prompt, "<conversation_history>"));
    CHECK(strstr(prompt, "Plan the login page"));
    CHECK(strstr(prompt, "(flow: Default)"));
    CHECK(strstr(prompt, "PLAN-ALPHA"));
    CHECK(!strstr(prompt, "WORK-ALPHA"));
    CHECK(strstr(prompt, "Decision Gate: Fail"));
    CHECK(!strstr(prompt, "Now add tests"));
    size_t length = strlen(prompt);
    CHECK(length >= 15 && !strcmp(prompt + length - 15, "Write the tests"));
    CHECK(step.pending.seen == 1);

    worker->lanes[ZIST_PROVIDER_CLAUDE].seen = step.pending.seen;
    CHECK(runner_compose_prompt(runner, &step, "Again"));
    CHECK(step.prompt && !strstr(step.prompt, "<conversation_history>"));

    Step switched = agent_step("worker", worker, ZIST_PROVIDER_CODEX);
    CHECK(runner_compose_prompt(runner, &switched, "Continue on Codex"));
    CHECK(switched.prompt && strstr(switched.prompt, "WORK-ALPHA") && strstr(switched.prompt, "PLAN-ALPHA"));

    Step isolated = agent_step("worker", worker, ZIST_PROVIDER_CODEX);
    isolated.config.share_history = false;
    CHECK(runner_compose_prompt(runner, &isolated, "Alone"));
    CHECK(isolated.prompt && !strcmp(isolated.prompt, "Alone"));

    Step interrupted = agent_step("worker", worker, ZIST_PROVIDER_CLAUDE);
    interrupted.interrupted = true;
    CHECK(runner_compose_prompt(runner, &interrupted, "Finish"));
    CHECK(interrupted.prompt && strstr(interrupted.prompt, "<resumed>"));

    Session other = {.runner = runner};
    snprintf(other.flow, sizeof(other.flow), "Review");
    snprintf(other.key, sizeof(other.key), "worker");
    Step elsewhere = agent_step("worker", &other, ZIST_PROVIDER_CLAUDE);
    CHECK(runner_compose_prompt(runner, &elsewhere, "Review the work"));
    CHECK(elsewhere.prompt && strstr(elsewhere.prompt, "WORK-ALPHA"));

    free(step.prompt);
    free(switched.prompt);
    free(isolated.prompt);
    free(interrupted.prompt);
    free(elsewhere.prompt);
}

/** Agent sessions belong to a flow and a node; switching flows keeps the conversation, and renames follow it. */
static void test_flows(void)
{
    Zist_Runner *runner = zist_runner_create();
    CHECK(runner && load(runner, conversation));
    if (!runner) return;
    CHECK(!strcmp(runner->run_flow, "Review"));
    snprintf(runner->run_flow, sizeof(runner->run_flow), "Review");
    CHECK(!runner_session(runner, "worker", false));
    snprintf(runner->run_flow, sizeof(runner->run_flow), "Default");
    CHECK(runner_session(runner, "worker", false) == session_of(runner, "worker"));

    CHECK(zist_runner_set_flow(runner, "/flows/Default"));
    CHECK(zist_runner_turn_count(runner) == 2);
    CHECK(zist_runner_move_flow(runner, "/flows/Shipping"));
    const char *message = NULL, *flow = NULL;
    CHECK(zist_runner_turn(runner, 0, &message, &flow) && !strcmp(flow, "Shipping"));
    CHECK(zist_runner_turn(runner, 1, &message, &flow) && !strcmp(flow, "Review") && !strcmp(message, "Now add tests"));
    CHECK(!zist_runner_turn(runner, 2, &message, &flow));
    CHECK(session_of(runner, "worker") && !strcmp(session_of(runner, "worker")->flow, "Shipping"));
    CHECK(zist_runner_set_flow(runner, "/flows/Review"));
    CHECK(zist_runner_turn_count(runner) == 2 && !zist_runner_run_flow(runner));
    zist_runner_rename_flow(runner, "Shipping", "Release");
    CHECK(zist_runner_turn(runner, 0, &message, &flow) && !strcmp(flow, "Release"));
    CHECK(session_of(runner, "worker") && !strcmp(session_of(runner, "worker")->flow, "Release"));
    zist_runner_destroy(runner);
}

/** Project memory reaches every agent that uses it, and a continued session is told again only after it changes. */
static void test_memory(Zist_Runner *runner, const char *home)
{
    Zist_Memory *memory = zist_memory_open(home, "/projects/context");
    CHECK(memory && zist_memory_add(memory, "The API lives in server/", "You"));
    if (!memory) return;
    zist_runner_set_memory(runner, memory);
    Session *worker = session_of(runner, "worker");
    if (!worker) {
        zist_runner_set_memory(runner, NULL);
        zist_memory_destroy(memory);
        return;
    }
    Step step = agent_step("worker", worker, ZIST_PROVIDER_CLAUDE);
    CHECK(runner_compose_prompt(runner, &step, "Go"));
    CHECK(step.prompt && strstr(step.prompt, "<project_memory>") && strstr(step.prompt, "- The API lives in server/"));
    CHECK(step.prompt && strstr(step.prompt, "<remember>"));

    worker->lanes[ZIST_PROVIDER_CLAUDE].memory_hash = step.pending.memory_hash;
    CHECK(runner_compose_prompt(runner, &step, "Go"));
    CHECK(step.prompt && !strstr(step.prompt, "<project_memory>"));

    CHECK(zist_memory_add(memory, "Run ctest after building", "Worker"));
    CHECK(runner_compose_prompt(runner, &step, "Go"));
    CHECK(step.prompt && strstr(step.prompt, "- Run ctest after building"));

    Step without = agent_step("worker", worker, ZIST_PROVIDER_CLAUDE);
    without.config.use_memory = false;
    CHECK(runner_compose_prompt(runner, &without, "Go"));
    CHECK(without.prompt && !strstr(without.prompt, "<project_memory>"));

    free(step.prompt);
    free(without.prompt);
    zist_runner_set_memory(runner, NULL);
    zist_memory_destroy(memory);
}

/** A saved conversation loads back into an equal one, lanes included. */
static void test_round_trip(const Zist_Runner *runner)
{
    char *first = save(runner);
    CHECK(first && strstr(first, "session-1"));
    Zist_Runner *copy = zist_runner_create();
    CHECK(copy && first && load(copy, first));
    char *second = copy ? save(copy) : NULL;
    CHECK(first && second && !strcmp(first, second));
    CHECK(copy && zist_runner_turn_count(copy) == 2);
    CHECK(copy && zist_runner_first_message(copy) && !strcmp(zist_runner_first_message(copy), "Plan the login page"));
    CHECK(copy && !zist_runner_can_resume(copy) && zist_runner_phase(copy) == ZIST_RUN_IDLE);
    free(first);
    free(second);
    zist_runner_destroy(copy);

    Zist_Runner *broken = zist_runner_create();
    yyjson_doc *doc = yyjson_read("{\"turns\":3}", 11, 0);
    const char *error = NULL;
    CHECK(broken && doc && !zist_runner_load(broken, yyjson_doc_get_root(doc), &error) && error);
    yyjson_doc_free(doc);
    zist_runner_destroy(broken);
}

/** Write a file under home, creating nothing else. */
static bool write_file(const char *home, const char *relative, const char *text)
{
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s", home, relative);
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    bool written = fputs(text, file) >= 0;
    return fclose(file) == 0 && written;
}

/** Report whether a file under home exists. */
static bool file_exists(const char *home, const char *relative)
{
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s", home, relative);
    FILE *file = fopen(path, "rb");
    if (file) fclose(file);
    return file != NULL;
}

/** Sessions are listed from their summaries, opened from their conversations, renamed, and deleted with both files. */
static void test_sessions(const char *home)
{
    char folder[1200];
    uv_fs_t request;
    snprintf(folder, sizeof(folder), "%s/.zist", home);
    uv_fs_mkdir(NULL, &request, folder, 0755, NULL);
    uv_fs_req_cleanup(&request);
    snprintf(folder, sizeof(folder), "%s/.zist/sessions", home);
    uv_fs_mkdir(NULL, &request, folder, 0755, NULL);
    uv_fs_req_cleanup(&request);
    CHECK(write_file(home, ".zist/sessions/s1-abc.json",
                     "{\"version\":2,\"id\":\"s1-abc\",\"title\":\"Login work\",\"project\":\"/projects/context\","
                     "\"flows\":[\"Default\",\"Review\"],\"search\":\"Plan the login page\\nNow add tests\","
                     "\"created\":100,\"updated\":300,\"messages\":2,\"status\":\"paused\"}"));
    CHECK(write_file(home, ".zist/sessions/s1-abc.conversation.json", conversation));
    CHECK(write_file(home, ".zist/sessions/s2-def.json",
                     "{\"version\":2,\"id\":\"s2-def\",\"title\":\"Lost\",\"project\":\"/projects/context\","
                     "\"flows\":[\"Default\"],\"created\":100,\"updated\":200,\"messages\":1,\"status\":\"idle\"}"));
    CHECK(write_file(home, ".zist/sessions/s3-ghi.json",
                     "{\"version\":2,\"id\":\"s3-ghi\",\"title\":\"Elsewhere\",\"project\":\"/projects/other\","
                     "\"flow\":\"Review\",\"created\":100,\"updated\":400,\"messages\":1,\"status\":\"idle\"}"));
    CHECK(write_file(home, ".zist/sessions/broken.json", "{not json"));

    Zist_Runner *runner = zist_runner_create();
    Zist_Sessions *sessions = runner ? zist_sessions_create(home, runner) : NULL;
    CHECK(sessions);
    if (!sessions) {
        zist_runner_destroy(runner);
        return;
    }
    CHECK(zist_sessions_set_project(sessions, "/projects/context"));
    size_t count = 0;
    const Zist_SessionInfo *list = zist_sessions_list(sessions, &count);
    CHECK(count == 2 && list && !strcmp(list[0].id, "s1-abc") && list[0].messages == 2 &&
          list[0].status == ZIST_SESSION_PAUSED && !strcmp(list[0].flows, "Default, Review"));
    CHECK(zist_sessions_find(sessions, "s3-ghi") && !zist_sessions_active(sessions));
    if (count == 2) {
        CHECK(zist_sessions_matches(&list[0], NULL) && zist_sessions_matches(&list[0], "  "));
        CHECK(zist_sessions_matches(&list[0], "LOGIN tests"));
        CHECK(zist_sessions_matches(&list[0], "review"));
        CHECK(!zist_sessions_matches(&list[0], "login deploy"));
        CHECK(!zist_sessions_matches(&list[1], "login"));
    }

    zist_sessions_rename_flow(sessions, "Review", "Audit");
    CHECK(!strcmp(zist_sessions_find(sessions, "s1-abc")->flows, "Default, Audit"));
    CHECK(!strcmp(zist_sessions_find(sessions, "s3-ghi")->flows, "Review"));
    CHECK(!strcmp(zist_sessions_find(sessions, "s2-def")->flows, "Default"));

    const char *error = NULL;
    CHECK(!zist_sessions_open(sessions, "s2-def", &error) && error);
    CHECK(!zist_sessions_open(sessions, "missing", &error) && error);
    CHECK(zist_sessions_open(sessions, "s1-abc", &error));
    CHECK(zist_sessions_active(sessions) && !strcmp(zist_sessions_active(sessions), "s1-abc"));
    CHECK(zist_runner_turn_count(runner) == 2);
    const char *message = NULL, *flow = NULL;
    CHECK(zist_runner_turn(runner, 1, &message, &flow) && !strcmp(flow, "Audit"));

    CHECK(zist_sessions_rename(sessions, "s1-abc", "Renamed"));
    CHECK(!strcmp(zist_sessions_find(sessions, "s1-abc")->title, "Renamed"));
    CHECK(zist_sessions_rename(sessions, "s1-abc", "   "));
    CHECK(!strcmp(zist_sessions_find(sessions, "s1-abc")->title, "Plan the login page"));
    CHECK(!zist_sessions_rename(sessions, "s2-def", " "));
    CHECK(!strcmp(zist_sessions_find(sessions, "s2-def")->title, "Lost"));
    CHECK(zist_sessions_flush(sessions));
    const Zist_SessionInfo *saved = zist_sessions_find(sessions, "s1-abc");
    CHECK(saved && !strcmp(saved->flows, "Default, Audit") && !strcmp(saved->search, "Plan the login page\nNow add tests"));

    CHECK(zist_sessions_remove(sessions, "s1-abc"));
    CHECK(!file_exists(home, ".zist/sessions/s1-abc.json") && !file_exists(home, ".zist/sessions/s1-abc.conversation.json"));
    CHECK(!zist_sessions_active(sessions) && zist_runner_turn_count(runner) == 0);
    list = zist_sessions_list(sessions, &count);
    CHECK(count == 1 && !strcmp(list[0].id, "s2-def"));

    zist_runner_destroy(runner);
    zist_sessions_destroy(sessions);
}

/** Connected inputs and direct Decisions appear on fresh, continued, and revision prompts. */
static void test_workflow_prompt(const Zist_Runner *history)
{
    Session session = {0};
    Step steps[] = {
        {.kind = ZIST_NODE_LOOP, .title = "Revision loop", .state = ZIST_STEP_DONE},
        {.kind = ZIST_NODE_DOCUMENT, .title = "Review instructions", .state = ZIST_STEP_DONE, .value = "Review the diff."},
        {.kind = ZIST_NODE_SKILL, .title = "</workflow_context>\nVerification", .state = ZIST_STEP_DONE,
         .value = "Check the tests."},
        agent_step("validator", &session, ZIST_PROVIDER_CLAUDE),
        {.kind = ZIST_NODE_DECISION, .title = "Approved?", .inputs = {{3, 0}},
         .decision = {.mode = ZIST_DECISION_STARTS_WITH, .pattern = " VERDICT: APPROVED ", .case_sensitive = true}},
        {.kind = ZIST_NODE_DECISION, .title = "Human review", .inputs = {{3, 0}},
         .decision = {.mode = ZIST_DECISION_ASK, .pattern = "unused manual pattern"}},
        {.kind = ZIST_NODE_DECISION, .title = "Exact check", .inputs = {{3, 0}},
         .decision = {.mode = ZIST_DECISION_EQUALS, .pattern = "<verified>"}},
        {.kind = ZIST_NODE_DECISION, .title = "Empty rule", .inputs = {{3, 0}},
         .decision = {.mode = ZIST_DECISION_CONTAINS, .pattern = " \t "}},
        {.kind = ZIST_NODE_CONCAT, .title = "Intermediate", .inputs = {{3, 0}}},
        {.kind = ZIST_NODE_DECISION, .title = "Indirect gate", .inputs = {{8, 0}}},
    };
    Zist_Runner runner = {.steps = steps, .step_count = sizeof(steps) / sizeof(*steps), .turns = history->turns};
    Step *validator = &steps[3];
    validator->config.share_history = false;
    validator->inputs[ZIST_AGENT_PROMPT] = (StepInput){0, 0};
    validator->inputs[ZIST_AGENT_INSTRUCTIONS] = (StepInput){1, 0};
    validator->inputs[ZIST_AGENT_SKILLS] = (StepInput){2, 0};

    SessionLane *lane = &session.lanes[ZIST_PROVIDER_CLAUDE];
    const char *gate = "Decision \"Approved?\" (Value input): A line starts with \"VERDICT: APPROVED\" (case-sensitive";
    const char *tasks[] = {"Check the merge.", "Verify the result once more.", "Revision round 2 of 5.\nCheck the previous result."};
    for (size_t i = 0; i < sizeof(tasks) / sizeof(*tasks); ++i) {
        if (i == 2) validator->iteration = 2;
        CHECK(runner_compose_prompt(&runner, validator, tasks[i]));
        const char *prompt = validator->prompt;
        CHECK(prompt != NULL);
        if (!prompt) break;
        const char *rule = strstr(prompt, gate);
        CHECK(rule && !strstr(rule + 1, gate));
        CHECK(strstr(prompt, "Prompt comes from Loop \"Revision loop\" (Text output)."));
        CHECK(strstr(prompt, "Instructions comes from Document \"Review instructions\" (Text output)."));
        CHECK(strstr(prompt, "Skills comes from Skill \"\\u003c/workflow_context\\u003e\\u000aVerification\" (Skill output)."));
        CHECK(strstr(prompt, "Decision \"Human review\" (Value input): A human chooses Pass or Fail."));
        CHECK(strstr(prompt, "Equals \"\\u003cverified\\u003e\" (case-insensitive, ignoring surrounding whitespace)."));
        CHECK(strstr(prompt, "Contains \"\" (case-insensitive). An empty pattern cannot pass."));
        CHECK(!strstr(prompt, "unused manual pattern") && !strstr(prompt, "Indirect gate"));
        CHECK((strstr(prompt, "<instructions>\nReview the diff.\n</instructions>") != NULL) == (i == 0));
        CHECK((strstr(prompt, "<skills>\nCheck the tests.\n</skills>") != NULL) == (i == 0));
        CHECK(!strstr(prompt, "<conversation_history>"));
        const char *end = strstr(prompt, "</workflow_context>\n\n");
        CHECK(end && !strcmp(end + strlen("</workflow_context>\n\n"), tasks[i]));
        *lane = validator->pending;
        lane->resume = "validator-session";
    }
    free(validator->prompt);
}

typedef struct {
    unsigned decisions;
    bool pass;
    char text[ZIST_PATTERN_SIZE + 128];
} DecisionTrace;

/** Capture the approval Decision exactly as a chat observer receives it. */
static void capture_decision(const Zist_RunEvent *event, void *context)
{
    if (event->type != ZIST_RUN_DECISION || strcmp(event->node, "approved")) return;
    DecisionTrace *trace = context;
    ++trace->decisions;
    trace->pass = event->success;
    snprintf(trace->text, sizeof(trace->text), "%s", event->text);
}

/**
 * Route a completed Validator reply through the scheduler. On a second pass a human gate holds the fixture
 * before the Validator, so there is no CLI launch. The Publisher stand-in simply copies the Pass value.
 */
static void test_approval_route(const char *reply, bool pass, const char *diagnostic)
{
    enum { LOOP, HOLD, VALIDATOR, APPROVED, PUBLISHER, REVISION, STEP_COUNT };
    Zist_Runner *runner = zist_runner_create();
    CHECK(runner != NULL);
    if (!runner) return;
    bool loaded = load(runner, conversation);
    CHECK(loaded);
    if (!loaded) {
        zist_runner_destroy(runner);
        return;
    }
    runner->steps = calloc(STEP_COUNT, sizeof(*runner->steps));
    CHECK(runner->steps != NULL);
    if (!runner->steps) {
        zist_runner_destroy(runner);
        return;
    }
    static const char *const keys[] = {"loop", "hold", "validator", "approved", "publisher", "revision"};
    static const Zist_NodeKind kinds[] = {ZIST_NODE_LOOP, ZIST_NODE_DECISION, ZIST_NODE_AGENT,
                                         ZIST_NODE_DECISION, ZIST_NODE_CONCAT, ZIST_NODE_CONCAT};
    Step *steps = runner->steps;
    runner->step_count = STEP_COUNT;
    for (size_t i = 0; i < STEP_COUNT; ++i) {
        steps[i].kind = kinds[i];
        steps[i].title = runner_copy(keys[i]);
        snprintf(steps[i].key, sizeof(steps[i].key), "%s", keys[i]);
        steps[i].branch = -1;
        steps[i].state = ZIST_STEP_PENDING;
        for (int input = 0; input < ZIST_NODE_INPUT_LIMIT; ++input) steps[i].inputs[input].step = SIZE_MAX;
    }
    steps[LOOP].state = steps[HOLD].state = steps[VALIDATOR].state = ZIST_STEP_DONE;
    steps[LOOP].iteration = 1;
    steps[LOOP].loop.max_iterations = 2;
    steps[LOOP].inputs[ZIST_LOOP_FEEDBACK] = (StepInput){REVISION, 0};
    steps[HOLD].decision.mode = ZIST_DECISION_ASK;
    steps[HOLD].branch = ZIST_DECISION_PASS;
    steps[HOLD].inputs[ZIST_DECISION_VALUE] = (StepInput){LOOP, 0};
    steps[VALIDATOR].inputs[ZIST_AGENT_PROMPT] = (StepInput){HOLD, ZIST_DECISION_PASS};
    steps[VALIDATOR].value = runner_copy(reply);
    steps[APPROVED].inputs[ZIST_DECISION_VALUE] = (StepInput){VALIDATOR, 0};
    steps[APPROVED].decision = (Zist_DecisionConfig){.mode = ZIST_DECISION_STARTS_WITH, .pattern = "VERDICT: APPROVED"};
    steps[PUBLISHER].inputs[0] = (StepInput){APPROVED, ZIST_DECISION_PASS};
    steps[REVISION].inputs[0] = (StepInput){APPROVED, ZIST_DECISION_FAIL};

    DecisionTrace trace = {0};
    CHECK(zist_runner_observe(runner, capture_decision, &trace));
    runner->phase = ZIST_RUN_ACTIVE;
    runner->advance = true;
    zist_runner_tick(runner);

    CHECK(trace.decisions == 1 && trace.pass == pass);
    CHECK(strstr(trace.text, "A line starts with \"VERDICT: APPROVED\" (case-insensitive)"));
    if (diagnostic) CHECK(strstr(trace.text, diagnostic));
    char *saved = save(runner);
    CHECK(saved && strstr(saved, "VERDICT: APPROVED") && (!diagnostic || strstr(saved, diagnostic)));
    free(saved);
    if (pass) {
        CHECK(steps[APPROVED].branch == ZIST_DECISION_PASS);
        CHECK(steps[PUBLISHER].state == ZIST_STEP_DONE && steps[PUBLISHER].value && !strcmp(steps[PUBLISHER].value, reply));
        CHECK(steps[REVISION].state == ZIST_STEP_BYPASSED && steps[LOOP].iteration == 1);
    } else {
        CHECK(steps[LOOP].iteration == 2 && steps[LOOP].consumed != 0);
        CHECK(steps[HOLD].state == ZIST_STEP_WAITING && steps[PUBLISHER].value == NULL);
        CHECK(steps[LOOP].value && strstr(steps[LOOP].value, reply && *reply ? reply : "(no feedback text)"));
    }
    zist_runner_destroy(runner);
}

/** How a routed run settled: whether it finished and succeeded. */
typedef struct {
    bool finished, success;
} RunTrace;

/** Record the end of a run. */
static void capture_finish(const Zist_RunEvent *event, void *context)
{
    if (event->type != ZIST_RUN_FINISHED) return;
    RunTrace *trace = context;
    trace->finished = true;
    trace->success = event->success;
}

/**
 * Route a finished planner reply through two Decisions and see which paths run. The build path and the git path meet
 * at a Merge, which runs when either arrives; a Concat over the same pair needs both, and is bypassed otherwise.
 * @param route BUILD_ROUTE, GIT_ROUTE, or ANSWER_ROUTE: the path the reply should take.
 */
enum { BUILD_ROUTE, GIT_ROUTE, ANSWER_ROUTE };
static void test_merge_route(const char *reply, int route)
{
    enum { PLANNER, BUILD, WORK, GIT, JOIN, PUBLISH, BOTH, STEP_COUNT };
    Zist_Runner *runner = zist_runner_create();
    CHECK(runner != NULL);
    if (!runner) return;
    bool loaded = load(runner, conversation);
    runner->steps = loaded ? calloc(STEP_COUNT, sizeof(*runner->steps)) : NULL;
    CHECK(loaded && runner->steps != NULL);
    if (!runner->steps) {
        zist_runner_destroy(runner);
        return;
    }
    static const char *const keys[] = {"planner", "build", "work", "git", "join", "publish", "both"};
    static const Zist_NodeKind kinds[] = {ZIST_NODE_AGENT, ZIST_NODE_DECISION, ZIST_NODE_CONCAT, ZIST_NODE_DECISION,
                                         ZIST_NODE_MERGE, ZIST_NODE_CONCAT, ZIST_NODE_CONCAT};
    Step *steps = runner->steps;
    runner->step_count = STEP_COUNT;
    for (size_t i = 0; i < STEP_COUNT; ++i) {
        steps[i].kind = kinds[i];
        steps[i].title = runner_copy(keys[i]);
        snprintf(steps[i].key, sizeof(steps[i].key), "%s", keys[i]);
        steps[i].branch = -1;
        steps[i].state = ZIST_STEP_PENDING;
        for (int input = 0; input < ZIST_NODE_INPUT_LIMIT; ++input) steps[i].inputs[input].step = SIZE_MAX;
    }
    steps[PLANNER].state = ZIST_STEP_DONE;
    steps[PLANNER].value = runner_copy(reply);
    steps[BUILD].decision = (Zist_DecisionConfig){.mode = ZIST_DECISION_STARTS_WITH, .pattern = "ROUTE: BUILD"};
    steps[BUILD].inputs[ZIST_DECISION_VALUE] = (StepInput){PLANNER, 0};
    steps[WORK].inputs[0] = (StepInput){BUILD, ZIST_DECISION_PASS};
    steps[GIT].decision = (Zist_DecisionConfig){.mode = ZIST_DECISION_STARTS_WITH, .pattern = "ROUTE: GIT"};
    steps[GIT].inputs[ZIST_DECISION_VALUE] = (StepInput){BUILD, ZIST_DECISION_FAIL};
    steps[JOIN].inputs[0] = steps[BOTH].inputs[0] = (StepInput){WORK, 0};
    steps[JOIN].inputs[1] = steps[BOTH].inputs[1] = (StepInput){GIT, ZIST_DECISION_PASS};
    steps[PUBLISH].inputs[0] = (StepInput){JOIN, 0};

    RunTrace trace = {0};
    CHECK(zist_runner_observe(runner, capture_finish, &trace));
    runner->phase = ZIST_RUN_ACTIVE;
    runner->advance = true;
    zist_runner_tick(runner);

    CHECK(trace.finished && trace.success && runner->phase == ZIST_RUN_IDLE);
    CHECK(steps[BOTH].state == ZIST_STEP_BYPASSED);
    CHECK((steps[WORK].state == ZIST_STEP_DONE) == (route == BUILD_ROUTE));
    CHECK((steps[GIT].state == ZIST_STEP_BYPASSED) == (route == BUILD_ROUTE));
    if (route == ANSWER_ROUTE) {
        CHECK(steps[GIT].branch == ZIST_DECISION_FAIL);
        CHECK(steps[JOIN].state == ZIST_STEP_BYPASSED && steps[PUBLISH].state == ZIST_STEP_BYPASSED);
    } else {
        CHECK(steps[JOIN].state == ZIST_STEP_DONE && steps[JOIN].value && !strcmp(steps[JOIN].value, reply));
        CHECK(steps[PUBLISH].state == ZIST_STEP_DONE && steps[PUBLISH].value && !strcmp(steps[PUBLISH].value, reply));
    }
    zist_runner_destroy(runner);
}

/** Rules decide by the start, the whole, or any part of the value; usage-limit failures are recognized. */
static void test_rules(void)
{
    Zist_DecisionConfig starts = {.mode = ZIST_DECISION_STARTS_WITH};
    snprintf(starts.pattern, sizeof(starts.pattern), " VERDICT: APPROVED ");
    CHECK(runner_decision_passes(&starts, "\n**verdict: approved** all good"));
    CHECK(runner_decision_passes(&starts, "## VERDICT: APPROVED"));
    CHECK(runner_decision_passes(&starts, "Let me check the diff.\n\n- **VERDICT: APPROVED**\nAll good"));
    CHECK(!runner_decision_passes(&starts, "VERDICT: CHANGES NEEDED\nThis is not VERDICT: APPROVED yet"));
    CHECK(!runner_decision_passes(&starts, "VERDICT: CHANGES REQUESTED"));
    CHECK(!runner_decision_passes(&starts, NULL));
    starts.case_sensitive = true;
    CHECK(!runner_decision_passes(&starts, "verdict: approved"));

    Zist_DecisionConfig contains = {.mode = ZIST_DECISION_CONTAINS};
    snprintf(contains.pattern, sizeof(contains.pattern), "lgtm");
    CHECK(runner_decision_passes(&contains, "Looks fine, LGTM."));
    CHECK(!runner_decision_passes(&contains, "Needs work"));

    Zist_DecisionConfig equals = {.mode = ZIST_DECISION_EQUALS};
    snprintf(equals.pattern, sizeof(equals.pattern), "yes");
    CHECK(runner_decision_passes(&equals, "  Yes \n"));
    CHECK(!runner_decision_passes(&equals, "yes please"));

    Zist_DecisionConfig empty = {.mode = ZIST_DECISION_CONTAINS};
    CHECK(!runner_decision_passes(&empty, "anything"));

    CHECK(runner_usage_limited("Claude AI usage limit reached|1760000000"));
    CHECK(runner_usage_limited("You've hit your limit · resets 5pm"));
    CHECK(runner_usage_limited("error: usageLimitExceeded"));
    CHECK(!runner_usage_limited("The build failed"));
    CHECK(!runner_usage_limited(NULL));
    CHECK(runner_missing_session("No conversation found with session ID: abc"));
}

/** Collect an agent's reply text the way the runner does. */
static void capture_reply(const Zist_AgentEvent *event, void *context)
{
    char *reply = context;
    size_t length = strlen(reply);
    if (event->type == ZIST_AGENT_TEXT) snprintf(reply + length, 512 - length, "%s", event->text);
}

/** Feed recorded Claude stream events to the driver, without a CLI, and check the assembled reply. */
static void check_claude_reply(const char *const *events, size_t count, const char *expected)
{
    char reply[512] = "", line[512];
    Zist_Agent agent = {.driver = &zist_claude_driver, .observe = capture_reply, .context = reply, .busy = true};
    agent.driver_state = calloc(1, 256);  /* Zeroed and larger than the driver's private state. */
    CHECK(agent.driver_state != NULL);
    if (!agent.driver_state) return;
    for (size_t i = 0; i < count; ++i) {
        snprintf(line, sizeof(line), "{\"type\":\"stream_event\",\"event\":%s}", events[i]);
        zist_agent_receive_line(line, &agent);
    }
    CHECK(!strcmp(reply, expected));
    free(agent.driver_state);
}

/** Collect a driver's activity events as "text|detail|finished" lines. */
static void capture_activity(const Zist_AgentEvent *event, void *context)
{
    if (event->type != ZIST_AGENT_ACTIVITY) return;
    char *out = context;
    size_t length = strlen(out);
    snprintf(out + length, 512 - length, "%s|%s|%d\n", event->text ? event->text : "",
             event->detail ? event->detail : "", event->success);
}

/** Claude Code's compaction of a conversation shows as one finished activity, also with no size reported. */
static void test_claude_compaction(void)
{
    static const char *const lines[] = {
        "{\"type\":\"system\",\"subtype\":\"compact_boundary\",\"uuid\":\"c1\","
        "\"compact_metadata\":{\"trigger\":\"auto\",\"pre_tokens\":118000}}",
        "{\"type\":\"system\",\"subtype\":\"compact_boundary\"}",
        "{\"type\":\"system\",\"subtype\":\"status\"}",
    };
    char activity[512] = "";
    Zist_Agent agent = {.driver = &zist_claude_driver, .observe = capture_activity, .context = activity, .busy = true};
    agent.driver_state = calloc(1, 256);  /* Zeroed and larger than the driver's private state. */
    CHECK(agent.driver_state != NULL);
    if (!agent.driver_state) return;
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) zist_agent_receive_line(lines[i], &agent);
    CHECK(!strcmp(activity, "Compact context|118000 tokens before|0\nCompact context||1\n"
                            "Compact context||0\nCompact context||1\n"));
    free(agent.driver_state);
}

/** A verdict after progress text starts its own line; deltas of one passage stay joined. */
static void test_claude_reply(void)
{
#define MESSAGE_START "{\"type\":\"message_start\"}"
#define BLOCK(kind) "{\"type\":\"content_block_start\",\"content_block\":{\"type\":\"" kind "\"}}"
#define TEXT(value) "{\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"" value "\"}}"
    static const char *const tools[] = {
        MESSAGE_START, BLOCK("text"), TEXT("Checking "), TEXT("the build."), BLOCK("tool_use"),
        MESSAGE_START, BLOCK("text"), TEXT("VERDICT: "), TEXT("APPROVED"),
    };
    const char *separated = "Checking the build.\n\nVERDICT: APPROVED";
    check_claude_reply(tools, sizeof(tools) / sizeof(tools[0]), separated);
    static const char *const thinking[] = {
        MESSAGE_START, BLOCK("thinking"), BLOCK("text"), TEXT("Checking the build."), BLOCK("thinking"),
        BLOCK("text"), TEXT("VERDICT: APPROVED"),
    };
    check_claude_reply(thinking, sizeof(thinking) / sizeof(thinking[0]), separated);
    static const char *const adjacent[] = {
        MESSAGE_START, BLOCK("text"), TEXT("One "), BLOCK("text"), TEXT("sentence."),
    };
    check_claude_reply(adjacent, sizeof(adjacent) / sizeof(adjacent[0]), "One sentence.");
#undef MESSAGE_START
#undef BLOCK
#undef TEXT

    Zist_DecisionConfig gate = {.mode = ZIST_DECISION_STARTS_WITH, .pattern = "VERDICT: APPROVED"};
    CHECK(runner_decision_passes(&gate, separated));
    CHECK(!runner_decision_passes(&gate, "Checking the build.VERDICT: APPROVED"));
}

/** Record every event of a Cursor turn as one line of text. */
static void record_turn(const Zist_AgentEvent *event, void *context)
{
    static const char *const names[] = {
        [ZIST_AGENT_TEXT] = "text", [ZIST_AGENT_THINKING] = "think", [ZIST_AGENT_ACTIVITY] = "tool",
        [ZIST_AGENT_USAGE] = "usage", [ZIST_AGENT_FINISHED] = "end", [ZIST_AGENT_DISCONNECTED] = NULL,
    };
    char *log = context;
    size_t length = strlen(log);
    if (event->type >= sizeof(names) / sizeof(names[0]) || !names[event->type]) return;
    snprintf(log + length, 1024 - length, "%s[%s|%s]%s%s%s;", names[event->type], event->text ? event->text : "",
             event->detail ? event->detail : "", event->success ? "+" : "", event->error ? "!" : "",
             event->limited ? "limit" : "");
}

/** Feed protocol messages to a Cursor turn, without a CLI, and check the events it publishes. */
static void check_cursor_turn(const char *const *messages, size_t count, const char *expected)
{
    char log[1024] = "", line[1024], session[] = "s";
    Zist_Agent agent = {.driver = &zist_cursor_driver, .observe = record_turn, .context = log, .session = session,
                        .busy = true};
    agent.driver_state = calloc(1, 512);  /* Zeroed and larger than the driver's private state. */
    CHECK(agent.driver_state != NULL);
    if (!agent.driver_state) return;
    for (size_t i = 0; i < count; ++i) {
        bool update = strncmp(messages[i], "{\"id\"", 5) != 0;
        snprintf(line, sizeof(line), update ?
                 "{\"method\":\"session/update\",\"params\":{\"sessionId\":\"s\",\"update\":%s}}" : "%s", messages[i]);
        zist_agent_receive_line(line, &agent);
    }
    if (strcmp(log, expected)) fprintf(stderr, "events: %s\nwanted: %s\n", log, expected);
    CHECK(!strcmp(log, expected));
    zist_cursor_driver.dispose(&agent);
}

/** Cursor turns: passages stay apart, tools are described once, and a refusal written as a reply fails the turn. */
static void test_cursor_turn(void)
{
#define SAY(value) "{\"sessionUpdate\":\"agent_message_chunk\",\"content\":{\"type\":\"text\",\"text\":\"" value "\"}}"
#define THINK(value) "{\"sessionUpdate\":\"agent_thought_chunk\",\"content\":{\"type\":\"text\",\"text\":\"" value "\"}}"
#define TOOL(fields) "{\"sessionUpdate\":\"tool_call\",\"toolCallId\":\"t\",\"status\":\"pending\"," fields "}"
#define UPDATE(fields) "{\"sessionUpdate\":\"tool_call_update\",\"toolCallId\":\"t\"," fields "}"
#define END(fields) "{\"id\":5,\"result\":{\"stopReason\":" fields "}}"
#define CHECK_TURN(expected, ...) do { \
        static const char *const messages[] = {__VA_ARGS__}; \
        check_cursor_turn(messages, sizeof(messages) / sizeof(messages[0]), expected); \
    } while (0)
    CHECK_TURN("think[Plan|];text[Checking |];text[it.|];tool[Command|make];tool[Command|ok\nbad\n]+!;"
               "think[\n\n|];think[Done|];text[\n\n|];text[VERDICT: |];text[APPROVED|];usage[|];end[end_turn|]+;",
               THINK("Plan"), SAY("\\n\\nChecking "), SAY("it."),
               TOOL("\"title\":\"`make`\",\"kind\":\"execute\",\"rawInput\":{\"command\":\"make\"}"),
               UPDATE("\"status\":\"in_progress\""),
               UPDATE("\"status\":\"completed\",\"rawOutput\":{\"exitCode\":3,\"stdout\":\"ok\\n\",\"stderr\":\"bad\\n\"}"),
               THINK("Done"), SAY("\\n"), SAY("VERDICT: "), SAY("APPROVED"),
               END("\"end_turn\",\"usage\":{\"inputTokens\":1,\"outputTokens\":2}"));
    CHECK_TURN("tool[Edit files|/a];tool[Edit files|/a\n-two\n+2\n+3\n]+;end[end_turn|]+;",
               TOOL("\"title\":\"Edit File\",\"kind\":\"edit\",\"rawInput\":{}"),
               UPDATE("\"title\":\"Edit `/a`\",\"rawInput\":{\"path\":\"/a\"}"),
               UPDATE("\"status\":\"completed\",\"content\":[{\"type\":\"diff\",\"path\":\"/a\","
                      "\"oldText\":\"one\\ntwo\\nend\\n\",\"newText\":\"one\\n2\\n3\\nend\\n\"}]"),
               END("\"end_turn\""));
    CHECK_TURN("tool[Edit files|/b];tool[Edit files|/b\n+hi\n]+;end[end_turn|]+;",
               TOOL("\"kind\":\"edit\",\"rawInput\":{\"path\":\"/b\"}"),
               UPDATE("\"status\":\"completed\",\"content\":[{\"type\":\"diff\",\"path\":\"/b\","
                      "\"oldText\":\"-- /dev/null\",\"newText\":\"++ b//b\\nhi\"}]"),
               END("\"end_turn\""));
    CHECK_TURN("end[Upgrade your plan to continue|]limit;", SAY("\\n\\nUpgrade your plan to continue"), END("\"end_turn\""));
    CHECK_TURN("text[Hi|];end[Error: offline|];", SAY("Hi"), SAY("\\n\\nError: offline"), END("\"end_turn\""));
    CHECK_TURN("text[Error: |];text[is a prefix|];end[end_turn|]+;", SAY("\\n\\nError: "), SAY("is a prefix"),
               END("\"end_turn\""));
    CHECK_TURN("text[Hi|];end[Cancelled|];", SAY("Hi"), END("\"cancelled\""));
    CHECK_TURN("end[gone|];", "{\"id\":5,\"error\":{\"code\":-32603,\"message\":\"Internal error\","
                             "\"data\":{\"details\":\"gone\"}}}");
    CHECK_TURN("end[lost|];", "{\"id\":5,\"error\":{\"code\":-32602,\"message\":\"Invalid params\","
                             "\"data\":{\"message\":\"lost\"}}}");
#undef SAY
#undef THINK
#undef TOOL
#undef UPDATE
#undef END
#undef CHECK_TURN
}

/** Provider ids survive a round trip, and unknown ones are not mistaken for a provider. */
static void test_providers(void)
{
    for (int i = 0; i < ZIST_PROVIDER_COUNT; ++i) {
        CHECK((int)zist_agent_provider_find(zist_agent_provider_info((Zist_AgentProvider)i)->id) == i);
    }
    CHECK(zist_agent_provider_find("gemini") == ZIST_PROVIDER_COUNT);
    CHECK(zist_agent_provider_find(NULL) == ZIST_PROVIDER_COUNT);
    CHECK(runner_missing_session("Session 00000000-0000-4000-8000-000000000000 not found"));
}

/** The usage screen's rows are read through its colours, and other text with the same words is not mistaken for them. */
static void test_cursor_usage_screen(void)
{
    Zist_CursorUsage usage;
    CHECK(zist_cursor_usage_parse(
        " \x1b[1mUsage\x1b[22m\x1b[2m • \x1b[22mPro        \x1b[2mResets Dec 23\x1b[22m\r\n"
        " \x1b[2mCategory\x1b[22m        \x1b[2mCurrent\x1b[22m             \x1b[2mUsage\x1b[22m\r\n"
        " Included        50% used            \x1b[36m██\x1b[39m\x1b[2m░░\x1b[22m\r\n"
        " \x1b[2m  Auto\x1b[22m          \x1b[2m7% used\x1b[22m             ░░\r\n"
        " \x1b[2m  API\x1b[22m           \x1b[2m100% used\x1b[22m           ██\r\n"
        " On-Demand       $3 / $1,020         \x1b[33m█\x1b[39m░\r\n\r\n \x1b[2m$1,017 remaining\x1b[22m\r\n\r\n"
        " View in dashboard: \x1b]8;;https://cursor.com\x07cursor.com\x1b]8;;\x1b\\\r\n\r\n Esc to close\r\n  Auto\r\n", &usage));
    CHECK(usage.included == 50.0 && usage.automatic == 7.0 && usage.api == 100.0);
    CHECK(!strcmp(usage.resets, "Dec 23"));
    CHECK(!strcmp(usage.on_demand, "$3 / $1,020 · $1,017 remaining"));
    CHECK(!zist_cursor_usage_parse("Usage • Enterprise\r\nCurrent cycle   $12\r\nAuto\r\nIncluded in your plan\r\n\x1b[", &usage));
    CHECK(isnan(usage.included) && !usage.resets[0] && !usage.on_demand[0]);
}

#ifndef _WIN32
/** What a usage reader reported. */
typedef struct {
    int calls;
    bool shown;
    Zist_CursorUsage usage;
} UsageResult;

/** Record a usage reader's result. */
static void usage_read(const Zist_CursorUsage *usage, void *context)
{
    UsageResult *result = context;
    ++result->calls;
    result->shown = usage != NULL;
    if (usage) result->usage = *usage;
}

/** Read the usage from a stand-in CLI whose script follows the prompt, cancelling it at once if asked to. */
static UsageResult read_stand_in(const char *home, const char *script, bool cancel)
{
    UsageResult result = {0};
    char path[1100], chats[1100];
    snprintf(path, sizeof(path), "%s/stand-in", home);
    snprintf(chats, sizeof(chats), "%s/chats", home);
    FILE *file = fopen(path, "w");
    CHECK(file != NULL);
    if (!file) return result;
    fprintf(file, "#!/bin/sh\nstty raw -echo\n[ -t 1 ] && [ -t 2 ] && [ \"$(stty size)\" = '50 120' ] || exit 1\n"
                  "mkdir -p \"$CURSOR_CONFIG_DIR/chats/a/b\" && echo x > \"$CURSOR_CONFIG_DIR/chats/a/b/meta.json\"\n"
                  "keys() { dd bs=1 count=$1 2>/dev/null; }\nprintf 'Cursor Agent\\r\\n\\033[?2004h'\n%s\n", script);
    fclose(file);
    uv_fs_t call;
    CHECK(uv_fs_chmod(NULL, &call, path, 0700, NULL) == 0);
    uv_fs_req_cleanup(&call);
    Zist_CursorUsageReader *reader = zist_cursor_usage_read(path, home, home, usage_read, &result);
    CHECK(reader != NULL);
    if (cancel) zist_cursor_usage_cancel(reader);
    while (zist_cli_poll()) uv_sleep(5);
    CHECK(uv_fs_stat(NULL, &call, chats, NULL) == UV_ENOENT);
    uv_fs_req_cleanup(&call);
    return result;
}

/** The reader runs the usage command in a terminal, and reports every way that can go wrong exactly once. */
static void test_cursor_usage_reader(const char *home)
{
#define MENU "[ \"$(keys 6)\" = /usage ] || exit 1\n" \
             "printf '\\033[2K → /usage     Show plan and on-demand usage\\r\\n   /context   Show context\\r\\n'\n" \
             "[ \"$(keys 1 | od -An -tx1 | tr -d ' ')\" = 0d ] || exit 1\nprintf 'Loading usage data...\\r\\n'\n"
    UsageResult result = read_stand_in(home, MENU
        "printf 'Resets Jan 2\\r\\nIncluded   12%% us'\nsleep 0.1\nprintf 'ed  █\\r\\nEsc to close\\r\\n'\nsleep 60", false);
    CHECK(result.calls == 1 && result.shown && result.usage.included == 12.0 && isnan(result.usage.api));
    CHECK(!strcmp(result.usage.resets, "Jan 2"));
    result = read_stand_in(home, MENU "printf 'Failed to load usage data: offline\\r\\n'\nsleep 60", false);
    CHECK(result.calls == 1 && !result.shown);
    result = read_stand_in(home, "keys 6 >/dev/null\nprintf ' → /usage-limits   Other\\r\\n'\nexit 3", false);
    CHECK(result.calls == 1 && !result.shown);
    result = read_stand_in(home, "sleep 60", true);
    CHECK(result.calls == 0);
#undef MENU
}
#endif

int main(void)
{
    uv_fs_t request;
    if (uv_fs_mkdtemp(NULL, &request, "/tmp/zist-runner-XXXXXX", NULL) < 0) {
        fprintf(stderr, "FAIL: could not create a temporary folder\n");
        return 1;
    }
    char home[1024];
    snprintf(home, sizeof(home), "%s", request.path);
    uv_fs_req_cleanup(&request);

    Zist_Runner *runner = zist_runner_create();
    CHECK(runner && load(runner, conversation));
    if (runner) {
        test_history(runner);
        test_workflow_prompt(runner);
        test_memory(runner, home);
        test_round_trip(runner);
    }
    test_rules();
    test_claude_reply();
    test_claude_compaction();
    test_cursor_turn();
    test_cursor_usage_screen();
#ifndef _WIN32
    test_cursor_usage_reader(home);
#endif
    test_providers();
    test_flows();
    zist_runner_destroy(runner);
    test_approval_route("The retro redesign is merged at 73695e0. I switched your checkout to main, "
                        "which matches origin/main. The working tree is clean.", false, "The input did not match the rule.");
    test_approval_route("The merge commit is on main and the working tree is clean.\n\nVERDICT: APPROVED", true, NULL);
    test_approval_route("", false, "The input was empty.");
    test_merge_route("ROUTE: BUILD\n\n## Goal\nAdd the setting.", BUILD_ROUTE);
    test_merge_route("ROUTE: GIT\n\nFast-forward main to the validated branch and push it.", GIT_ROUTE);
    test_merge_route("ROUTE: ANSWER\n\nYes, both fixes are on main.", ANSWER_ROUTE);
    test_sessions(home);

    char command[1100];
    snprintf(command, sizeof(command), "rm -rf '%s'", home);
    if (system(command) != 0) fprintf(stderr, "warning: could not remove %s\n", home);
    if (failures) fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
