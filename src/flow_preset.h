#pragma once

#include "workflow.h"

/** A file the preset writes into a new flow's folder, such as "skills/planning.md". */
typedef struct {
    const char *path, *content;
} Zist_FlowFile;

/** The Implementation flow's instruction and skill documents. */
extern const Zist_FlowFile zist_implementation_files[];
extern const size_t zist_implementation_file_count;

/**
 * Replace the workflow with the Implementation pipeline: Chat, then Planner (Codex, read-only), Implementer (Claude,
 * edits), Verifier (Codex, builds and tests with approval), and Publisher (Claude, commits and pushes only after an
 * APPROVED verdict). A Decision on the verdict sends CHANGES NEEDED back through a Loop to the Implementer, up to three
 * rounds. Each agent has an instruction document and skills from the files above.
 */
bool zist_implementation_workflow(Zist_Workflow *workflow);
