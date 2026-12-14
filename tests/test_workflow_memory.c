#include "flow_preset.h"
#include "memory.h"
#include "workflow.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/** Count the links leaving a node's output. */
static size_t links_from(const Zist_Workflow *workflow, const char *key, int output)
{
    size_t count = 0;
    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        if (!strcmp(links[i].from, key) && links[i].output == output) ++count;
    }
    return count;
}

/** Find the first node of a kind. */
static Zist_WorkflowNode *first_of(Zist_Workflow *workflow, Zist_NodeKind kind)
{
    Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < workflow->nodes.count; ++i) {
        if (nodes[i].type->kind == kind) return &nodes[i];
    }
    return NULL;
}

/** Loops may only close a cycle through Feedback, and every new setting survives a save and load. */
static void test_workflow(void)
{
    Zist_Workflow workflow, loaded;
    zist_workflow_init(&workflow);
    zist_workflow_init(&loaded);
    Zist_WorkflowNode *chat = zist_workflow_add(&workflow, ZIST_NODE_CHAT, 0, 0, NULL, NULL);
    Zist_WorkflowNode *loop = zist_workflow_add(&workflow, ZIST_NODE_LOOP, 200, 0, NULL, NULL);
    Zist_WorkflowNode *agent = zist_workflow_add(&workflow, ZIST_NODE_AGENT, 400, 0, NULL, NULL);
    Zist_WorkflowNode *gate = zist_workflow_add(&workflow, ZIST_NODE_DECISION, 600, 0, "Gate", NULL);
    CHECK(chat && loop && agent && gate);
    if (!chat || !loop || !agent || !gate) return;
    char chat_key[ZIST_NODE_KEY_SIZE], loop_key[ZIST_NODE_KEY_SIZE], agent_key[ZIST_NODE_KEY_SIZE],
         gate_key[ZIST_NODE_KEY_SIZE];
    strcpy(chat_key, chat->key);
    strcpy(loop_key, loop->key);
    strcpy(agent_key, agent->key);
    strcpy(gate_key, gate->key);

    CHECK(zist_node_type(ZIST_NODE_DECISION)->output_count == 2);
    CHECK(zist_node_type(ZIST_NODE_LOOP)->input_count == 2);
    CHECK(zist_workflow_find(&workflow, loop_key)->loop.max_iterations == 3);
    CHECK(zist_workflow_find(&workflow, agent_key)->agent.share_history);
    CHECK(zist_workflow_find(&workflow, agent_key)->agent.use_memory);

    CHECK(zist_workflow_rewire(&workflow, chat_key, 0, loop_key, ZIST_LOOP_START, NULL, 0));
    CHECK(zist_workflow_rewire(&workflow, loop_key, 0, agent_key, ZIST_AGENT_PROMPT, NULL, 0));
    CHECK(zist_workflow_rewire(&workflow, agent_key, 0, gate_key, ZIST_DECISION_VALUE, NULL, 0));
    CHECK(!zist_workflow_can_link(&workflow, gate_key, ZIST_DECISION_FAIL, agent_key, ZIST_AGENT_INSTRUCTIONS));
    CHECK(!zist_workflow_can_link(&workflow, gate_key, 2, loop_key, ZIST_LOOP_FEEDBACK));
    CHECK(!zist_workflow_can_link(&workflow, agent_key, 1, gate_key, ZIST_DECISION_VALUE));
    CHECK(zist_workflow_can_link(&workflow, gate_key, ZIST_DECISION_FAIL, loop_key, ZIST_LOOP_FEEDBACK));
    CHECK(zist_workflow_rewire(&workflow, gate_key, ZIST_DECISION_FAIL, loop_key, ZIST_LOOP_FEEDBACK, NULL, 0));
    const Zist_WorkflowLink *feedback = zist_workflow_input(&workflow, loop_key, ZIST_LOOP_FEEDBACK);
    CHECK(feedback && feedback->output == ZIST_DECISION_FAIL && zist_workflow_is_feedback(&workflow, feedback));
    CHECK(!zist_workflow_is_feedback(&workflow, zist_workflow_input(&workflow, agent_key, ZIST_AGENT_PROMPT)));

    Zist_WorkflowNode *decision = zist_workflow_find(&workflow, gate_key);
    decision->decision.mode = ZIST_DECISION_STARTS_WITH;
    decision->decision.case_sensitive = true;
    snprintf(decision->decision.pattern, sizeof(decision->decision.pattern), "VERDICT: \"OK\"");
    zist_workflow_find(&workflow, loop_key)->loop.max_iterations = 7;
    Zist_WorkflowNode *worker = zist_workflow_find(&workflow, agent_key);
    worker->agent.fallback = true;
    worker->agent.share_history = false;
    worker->agent.use_memory = false;

    char *json = zist_workflow_serialize(&workflow);
    CHECK(json && zist_workflow_parse(&loaded, json));
    free(json);
    const Zist_WorkflowNode *parsed_gate = zist_workflow_find(&loaded, gate_key);
    const Zist_WorkflowNode *parsed_loop = zist_workflow_find(&loaded, loop_key);
    const Zist_WorkflowNode *parsed_agent = zist_workflow_find(&loaded, agent_key);
    CHECK(parsed_gate && parsed_gate->decision.mode == ZIST_DECISION_STARTS_WITH && parsed_gate->decision.case_sensitive &&
          !strcmp(parsed_gate->decision.pattern, "VERDICT: \"OK\""));
    CHECK(parsed_loop && parsed_loop->loop.max_iterations == 7);
    CHECK(parsed_agent && parsed_agent->agent.fallback && !parsed_agent->agent.share_history &&
          !parsed_agent->agent.use_memory);
    const Zist_WorkflowLink *parsed_feedback = zist_workflow_input(&loaded, loop_key, ZIST_LOOP_FEEDBACK);
    CHECK(parsed_feedback && parsed_feedback->output == ZIST_DECISION_FAIL && !strcmp(parsed_feedback->from, gate_key));
    CHECK(loaded.links.count == workflow.links.count);

    size_t kept = loaded.nodes.count;
    CHECK(!zist_workflow_parse(&loaded, "not json") && loaded.nodes.count == kept);
    zist_workflow_destroy(&workflow);
    zist_workflow_destroy(&loaded);
}

/** The Implementation preset sends a failed verdict back through its revision loop. */
static void test_preset(void)
{
    Zist_Workflow workflow;
    zist_workflow_init(&workflow);
    CHECK(zist_implementation_workflow(&workflow));
    Zist_WorkflowNode *loop = first_of(&workflow, ZIST_NODE_LOOP);
    Zist_WorkflowNode *gate = first_of(&workflow, ZIST_NODE_DECISION);
    CHECK(loop && gate);
    if (loop && gate) {
        const Zist_WorkflowLink *feedback = zist_workflow_input(&workflow, loop->key, ZIST_LOOP_FEEDBACK);
        CHECK(feedback && !strcmp(feedback->from, gate->key) && feedback->output == ZIST_DECISION_FAIL);
        CHECK(zist_workflow_input(&workflow, loop->key, ZIST_LOOP_START));
        CHECK(zist_workflow_input(&workflow, gate->key, ZIST_DECISION_VALUE));
        CHECK(links_from(&workflow, gate->key, ZIST_DECISION_PASS) == 1);
        CHECK(gate->decision.mode == ZIST_DECISION_STARTS_WITH && gate->decision.pattern[0]);
    }
    zist_workflow_destroy(&workflow);
}

/** Collect scanned facts into a fixed list. */
static void collect(const char *fact, void *context)
{
    char (*facts)[64] = context;
    for (int i = 0; i < 4; ++i) {
        if (!facts[i][0]) {
            snprintf(facts[i], sizeof(facts[i]), "%s", fact);
            return;
        }
    }
}

/** Count change notifications. */
static void count_changes(Zist_MemoryEventType type, void *context)
{
    (void)type;
    ++*(int *)context;
}

/** Facts are deduplicated, persisted per project, edited, and scanned out of replies. */
static void test_memory(const char *home)
{
    Zist_Memory *memory = zist_memory_open(home, "/projects/alpha");
    CHECK(memory);
    if (!memory) return;
    int changes = 0;
    size_t count = 99;
    CHECK(zist_memory_observe(memory, count_changes, &changes));
    CHECK(zist_memory_entries(memory, &count) == NULL || count == 0);
    CHECK(!zist_memory_compose(memory));
    uint64_t revision = zist_memory_revision(memory);
    CHECK(zist_memory_add(memory, "  Build with cmake --build build  ", "Planner"));
    CHECK(zist_memory_add(memory, "build WITH cmake --build build", NULL));
    CHECK(zist_memory_add(memory, "Tests live in tests/", "You"));
    CHECK(!zist_memory_add(memory, "   ", NULL));
    const Zist_MemoryEntry *entries = zist_memory_entries(memory, &count);
    CHECK(count == 2 && entries && !strcmp(entries[0].text, "Build with cmake --build build"));
    CHECK(changes == 2 && zist_memory_revision(memory) != revision);
    char *composed = zist_memory_compose(memory);
    CHECK(composed && strstr(composed, "- Build with cmake --build build\n") && strstr(composed, "- Tests live in tests/"));
    free(composed);
    char second[ZIST_MEMORY_ID_SIZE];
    snprintf(second, sizeof(second), "%s", entries[1].id);
    zist_memory_destroy(memory);

    Zist_Memory *other = zist_memory_open(home, "/projects/beta");
    CHECK(other);
    if (other) {
        zist_memory_entries(other, &count);
        CHECK(count == 0);
    }
    zist_memory_destroy(other);

    memory = zist_memory_open(home, "/projects/alpha");
    entries = memory ? zist_memory_entries(memory, &count) : NULL;
    CHECK(entries && count == 2 && entries[0].source && !strcmp(entries[0].source, "Planner"));
    CHECK(memory && zist_memory_update(memory, second, "Tests live in tests/ and run with ctest"));
    entries = memory ? zist_memory_entries(memory, &count) : NULL;
    CHECK(entries && count == 2 && !strcmp(entries[1].text, "Tests live in tests/ and run with ctest"));
    CHECK(memory && zist_memory_update(memory, second, ""));
    entries = memory ? zist_memory_entries(memory, &count) : NULL;
    CHECK(count == 1);
    CHECK(memory && !zist_memory_update(memory, "missing", "text"));
    CHECK(memory && zist_memory_clear(memory));
    entries = memory ? zist_memory_entries(memory, &count) : NULL;
    CHECK(count == 0);
    zist_memory_destroy(memory);

    char facts[4][64] = {{0}};
    size_t found = zist_memory_scan("Done.\n<remember> Use uv_fs for temp dirs </remember> and "
                                    "<remember></remember><remember>Never commit</remember><remember>unclosed",
                                    collect, facts);
    CHECK(found == 2 && !strcmp(facts[0], "Use uv_fs for temp dirs") && !strcmp(facts[1], "Never commit") && !facts[2][0]);
    CHECK(zist_memory_scan(NULL, collect, facts) == 0);
}

int main(void)
{
    uv_fs_t request;
    if (uv_fs_mkdtemp(NULL, &request, "/tmp/zist-memory-XXXXXX", NULL) < 0) {
        fprintf(stderr, "FAIL: could not create a temporary folder\n");
        return 1;
    }
    char home[1024];
    snprintf(home, sizeof(home), "%s", request.path);
    uv_fs_req_cleanup(&request);

    test_workflow();
    test_preset();
    test_memory(home);

    char command[1100];
    snprintf(command, sizeof(command), "rm -rf '%s'", home);
    if (system(command) != 0) fprintf(stderr, "warning: could not remove %s\n", home);
    if (failures) fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
