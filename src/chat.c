#include "chat.h"
#include "agent_discovery.h"
#include "copy_button.h"
#include "flow.h"
#include "image_cache.h"
#include "markdown.h"
#include "settings.h"
#include "theme.h"

#include <ca_components.h>
#include <ca_file_browser.h>
#include <ca_icons.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

const char zist_chat_css[] =
    ".zist-chat { width: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px;"
        " overflow: hidden; background: var(--zist-bg); }"
    ".zist-chat-log { width: 100%; flex-grow: 1; flex-basis: 1px; min-height: 0px; padding: 24px 20px 16px 20px; align-items: center; overflow-y: auto; overflow-x: hidden; user-select: text; }"
    ".zist-chat-column { width: 100%; max-width: 760px; gap: 24px; flex-shrink: 0; }"
    ".zist-chat-turn { width: 100%; gap: 16px; }"
    ".zist-chat-flow-mark { width: 100%; gap: 8px; align-items: center; color: var(--zist-muted); font-size: 11px; }"
    ".zist-chat-flow-line { height: 1px; flex-grow: 1; background: var(--zist-line); }"
    ".zist-chat-user-row { width: 100%; padding-left: 72px; gap: 4px; align-items: start; justify-content: flex-end; }"
    ".zist-chat-user { min-width: 0px; flex-shrink: 1; padding: 8px 12px; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); border-right-width: 3px; border-right-color: var(--zist-select-ink); background: var(--zist-selected); }"
    ".zist-chat-user-text { min-width: 0px; flex-shrink: 1; color: var(--zist-text); font-size: 14px; }"
    ".zist-chat-block { width: 100%; gap: 8px; }"
    ".zist-chat-head { width: 100%; height: 22px; gap: 8px; align-items: center; }"
    ".zist-chat-avatar { width: 20px; height: 20px; flex-shrink: 0; justify-content: center; align-items: center; border-radius: 2px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-claude-soft); }"
    ".zist-chat-avatar.codex { background: var(--zist-codex-soft); }"
    ".zist-chat-avatar.cursor { background: var(--zist-cursor-soft); }"
    ".zist-chat-avatar-icon { color: var(--zist-claude); font-size: 12px; }"
    ".zist-chat-avatar-icon.codex { color: var(--zist-codex); }"
    ".zist-chat-avatar-icon.cursor { color: var(--zist-cursor); }"
    ".zist-chat-title { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 12px; font-weight: bold; }"
    ".zist-chat-provider { flex-shrink: 0; color: var(--zist-muted); font-size: 10px; letter-spacing: 1px; }"
    ".zist-chat-state { flex-shrink: 0; padding: 0px 5px; border-radius: 2px; border-width: 1px; border-color: var(--zist-accent); font-size: 10px; background: var(--zist-accent-soft); color: var(--zist-accent); }"
    ".zist-chat-state.failed { border-color: var(--zist-danger); background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-chat-usage { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; padding-left: 8px; color: var(--zist-muted); font-size: 10px; text-align: right; }"
    ".zist-chat-body { width: 100%; padding-left: 28px; gap: 8px; }"
    ".zist-chat-muted { color: var(--zist-muted); font-size: 13px; }"
    ".zist-chat-activity { width: 100%; padding: 4px 10px; gap: 8px; align-items: start; border-width: 1px; border-color: var(--zist-accent); border-left-width: 3px; background: var(--zist-accent-soft); }"
    ".zist-chat-activity-icon { flex-shrink: 0; color: var(--zist-accent); font-size: 12px; }"
    ".zist-chat-activity-text { flex-grow: 1; min-width: 0px; flex-shrink: 1; color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-seg { width: 100%; }"
    ".zist-chat-think { width: 100%; gap: 4px; }"
    ".zist-chat-think-head { height: 22px; padding: 0px 6px 0px 0px; gap: 6px; align-items: center; justify-content: start; border-width: 0px; border-radius: 2px; background: transparent; color: var(--zist-muted); }"
    ".zist-chat-think-head:hover { color: var(--zist-dim); }"
    ".zist-chat-think-icon { flex-shrink: 0; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-think-label { flex-shrink: 0; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-think-label.live { color: var(--zist-accent); }"
    ".zist-chat-think-body { width: 100%; padding: 2px 0px 2px 12px; border-width: 0px; border-left-width: 2px; border-left-color: var(--zist-line); }"
    ".zist-chat-think-text { width: 100%; color: var(--zist-muted); font-size: 13px; font-style: italic; }"
    ".zist-chat-tool { width: 100%; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-raised); }"
    ".zist-chat-tool-head { width: 100%; height: 26px; padding: 0px 8px; gap: 8px; align-items: center; justify-content: start; border-width: 0px; border-radius: 0px; background: var(--zist-title); transition: background-color 100ms ease; }"
    ".zist-chat-tool-head:hover { background: var(--zist-title-hover); }"
    ".zist-chat-tool-icon { width: 14px; flex-shrink: 0; color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-tool-name { flex-shrink: 0; color: var(--zist-text); font-size: 12px; font-weight: bold; }"
    ".zist-chat-tool-detail { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-tool-status { flex-shrink: 0; color: var(--zist-accent); font-size: 12px; }"
    ".zist-chat-tool-status.running { color: var(--zist-warn); }"
    ".zist-chat-tool-status.failed { color: var(--zist-danger); }"
    ".zist-chat-tool-more { width: 100%; padding: 6px 10px 8px 10px; gap: 6px; border-width: 0px; border-top-width: 1px; border-top-color: var(--zist-line); }"
    ".zist-chat-tool-caption { width: 100%; height: 20px; align-items: center; }"
    ".zist-chat-tool-label { flex-grow: 1; color: var(--zist-muted); font-size: 10px; letter-spacing: 1px; }"
    ".zist-chat-tool-code { width: 100%; padding: 6px 8px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field); color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-decided { width: 100%; height: 22px; gap: 6px; align-items: center; }"
    ".zist-chat-decided-icon { flex-shrink: 0; color: var(--zist-accent); font-size: 12px; }"
    ".zist-chat-decided-icon.denied { color: var(--zist-danger); }"
    ".zist-chat-decided-icon.closed { color: var(--zist-muted); }"
    ".zist-chat-decided-text { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-callout { width: 100%; padding: 6px 10px; gap: 8px; align-items: start; border-width: 1px; border-color: var(--zist-ink); border-left-width: 3px; border-left-color: var(--zist-danger); background: var(--zist-danger-soft); }"
    ".zist-chat-callout-icon { flex-shrink: 0; color: var(--zist-danger); font-size: 13px; }"
    ".zist-chat-callout-text { flex-grow: 1; min-width: 0px; flex-shrink: 1; color: var(--zist-danger); font-size: 12px; }"
    ".zist-chat-callout.warn { border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-chat-callout-icon.warn { color: var(--zist-warn); }"
    ".zist-chat-callout-text.warn { color: var(--zist-dim); }"
    ".zist-chat-state.paused { border-color: var(--zist-warn); background: var(--zist-warn-soft); color: var(--zist-warn); }"
    ".zist-chat-pass { flex-shrink: 0; padding: 0px 5px; border-radius: 2px; font-size: 10px; background: var(--zist-raised); color: var(--zist-muted); }"
    ".zist-chat-event { width: 100%; min-height: 22px; gap: 8px; align-items: start; }"
    ".zist-chat-event-icon { width: 20px; flex-shrink: 0; color: var(--zist-accent); font-size: 12px; }"
    ".zist-chat-event-icon.fail { color: var(--zist-danger); }"
    ".zist-chat-event-icon.loop { color: var(--zist-warn); }"
    ".zist-chat-event-title { flex-shrink: 0; color: var(--zist-text); font-size: 12px; font-weight: bold; }"
    ".zist-chat-event-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-ask { width: 100%; padding: 10px 12px; gap: 8px; border-width: 1px; border-color: var(--zist-ink); border-left-width: 3px; border-left-color: var(--zist-accent); background: var(--zist-accent-soft); }"
    ".zist-chat-ask-title { color: var(--zist-accent); font-size: 12px; font-weight: bold; }"
    ".zist-chat-runbar { width: 100%; max-width: 760px; margin-bottom: 6px; padding: 8px 10px; gap: 8px; align-items: center; flex-wrap: wrap; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); border-left-width: 2px; border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-chat-runbar-icon { flex-shrink: 0; color: var(--zist-warn); font-size: 13px; }"
    ".zist-chat-runbar-text { flex-grow: 1; flex-basis: 220px; min-width: 0px; flex-shrink: 1; color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-notice { width: 100%; gap: 8px; align-items: start; }"
    ".zist-chat-notice-icon { width: 20px; flex-shrink: 0; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-notice-text { flex-grow: 1; min-width: 0px; flex-shrink: 1; color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-approval { width: 100%; padding: 10px 12px; gap: 8px; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); border-left-width: 3px; border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-chat-approval-title { color: var(--zist-warn); font-size: 12px; font-weight: bold; }"
    ".zist-chat-approval-detail { width: 100%; padding: 6px 10px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field); color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-row { gap: 6px; align-items: center; }"
    ".zist-chat-empty { width: 100%; max-width: 760px; padding: 16px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-raised); shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; gap: 10px; flex-shrink: 0; }"
    ".zist-chat-mark { width: 34px; height: 34px; margin-bottom: 4px; justify-content: center; align-items: center; border-radius: 2px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-accent-soft); }"
    ".zist-chat-mark-icon { color: var(--zist-accent); font-size: 17px; }"
    ".zist-chat-empty-title { color: var(--zist-text); font-size: 18px; font-weight: bold; }"
    ".zist-chat-empty-text { color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-pipeline { width: 100%; padding: 8px 10px; gap: 8px; align-items: center; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field); }"
    ".zist-chat-pipeline-label { flex-shrink: 0; color: var(--zist-muted); font-size: 10px; letter-spacing: 1px; }"
    ".zist-chat-pipeline-flow { min-width: 0px; flex-shrink: 1; max-width: 280px; white-space: nowrap;"
        " text-overflow: ellipsis; color: var(--zist-accent); font-size: 12px; font-weight: bold; }"
    ".zist-chat-pipeline-agents { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap;"
        " text-overflow: ellipsis; color: var(--zist-dim); font-size: 12px; }"
    ".zist-chat-hints { width: 100%; padding-top: 2px; gap: 16px; flex-wrap: wrap; align-items: center; }"
    ".zist-chat-hint { gap: 6px; align-items: center; }"
    ".zist-kbd { padding: 1px 5px; border-radius: 2px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-surface); color: var(--zist-dim); font-size: 10px; shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; }"
    ".zist-chat-hint-text { color: var(--zist-muted); font-size: 10px; }"
    ".zist-chat-composer { width: 100%; flex-shrink: 0; padding: 4px 20px 14px 20px; align-items: center; }"
    ".zist-chat-box { width: 100%; max-width: 760px; padding: 10px 8px 8px 12px; gap: 6px; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; background: var(--zist-surface); }"
    ".zist-chat-input { width: 100%; height: 52px; padding: 6px 8px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); border-radius: 0px; background: var(--zist-field); color: var(--zist-text); font-size: 13px; }"
    ".zist-chat-bar { width: 100%; gap: 4px; align-items: center; }"
    ".zist-chat-chip { height: 22px; max-width: 280px; min-width: 0px; padding: 0px 7px; gap: 6px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; border-width: 1px; border-color: var(--zist-ink); border-radius: 2px; background: var(--zist-accent-soft); color: var(--zist-accent); font-size: 11px; transition: background-color 120ms ease; }"
    ".zist-chat-chip:hover { background: var(--zist-accent-hover); }"
    ".zist-chat-flow { flex-grow: 1; flex-basis: 1px; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; padding: 0px 6px; color: var(--zist-muted); font-size: 10px; letter-spacing: 1px; }"
    ".zist-chat-flow.error { color: var(--zist-warn); }"
    ".zist-chat-tray { width: 100%; gap: 6px; flex-wrap: wrap; }"
    ".zist-chat-card { height: 40px; max-width: 240px; min-width: 0px; padding: 0px 4px 0px 0px; gap: 8px; align-items: center; flex-shrink: 1; overflow: hidden; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-raised); }"
    ".zist-chat-thumb { width: 38px; height: 38px; flex-shrink: 0; padding: 0px; justify-content: center; align-items: center; overflow: hidden; border-width: 0px; border-radius: 0px; background: var(--zist-bg); }"
    ".zist-chat-thumb-icon { color: var(--zist-dim); font-size: 16px; }"
    ".zist-chat-card-text { min-width: 0px; flex-shrink: 1; gap: 1px; }"
    ".zist-chat-card-name { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 11px; }"
    ".zist-chat-card-size { color: var(--zist-muted); font-size: 10px; }"
    ".zist-chat-card-remove { width: 20px; height: 20px; flex-shrink: 0; padding: 0px; justify-content: center; align-items: center; border-width: 0px; border-radius: 2px; background: transparent; color: var(--zist-muted); font-size: 11px; }"
    ".zist-chat-card-remove:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".zist-chat-media { width: 100%; padding-left: 72px; gap: 6px; flex-wrap: wrap; justify-content: flex-end; }"
    ".zist-chat-photo { flex-shrink: 0; padding: 0px; justify-content: center; align-items: center; overflow: hidden; border-radius: 3px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-surface); }"
    ".zist-chat-photo:hover { border-color: var(--zist-accent); }"
    ".zist-chat-photo-wait { color: var(--zist-muted); font-size: 18px; }"
    ".zist-chat-file { height: 28px; max-width: 280px; min-width: 0px; padding: 0px 10px; gap: 6px; align-items: center; flex-shrink: 1; border-radius: 3px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-raised); }"
    ".zist-chat-file-icon { flex-shrink: 0; color: var(--zist-dim); font-size: 13px; }"
    ".zist-chat-file-name { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 12px; }"
    ".zist-chat-file-size { flex-shrink: 0; color: var(--zist-muted); font-size: 10px; }"
    ".zist-chat-viewer { z-index: 20; background: var(--zist-surface); }"
    ".zist-chat-viewer-bar { width: 100%; height: 36px; flex-shrink: 0; padding: 0px 6px 0px 16px; gap: 10px; align-items: center; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink); }"
    ".zist-chat-viewer-name { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 12px; font-weight: bold; }"
    ".zist-chat-viewer-meta { flex-grow: 1; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".zist-chat-viewer-stage { width: 100%; flex-grow: 1; flex-basis: 0px; min-height: 0px; padding: 0px; justify-content: center; align-items: center; border-width: 0px; border-radius: 0px; background: var(--zist-bg); }"
    ".zist-chat-viewer-note { color: var(--zist-muted); font-size: 12px; }"
    ".zist-chat-empty, .zist-chat-flow-mark, .zist-chat-provider, .zist-chat-state, .zist-chat-pass, .zist-chat-usage,"
        " .zist-chat-tool-caption, .zist-chat-media { user-select: none; }"
    ".zist-chat-input:focus { border-color: var(--zist-select-ink); }"
    ".zist-chat-think-head:focus, .zist-chat-tool-head:focus, .zist-chat-chip:focus, .zist-chat-thumb:focus,"
        " .zist-chat-card-remove:focus, .zist-chat-photo:focus, .zist-chat-viewer-stage:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: -2px; }"
    ".zist-chat-think-head:active, .zist-chat-tool-head:active, .zist-chat-chip:active,"
        " .zist-chat-thumb:active, .zist-chat-card-remove:active, .zist-chat-photo:active { background: var(--zist-pressed); }"
    ".zist-chat-thumb:hover { background: var(--zist-selected); }";

#define CHAT_LOG_ID "zist-chat-log"
enum {
    APPROVAL_DETAIL_LIMIT = 600, FLOW_SUMMARY_LIMIT = 512, TOOL_INPUT_LIMIT = 1500, TOOL_OUTPUT_LIMIT = 4000,
    DECISION_VALUE_LIMIT = 2000, NOTE_LIMIT = 1000,
    PHOTO_WIDTH = 240, PHOTO_HEIGHT = 180, THUMB_SIZE = 38, VIEWER_BAR = 36, VIEWER_MARGIN = 24,
};

typedef enum { ITEM_AGENT, ITEM_NOTICE, ITEM_DECISION, ITEM_LOOP, ITEM_MEMORY } ItemKind;
typedef enum { SEGMENT_TEXT, SEGMENT_THINKING, SEGMENT_TOOL, SEGMENT_APPROVAL } SegmentKind;
typedef enum { APPROVAL_PENDING, APPROVAL_ALLOWED, APPROVAL_DENIED, APPROVAL_CLOSED } ApprovalState;

typedef struct Item Item;

/** One piece of an agent's turn, in the order it happened: reply text, reasoning, a tool call, or an approval. */
typedef struct {
    Item *item;
    SegmentKind kind;
    Ca_Div *div;
    char *text;                  /* Text and thinking content; for a tool, its output. */
    size_t length, capacity;
    Zist_Markdown markdown;      /* Reply text only. */
    uint64_t started, ended;     /* Thinking: when it began and ended, in uv_hrtime nanoseconds. */
    bool open, toggled;          /* Thinking and tool bodies: shown now, and whether the user chose that. */
    char *id, *name, *detail;    /* Tool call and approval request. */
    Zist_StepState state;        /* Tool call: running, done, or failed. */
    ApprovalState approval;
    bool automatic, allow;
} Segment;

/** One agent's output, a notice, a decision, a loop pass, or a remembered fact within a turn. */
struct Item {
    Zist_Chat *chat;
    ItemKind kind;
    char key[ZIST_NODE_KEY_SIZE];
    char *title, *text, *error;  /* Notices, loops, and facts: text. Decisions: the value, then the rule or note. */
    Zist_AgentProvider provider;
    Zist_StepState state;
    Zist_AgentUsage usage;
    int iteration;
    bool asking, pass;           /* Decision: waiting for the user; the branch taken. */
    Ca_TextInput *note;          /* Decision request: the optional note. */
    Ca_DynArray segments;
    Ca_Div *div;
};

/** An attachment shown in the composer tray or the transcript, with its chat for click handlers. */
typedef struct {
    Zist_Chat *chat;
    Zist_Attachment file;
} Media;

typedef struct {
    Zist_Chat *chat;
    char *message;
    char flow[ZIST_FLOW_NAME_LIMIT + 1];  /* The flow the message ran through; empty when unknown. */
    Media *media;
    size_t media_count;
    Ca_DynArray items;
} Turn;

struct Zist_Chat {
    Ca_Window *window;
    Zist_Runner *runner;
    const Zist_Workflow *workflow;
    Zist_ChatCallbacks callbacks;
    const Zist_Settings *settings;
    char *flow_name;
    Ca_Button *flow_chip;
    Ca_Div *page, *log, *column;
    Ca_TextInput *input;
    Ca_Label *flow;
    Ca_Button *send, *reset, *attach, *history;
    Ca_Div *tray, *viewer, *run_bar;
    char *pause_reason;
    char pause_node[ZIST_NODE_KEY_SIZE];
    const char *run_error;
    Ca_DynArray turns;
    Media pending[ZIST_ATTACHMENT_COUNT_LIMIT];
    size_t pending_count;
    Zist_Attachment viewing;
    float viewer_width, viewer_height;
    Zist_ImageCache *images;
    Ca_FileBrowser *browser;
    const char *status;
    bool follow, scroll_frame_registered;
    float previous_scroll_y;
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

/** Copy at most limit bytes of text, ending on a UTF-8 boundary. */
static char *copy_prefix(const char *text, size_t limit)
{
    if (!text) return NULL;
    size_t length = strlen(text);
    if (length > limit) {
        length = limit;
        while (length && ((unsigned char)text[length] & 0xC0) == 0x80) --length;
    }
    char *copy = malloc(length + 4);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    strcpy(copy + length, strlen(text) > length ? "…" : "");
    return copy;
}

/** Release a segment and everything it owns. */
static void free_segment(Segment *segment)
{
    zist_markdown_clear(&segment->markdown);
    free(segment->text);
    free(segment->id);
    free(segment->name);
    free(segment->detail);
    free(segment);
}

/** Release an item and its segments. */
static void free_item(Item *item)
{
    Segment **segments = item->segments.data;
    for (size_t i = 0; i < item->segments.count; ++i) free_segment(segments[i]);
    ca_dyn_array_destroy(&item->segments);
    free(item->title);
    free(item->text);
    free(item->error);
    free(item);
}

/** Release every turn of the transcript. */
static void free_turns(Zist_Chat *chat)
{
    Turn **turns = chat->turns.data;
    for (size_t i = 0; i < chat->turns.count; ++i) {
        Item **items = turns[i]->items.data;
        for (size_t j = 0; j < turns[i]->items.count; ++j) free_item(items[j]);
        ca_dyn_array_destroy(&turns[i]->items);
        for (size_t j = 0; j < turns[i]->media_count; ++j) zist_attachment_release(&turns[i]->media[j].file);
        free(turns[i]->media);
        free(turns[i]->message);
        free(turns[i]);
    }
    ca_dyn_array_clear(&chat->turns);
}

/** Return the newest turn, or NULL. */
static Turn *current_turn(const Zist_Chat *chat)
{
    return chat->turns.count ? ((Turn **)chat->turns.data)[chat->turns.count - 1] : NULL;
}

/** Find the newest turn's item of a kind for a node. */
static Item *find_item(const Zist_Chat *chat, ItemKind kind, const char *key)
{
    Turn *turn = current_turn(chat);
    if (!turn || !key) return NULL;
    Item **items = turn->items.data;
    for (size_t i = turn->items.count; i > 0; --i) {
        if (items[i - 1]->kind == kind && !strcmp(items[i - 1]->key, key)) return items[i - 1];
    }
    return NULL;
}

/**
 * Append an item to the newest turn.
 * @param text Copied into the item; required for every kind but agents.
 */
static Item *add_item(Zist_Chat *chat, ItemKind kind, const Zist_RunEvent *event, const char *text)
{
    Turn *turn = current_turn(chat);
    Item *item = turn ? calloc(1, sizeof(*item)) : NULL;
    if (!item) return NULL;
    *item = (Item){.chat = chat, .kind = kind, .provider = event->provider, .state = ZIST_STEP_RUNNING,
                   .iteration = event->iteration};
    ca_dyn_array_init(&item->segments, sizeof(Segment *));
    snprintf(item->key, sizeof(item->key), "%s", event->node ? event->node : "");
    item->title = copy_text(event->title ? event->title : "Workflow");
    if (kind != ITEM_AGENT) item->text = copy_prefix(text ? text : "", DECISION_VALUE_LIMIT);
    if (!item->title || (kind != ITEM_AGENT && !item->text) || !ca_dyn_array_push(&turn->items, &item)) {
        free_item(item);
        return NULL;
    }
    ca_div_invalidate(chat->log);
    return item;
}

/** Redraw one item, including every segment, without rebuilding the transcript. */
static void refresh_item(Item *item)
{
    if (item->div) ca_div_invalidate(item->div);
}

/** Report whether a segment is reasoning that the settings keep out of the transcript. */
static bool thinking_hidden(const Segment *segment)
{
    return segment->kind == SEGMENT_THINKING && segment->item->chat->settings->thinking == ZIST_THINKING_HIDDEN;
}

/** Redraw one segment alone, which is all a streamed delta changes. */
static void refresh_segment(Segment *segment)
{
    if (thinking_hidden(segment)) return;
    if (segment->div) ca_div_invalidate(segment->div);
    else refresh_item(segment->item);
}

/** Return an item's newest segment, or NULL. */
static Segment *last_segment(const Item *item)
{
    return item->segments.count ? ((Segment **)item->segments.data)[item->segments.count - 1] : NULL;
}

/** Stop the clock of a reasoning segment once something else happens. */
static void end_thinking(Segment *segment)
{
    if (segment->kind != SEGMENT_THINKING || segment->ended) return;
    segment->ended = uv_hrtime();
    refresh_segment(segment);
}

/** Append a segment to an item, closing the reasoning that came before it. The caller redraws once it is filled in. */
static Segment *add_segment(Item *item, SegmentKind kind)
{
    Segment *previous = last_segment(item);
    if (previous) end_thinking(previous);
    Segment *segment = calloc(1, sizeof(*segment));
    if (!segment) return NULL;
    *segment = (Segment){.item = item, .kind = kind, .started = uv_hrtime(), .state = ZIST_STEP_RUNNING,
                         .markdown = {.window = item->chat->window, .open = item->chat->callbacks.open_link, .context = item->chat->callbacks.context}};
    if (!ca_dyn_array_push(&item->segments, &segment)) {
        free(segment);
        return NULL;
    }
    return segment;
}

/** Append streamed text to a segment. */
static bool append_text(Segment *segment, const char *text)
{
    size_t length = strlen(text);
    if (segment->length + length + 1 > segment->capacity) {
        size_t capacity = segment->capacity ? segment->capacity : 512;
        while (capacity < segment->length + length + 1) capacity *= 2;
        char *data = realloc(segment->text, capacity);
        if (!data) return false;
        segment->text = data;
        segment->capacity = capacity;
    }
    memcpy(segment->text + segment->length, text, length + 1);
    segment->length += length;
    return true;
}

/** Add reply or reasoning text to the item's newest segment of that kind, or start a new one. */
static void stream_text(Item *item, SegmentKind kind, const char *text)
{
    Segment *segment = last_segment(item);
    if (!segment || segment->kind != kind) {
        text += strspn(text, " \t\r\n");
        if (!*text) return;
        segment = add_segment(item, kind);
    } else if (!segment->length) {
        text += strspn(text, " \t\r\n");
    }
    if (segment && append_text(segment, text)) refresh_segment(segment);
}

/** Find a tool call by its ID, newest first. */
static Segment *find_tool(const Item *item, const char *id)
{
    Segment **segments = item->segments.data;
    for (size_t i = item->segments.count; id && i > 0; --i) {
        if (segments[i - 1]->kind == SEGMENT_TOOL && segments[i - 1]->id && !strcmp(segments[i - 1]->id, id)) return segments[i - 1];
    }
    return NULL;
}

/** Show Send or Stop, enable New chat when idle, and show the paused run's controls. */
static void update_composer(Zist_Chat *chat)
{
    bool busy = zist_runner_busy(chat->runner);
    ca_set_text(chat->send, busy ? CA_ICON_NF_COD_DEBUG_PAUSE "  Stop" : CA_ICON_NF_COD_SEND "  Send");
    ca_set_style(chat->send, busy ? "zist-button danger" : "zist-button primary");
    zist_button_set_enabled(chat->reset, "zist-button icon", !busy && chat->turns.count);
    bool resumable = !busy && zist_runner_can_resume(chat->runner);
    if (!resumable) chat->run_error = NULL;
    ca_set_hidden(chat->run_bar, !resumable);
    ca_div_invalidate(chat->run_bar);
}

/** Forget why the last run paused. */
static void clear_pause(Zist_Chat *chat)
{
    free(chat->pause_reason);
    chat->pause_reason = NULL;
    chat->pause_node[0] = '\0';
}

/** Answer an approval request from its inline buttons. */
static void approval_clicked(Segment *segment, bool allow)
{
    Item *item = segment->item;
    if (segment->approval != APPROVAL_PENDING) return;
    if (zist_runner_approve(item->chat->runner, item->key, segment->id, allow)) {
        segment->approval = allow ? APPROVAL_ALLOWED : APPROVAL_DENIED;
    } else {
        free(item->error);
        item->error = copy_text("The approval could not be delivered.");
        refresh_item(item);
        return;
    }
    refresh_segment(segment);
}

/** Allow a pending request. */
static void allow_clicked(Ca_Button *button, void *context)
{
    (void)button;
    approval_clicked(context, true);
}

/** Deny a pending request. */
static void deny_clicked(Ca_Button *button, void *context)
{
    (void)button;
    approval_clicked(context, false);
}

/** Format token usage for an item header. */
static void format_usage(const Zist_AgentUsage *usage, char *out, size_t size)
{
    out[0] = '\0';
    if (!usage->input && !usage->output) return;
    char input[32], output[32];
    snprintf(input, sizeof(input), usage->input >= 1000 ? "%.1fk" : "%.0f",
             usage->input >= 1000 ? (double)usage->input / 1000.0 : (double)usage->input);
    snprintf(output, sizeof(output), usage->output >= 1000 ? "%.1fk" : "%.0f",
             usage->output >= 1000 ? (double)usage->output / 1000.0 : (double)usage->output);
    int length = snprintf(out, size, "%s in · %s out", input, output);
    if (usage->has_cost && length > 0 && (size_t)length < size)
        snprintf(out + length, size - (size_t)length, " · $%.3f", usage->estimated_cost_usd);
}

/** Report whether a reasoning block is still being written. */
static bool thinking_live(const Segment *segment)
{
    return segment->kind == SEGMENT_THINKING && !segment->ended && segment->item->state == ZIST_STEP_RUNNING;
}

/** Report whether a reasoning or tool body is showing: the user's choice, else the setting's default. */
static bool segment_open(const Segment *segment)
{
    if (segment->toggled) return segment->open;
    const Zist_Settings *settings = segment->item->chat->settings;
    if (segment->kind == SEGMENT_THINKING) return settings->thinking == ZIST_THINKING_EXPANDED || thinking_live(segment);
    return settings->tools_expanded;
}

/** Show or hide a reasoning or tool body from its header. */
static void segment_toggled(Ca_Button *button, void *context)
{
    (void)button;
    Segment *segment = context;
    segment->open = !segment_open(segment);
    segment->toggled = true;
    refresh_segment(segment);
}

/** Draw a reasoning block: a header that folds the text, which streams in while the model is thinking. */
static void draw_thinking(Segment *segment)
{
    if (segment->item->chat->settings->thinking == ZIST_THINKING_HIDDEN) return;
    bool live = thinking_live(segment), open = segment_open(segment);
    char label[48] = "Thinking…";
    if (!live) {
        unsigned long long seconds = segment->ended > segment->started ? (segment->ended - segment->started) / 1000000000ULL : 0;
        if (seconds >= 60) snprintf(label, sizeof(label), "Thought for %llum %llus", seconds / 60, seconds % 60);
        else if (seconds) snprintf(label, sizeof(label), "Thought for %llus", seconds);
        else snprintf(label, sizeof(label), "Thought");
    }
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-think"});
    ca_btn_begin(&(Ca_BtnDesc){.style = "zist-chat-think-head", .on_click = segment_toggled, .click_data = segment});
    ca_text(&(Ca_TextDesc){.text = open ? CA_ICON_NF_COD_CHEVRON_DOWN : CA_ICON_NF_COD_CHEVRON_RIGHT,
                           .style = "zist-chat-think-icon"});
    ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_LIGHTBULB, .style = "zist-chat-think-icon"});
    ca_text(&(Ca_TextDesc){.text = label, .style = live ? "zist-chat-think-label live" : "zist-chat-think-label"});
    ca_btn_end();
    if (open && segment->length) {
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-think-body"});
        ca_text(&(Ca_TextDesc){.text = segment->text, .wrap = true, .style = "zist-chat-think-text"});
        ca_div_end();
    }
    ca_div_end();
}

/** Pick the icon that says what kind of tool ran. */
static const char *tool_icon(const char *name)
{
    static const struct { const char *name, *icon; } icons[] = {
        {"Bash", CA_ICON_NF_COD_TERMINAL}, {"Command", CA_ICON_NF_COD_TERMINAL},
        {"Read", CA_ICON_NF_COD_FILE}, {"View image", CA_ICON_NF_COD_FILE_MEDIA},
        {"Edit", CA_ICON_NF_COD_EDIT}, {"Write", CA_ICON_NF_COD_EDIT}, {"MultiEdit", CA_ICON_NF_COD_EDIT},
        {"NotebookEdit", CA_ICON_NF_COD_EDIT}, {"Edit files", CA_ICON_NF_COD_EDIT}, {"Delete", CA_ICON_NF_COD_TRASH},
        {"Grep", CA_ICON_NF_COD_SEARCH}, {"Glob", CA_ICON_NF_COD_SEARCH}, {"LS", CA_ICON_NF_COD_SEARCH}, {"Search", CA_ICON_NF_COD_SEARCH},
        {"WebSearch", CA_ICON_NF_COD_SEARCH}, {"Web search", CA_ICON_NF_COD_SEARCH},
        {"WebFetch", CA_ICON_NF_COD_GLOBE}, {"Task", CA_ICON_NF_COD_SPARKLE}, {"Agent", CA_ICON_NF_COD_SPARKLE},
        {"TodoWrite", CA_ICON_NF_COD_CHECKLIST},
    };
    for (size_t i = 0; name && i < sizeof(icons) / sizeof(icons[0]); ++i) {
        if (!strcmp(name, icons[i].name)) return icons[i].icon;
    }
    return CA_ICON_NF_COD_TOOLS;
}

/** Copy text onto one line for a header, turning line breaks into spaces and cutting it at limit bytes. */
static void one_line(const char *text, char *out, size_t size, size_t limit)
{
    size_t length = 0;
    for (; text && *text && length + 4 < size && length < limit; ++text) {
        out[length++] = *text == '\n' || *text == '\r' || *text == '\t' ? ' ' : *text;
    }
    out[length] = '\0';
    if (text && *text && length + 4 < size) strcpy(out + length, "…");
}

/** Copy a tool call's whole input from its button. */
static void copy_tool_input(Ca_Button *button, void *context)
{
    Segment *segment = context;
    zist_copy_text(segment->item->chat->window, button, segment->detail);
}

/** Copy a segment's whole text, which for a tool call is its output. */
static void copy_segment(Ca_Button *button, void *context)
{
    Segment *segment = context;
    zist_copy_text(segment->item->chat->window, button, segment->text);
}

/** Draw the caption over a tool call's input or output, with a button that copies it. */
static void draw_tool_caption(Segment *segment, const char *label, const char *tooltip, Ca_ClickFn copy)
{
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-tool-caption"});
    ca_text(&(Ca_TextDesc){.text = label, .style = "zist-chat-tool-label"});
    zist_copy_button(tooltip, copy, segment);
    ca_div_end();
}

/** Draw a tool call: a one-line header with its input and outcome, and its full input and output when opened. */
static void draw_tool(Segment *segment)
{
    bool open = segment_open(segment);
    bool running = segment->state == ZIST_STEP_RUNNING && segment->item->state == ZIST_STEP_RUNNING;
    bool failed = segment->state == ZIST_STEP_FAILED;
    char line[320];
    one_line(segment->detail, line, sizeof(line), 240);
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-tool"});
    ca_btn_begin(&(Ca_BtnDesc){.style = "zist-chat-tool-head", .on_click = segment_toggled, .click_data = segment});
    ca_text(&(Ca_TextDesc){.text = tool_icon(segment->name), .style = "zist-chat-tool-icon"});
    ca_text(&(Ca_TextDesc){.text = segment->name ? segment->name : "Tool", .style = "zist-chat-tool-name"});
    ca_text(&(Ca_TextDesc){.text = line, .style = "zist-chat-tool-detail"});
    ca_text(&(Ca_TextDesc){.text = running ? CA_ICON_NF_COD_LOADING : failed ? CA_ICON_NF_COD_ERROR : CA_ICON_NF_COD_CHECK,
                           .style = running ? "zist-chat-tool-status running" : failed ? "zist-chat-tool-status failed" :
                                    "zist-chat-tool-status"});
    ca_btn_end();
    if (open && (segment->detail || segment->length)) {
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-tool-more"});
        if (segment->detail) {
            char *input = copy_prefix(segment->detail, TOOL_INPUT_LIMIT);
            draw_tool_caption(segment, "INPUT", "Copy input", copy_tool_input);
            ca_text(&(Ca_TextDesc){.text = input ? input : "", .wrap = true, .style = "zist-chat-tool-code"});
            free(input);
        }
        if (segment->length) {
            char *output = copy_prefix(segment->text, TOOL_OUTPUT_LIMIT);
            draw_tool_caption(segment, failed ? "ERROR" : "OUTPUT", failed ? "Copy error" : "Copy output", copy_segment);
            ca_text(&(Ca_TextDesc){.text = output ? output : "", .wrap = true, .style = "zist-chat-tool-code"});
            free(output);
        }
        ca_div_end();
    }
    ca_div_end();
}

/** Draw a permission request: Allow and Deny while it waits, and a one-line record once decided. */
static void draw_approval(Segment *segment)
{
    const char *tool = segment->name ? segment->name : "this action";
    bool pending = segment->approval == APPROVAL_PENDING && segment->item->state == ZIST_STEP_RUNNING;
    char title[192];
    if (!pending) {
        const char *icon = CA_ICON_NF_COD_CHECK, *style = "zist-chat-decided-icon";
        if (segment->approval == APPROVAL_ALLOWED) {
            snprintf(title, sizeof(title), segment->automatic ? "Auto-approved %s" : "Allowed %s", tool);
        } else if (segment->approval == APPROVAL_DENIED) {
            snprintf(title, sizeof(title), "Denied %s", tool);
            icon = CA_ICON_NF_COD_CLOSE;
            style = "zist-chat-decided-icon denied";
        } else {
            snprintf(title, sizeof(title), "Request for %s was not answered", tool);
            icon = CA_ICON_NF_COD_CIRCLE_SLASH;
            style = "zist-chat-decided-icon closed";
        }
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-decided"});
        ca_text(&(Ca_TextDesc){.text = icon, .style = style});
        ca_text(&(Ca_TextDesc){.text = title, .style = "zist-chat-decided-text"});
        ca_div_end();
        return;
    }
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-approval"});
    snprintf(title, sizeof(title), "Allow %s?", tool);
    ca_text(&(Ca_TextDesc){.text = title, .wrap = true, .style = "zist-chat-approval-title"});
    if (segment->detail) ca_text(&(Ca_TextDesc){.text = segment->detail, .wrap = true, .style = "zist-chat-approval-detail"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-row"});
    ca_btn_begin(&(Ca_BtnDesc){.text = "Allow", .style = "zist-button primary", .on_click = allow_clicked, .click_data = segment});
    ca_btn_end();
    ca_btn_begin(&(Ca_BtnDesc){.text = "Deny", .style = "zist-button danger", .on_click = deny_clicked, .click_data = segment});
    ca_btn_end();
    ca_div_end();
    ca_div_end();
}

/** Send a waiting decision down one branch with the note typed into its card. */
static void decision_clicked(Item *item, bool pass)
{
    if (!item->asking) return;
    const char *note = item->note ? ca_input_text(item->note) : NULL;
    if (!zist_runner_decide(item->chat->runner, item->key, pass, note)) {
        free(item->error);
        item->error = copy_text("This decision is no longer waiting.");
        item->asking = false;
        refresh_item(item);
    }
}

/** Take the Pass branch of a waiting decision. */
static void pass_clicked(Ca_Button *button, void *context)
{
    (void)button;
    decision_clicked(context, true);
}

/** Take the Fail branch of a waiting decision. */
static void fail_clicked(Ca_Button *button, void *context)
{
    (void)button;
    decision_clicked(context, false);
}

/** Draw a decision: a card with the value, a note, and Pass and Fail while it waits; one line once decided. */
static void draw_decision(Item *item)
{
    item->note = NULL;
    if (item->asking) {
        char title[160];
        snprintf(title, sizeof(title), "%s needs your decision", item->title);
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-ask"});
        ca_text(&(Ca_TextDesc){.text = title, .wrap = true, .style = "zist-chat-ask-title"});
        if (*item->text) ca_text(&(Ca_TextDesc){.text = item->text, .wrap = true, .style = "zist-chat-approval-detail"});
        item->note = ca_input(&(Ca_InputDesc){.placeholder = "Optional note for the next step", .height = 26,
                                              .max_length = NOTE_LIMIT, .style = "zist-input"});
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-row"});
        ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_PASS "  Pass", .style = "zist-button primary",
                                   .on_click = pass_clicked, .click_data = item});
        ca_btn_end();
        ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_REPLY "  Fail", .style = "zist-button",
                                   .on_click = fail_clicked, .click_data = item});
        ca_btn_end();
        ca_div_end();
        ca_div_end();
        return;
    }
    char outcome[160];
    snprintf(outcome, sizeof(outcome), "%s → %s", item->title, item->pass ? "Pass" : "Fail");
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-event"});
    ca_text(&(Ca_TextDesc){.text = item->pass ? CA_ICON_NF_COD_PASS : CA_ICON_NF_COD_REPLY,
                           .style = item->pass ? "zist-chat-event-icon" : "zist-chat-event-icon fail"});
    ca_text(&(Ca_TextDesc){.text = outcome, .style = "zist-chat-event-title"});
    ca_text(&(Ca_TextDesc){.text = item->error ? item->error : item->text, .wrap = true, .style = "zist-chat-event-text"});
    ca_div_end();
}

/** Draw a loop pass that started or a fact an agent remembered as one line. */
static void draw_event(const Item *item)
{
    bool loop = item->kind == ITEM_LOOP;
    char title[160];
    if (loop) snprintf(title, sizeof(title), "%s · pass %d", item->title, item->iteration);
    else snprintf(title, sizeof(title), "%s remembered", item->title);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-event"});
    ca_text(&(Ca_TextDesc){.text = loop ? CA_ICON_NF_COD_SYNC : CA_ICON_NF_COD_BOOKMARK,
                           .style = loop ? "zist-chat-event-icon loop" : "zist-chat-event-icon"});
    ca_text(&(Ca_TextDesc){.text = title, .style = "zist-chat-event-title"});
    ca_text(&(Ca_TextDesc){.text = loop ? "The feedback went back round the loop." : item->text, .wrap = true,
                           .style = "zist-chat-event-text"});
    ca_div_end();
}

/** Draw one segment of an agent's turn. */
static void build_segment(Ca_Div *div, void *context)
{
    (void)div;
    Segment *segment = context;
    zist_markdown_clear(&segment->markdown);
    switch (segment->kind) {
    case SEGMENT_TEXT:
        if (segment->length) zist_markdown_draw(&segment->markdown, segment->text);
        break;
    case SEGMENT_THINKING:
        draw_thinking(segment);
        break;
    case SEGMENT_TOOL:
        draw_tool(segment);
        break;
    case SEGMENT_APPROVAL:
        draw_approval(segment);
        break;
    }
}

/** Report whether an agent has replied with any text yet. */
static bool has_reply(const Item *item)
{
    Segment **segments = item->segments.data;
    for (size_t i = 0; i < item->segments.count; ++i) {
        if (segments[i]->kind == SEGMENT_TEXT && segments[i]->length) return true;
    }
    return false;
}

/** Copy an agent's reply as the Markdown it wrote, without its reasoning and tool calls. */
static void copy_reply(Ca_Button *button, void *context)
{
    Item *item = context;
    Segment **segments = item->segments.data;
    size_t size = 1;
    for (size_t i = 0; i < item->segments.count; ++i) {
        if (segments[i]->kind == SEGMENT_TEXT) size += segments[i]->length + 2;
    }
    char *reply = malloc(size);
    if (!reply) return;
    size_t length = 0;
    for (size_t i = 0; i < item->segments.count; ++i) {
        const Segment *segment = segments[i];
        if (segment->kind != SEGMENT_TEXT || !segment->length) continue;
        if (length) {
            memcpy(reply + length, "\n\n", 2);
            length += 2;
        }
        memcpy(reply + length, segment->text, segment->length);
        length += segment->length;
    }
    reply[length] = '\0';
    zist_copy_text(item->chat->window, button, reply);
    free(reply);
}

/** Copy the message that started a turn. */
static void copy_message(Ca_Button *button, void *context)
{
    Turn *turn = context;
    zist_copy_text(turn->chat->window, button, turn->message);
}

/** Draw an agent's header, then its reasoning, tool calls, approvals, and reply in the order they happened. */
static void build_item(Ca_Div *div, void *context)
{
    (void)div;
    Item *item = context;
    switch (item->kind) {
    case ITEM_NOTICE:
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-notice"});
        ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_INFO, .style = "zist-chat-notice-icon"});
        ca_text(&(Ca_TextDesc){.text = item->text, .wrap = true, .style = "zist-chat-notice-text"});
        ca_div_end();
        return;
    case ITEM_DECISION:
        draw_decision(item);
        return;
    case ITEM_LOOP:
    case ITEM_MEMORY:
        draw_event(item);
        return;
    case ITEM_AGENT:
        break;
    }
    bool running = item->state == ZIST_STEP_RUNNING;
    bool failed = item->state == ZIST_STEP_FAILED;
    bool paused = item->state == ZIST_STEP_BLOCKED;
    char avatar[48], icon[48];
    snprintf(avatar, sizeof(avatar), "zist-chat-avatar %s", zist_agent_provider_info(item->provider)->id);
    snprintf(icon, sizeof(icon), "zist-chat-avatar-icon %s", zist_agent_provider_info(item->provider)->id);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-head"});
    ca_div_begin(&(Ca_DivDesc){.style = avatar});
    ca_text(&(Ca_TextDesc){.text = zist_provider_icon(item->provider), .style = icon});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = item->title, .style = "zist-chat-title"});
    ca_text(&(Ca_TextDesc){.text = zist_agent_provider_name(item->provider), .style = "zist-chat-provider"});
    if (item->iteration > 1) {
        char pass[32];
        snprintf(pass, sizeof(pass), "PASS %d", item->iteration);
        ca_text(&(Ca_TextDesc){.text = pass, .style = "zist-chat-pass"});
    }
    if (running) ca_text(&(Ca_TextDesc){.text = "Working", .style = "zist-chat-state"});
    else if (failed) ca_text(&(Ca_TextDesc){.text = "Failed", .style = "zist-chat-state failed"});
    else if (paused) ca_text(&(Ca_TextDesc){.text = "Paused", .style = "zist-chat-state paused"});
    char usage[96];
    format_usage(&item->usage, usage, sizeof(usage));
    ca_text(&(Ca_TextDesc){.text = item->chat->settings->show_usage ? usage : "", .style = "zist-chat-usage"});
    if (has_reply(item)) zist_copy_button("Copy reply", copy_reply, item);
    ca_div_end();

    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-body"});
    Segment **segments = item->segments.data;
    for (size_t i = 0; i < item->segments.count; ++i) {
        segments[i]->div = NULL;
        if (thinking_hidden(segments[i])) continue;
        char key[32];
        snprintf(key, sizeof(key), "seg-%zu", i);
        ca_reconcile_key(key);
        segments[i]->div = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-seg"});
        ca_div_end();
        if (segments[i]->div) ca_div_set_builder(segments[i]->div, build_segment, segments[i]);
    }
    if (!item->segments.count && running) ca_text(&(Ca_TextDesc){.text = "Thinking…", .style = "zist-chat-muted"});
    if (item->error) {
        ca_div_begin(&(Ca_DivDesc){.style = paused ? "zist-chat-callout warn" : "zist-chat-callout"});
        ca_text(&(Ca_TextDesc){.text = paused ? CA_ICON_NF_COD_DEBUG_PAUSE : CA_ICON_NF_COD_ERROR,
                               .style = paused ? "zist-chat-callout-icon warn" : "zist-chat-callout-icon"});
        ca_text(&(Ca_TextDesc){.text = item->error, .wrap = true,
                               .style = paused ? "zist-chat-callout-text warn" : "zist-chat-callout-text"});
        ca_div_end();
    }
    ca_div_end();
}

/** Summarize the workflow's agents for the composer, or explain what is missing. */
static void update_flow(Zist_Chat *chat)
{
    char summary[FLOW_SUMMARY_LIMIT];
    size_t agents = zist_workflow_describe(chat->workflow, summary, sizeof(summary));
    const char *text = chat->status ? chat->status : agents ? summary :
                       "Add an Agent node in the Graph tab to start chatting.";
    ca_set_text(chat->flow, text);
    ca_set_style(chat->flow, chat->status ? "zist-chat-flow error" : "zist-chat-flow");
}

#ifdef __APPLE__
#define CHAT_KEY(key) "⌘" key
#else
#define CHAT_KEY(key) "Ctrl+" key
#endif

/** Draw a keyboard shortcut hint for the empty state. */
static void draw_hint(const char *keys, const char *text)
{
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-hint"});
    ca_text(&(Ca_TextDesc){.text = keys, .style = "zist-kbd"});
    ca_text(&(Ca_TextDesc){.text = text, .style = "zist-chat-hint-text"});
    ca_div_end();
}

/** Draw the welcome screen: what a message does, the active flow's agents, and the key shortcuts. */
static void draw_empty_state(Zist_Chat *chat)
{
    char agents[FLOW_SUMMARY_LIMIT];
    bool has_agents = zist_workflow_describe(chat->workflow, agents, sizeof(agents)) > 0;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-empty"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-mark"});
    ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_COMMENT_DISCUSSION, .style = "zist-chat-mark-icon"});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = "What are we building?", .style = "zist-chat-empty-title"});
    ca_text(&(Ca_TextDesc){.text = "Each message runs through the active flow. Agents keep their sessions, see what "
                           "the others said in earlier messages, and share the project's memory. Conversations are "
                           "saved, so you can stop, resume, or reopen them later.", .wrap = true,
                           .style = "zist-chat-empty-text"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-pipeline"});
    ca_text(&(Ca_TextDesc){.text = "FLOW", .style = "zist-chat-pipeline-label"});
    ca_text(&(Ca_TextDesc){.text = chat->flow_name ? chat->flow_name : "Active flow", .style = "zist-chat-pipeline-flow"});
    ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_ARROW_RIGHT, .style = "zist-chat-pipeline-label"});
    ca_text(&(Ca_TextDesc){.text = has_agents ? agents : "No agents yet. Add one in the Graph tab.",
                           .style = "zist-chat-pipeline-agents"});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-hints"});
    draw_hint("↩", "Send");
    draw_hint("⇧↩", "New line");
    draw_hint(CHAT_KEY("K"), "Switch flow");
    draw_hint(CHAT_KEY("2"), "Edit graph");
    ca_div_end();
    ca_div_end();
}

/** Look up an image, reporting FAILED once the cache was released. */
static Zist_ImageInfo media_image(const Zist_Chat *chat, const Zist_Attachment *file)
{
    if (!chat->images || !file->media_type) return (Zist_ImageInfo){.state = ZIST_IMAGE_FAILED};
    return zist_image_cache_get(chat->images, file->path);
}

/** Scale an image's size to fit a box without enlarging it. */
static void fit_image(const Zist_ImageInfo *info, float box_width, float box_height, float *width, float *height)
{
    float scale = fminf(1.0f, fminf(box_width / (float)info->width, box_height / (float)info->height));
    *width = fmaxf(1.0f, floorf((float)info->width * scale));
    *height = fmaxf(1.0f, floorf((float)info->height * scale));
}

/** Pick an icon for an attachment that is not shown as a picture. */
static const char *media_icon(const Zist_Attachment *file)
{
    if (file->media_type) return CA_ICON_NF_COD_FILE_MEDIA;
    return file->kind == ZIST_ATTACHMENT_TEXT ? CA_ICON_NF_COD_FILE_CODE : CA_ICON_NF_COD_FILE;
}

/** Show an attachment full size over the chat page. */
static void open_viewer(Zist_Chat *chat, const Zist_Attachment *file)
{
    Zist_Attachment copy;
    if (!zist_attachment_copy(&copy, file)) return;
    zist_attachment_release(&chat->viewing);
    chat->viewing = copy;
    chat->viewer_width = chat->viewer_height = 0.0f;
    ca_set_hidden(chat->viewer, false);
    ca_div_invalidate(chat->viewer);
}

/** Open the viewer from a picture's button. */
static void media_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Media *media = context;
    open_viewer(media->chat, &media->file);
}

/** Close the viewer from its backdrop or close button. */
static void viewer_close_clicked(Ca_Button *button, void *context)
{
    (void)button;
    zist_chat_close_viewer(context);
}

/** Drop an attachment from the composer tray. */
static void remove_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Media *media = context;
    Zist_Chat *chat = media->chat;
    size_t index = (size_t)(media - chat->pending);
    if (index >= chat->pending_count) return;
    zist_attachment_release(&chat->pending[index].file);
    memmove(&chat->pending[index], &chat->pending[index + 1], (chat->pending_count - index - 1) * sizeof(Media));
    --chat->pending_count;
    ca_set_hidden(chat->tray, chat->pending_count == 0);
    ca_div_invalidate(chat->tray);
}

/** Draw the composer's attachments: a thumbnail or icon, name, size, and remove button each. */
static void build_tray(Ca_Div *div, void *context)
{
    (void)div;
    Zist_Chat *chat = context;
    for (size_t i = 0; i < chat->pending_count; ++i) {
        Media *media = &chat->pending[i];
        ca_reconcile_key(media->file.path);
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-card"});
        Zist_ImageInfo info = media_image(chat, &media->file);
        if (info.state == ZIST_IMAGE_FAILED) {
            ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-thumb"});
            ca_text(&(Ca_TextDesc){.text = media_icon(&media->file), .style = "zist-chat-thumb-icon"});
            ca_div_end();
        } else {
            Ca_Button *thumb = ca_btn_begin(&(Ca_BtnDesc){.style = "zist-chat-thumb", .on_click = media_clicked,
                                                          .click_data = media});
            if (info.state == ZIST_IMAGE_READY) {
                float scale = fmaxf((float)THUMB_SIZE / (float)info.width, (float)THUMB_SIZE / (float)info.height);
                ca_image(&(Ca_ImageDesc){.image = info.image, .width = ceilf((float)info.width * scale),
                                         .height = ceilf((float)info.height * scale)});
            } else {
                ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_FILE_MEDIA, .style = "zist-chat-thumb-icon"});
            }
            ca_btn_end();
            if (thumb) ca_tooltip_for_widget(thumb, &(Ca_TooltipDesc){.text = "View"});
        }
        char size[32];
        zist_attachment_format_size(media->file.size, size, sizeof(size));
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-card-text"});
        ca_text(&(Ca_TextDesc){.text = media->file.name, .style = "zist-chat-card-name"});
        ca_text(&(Ca_TextDesc){.text = size, .style = "zist-chat-card-size"});
        ca_div_end();
        Ca_Button *remove = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_CLOSE, .style = "zist-chat-card-remove",
                                                       .on_click = remove_clicked, .click_data = media});
        ca_btn_end();
        if (remove) ca_tooltip_for_widget(remove, &(Ca_TooltipDesc){.text = "Remove"});
        ca_div_end();
    }
}

/** Draw a turn's attachments above its message: pictures that open the viewer, then file chips. */
static void draw_turn_media(Zist_Chat *chat, Turn *turn)
{
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-media"});
    for (size_t i = 0; i < turn->media_count; ++i) {
        Media *media = &turn->media[i];
        Zist_ImageInfo info = media_image(chat, &media->file);
        if (info.state != ZIST_IMAGE_FAILED) {
            float width = 160.0f, height = 120.0f;
            if (info.state == ZIST_IMAGE_READY) fit_image(&info, PHOTO_WIDTH, PHOTO_HEIGHT, &width, &height);
            Ca_Button *photo = ca_btn_begin(&(Ca_BtnDesc){.width = width + 2.0f, .height = height + 2.0f,
                                                          .style = "zist-chat-photo", .on_click = media_clicked,
                                                          .click_data = media});
            if (info.state == ZIST_IMAGE_READY) ca_image(&(Ca_ImageDesc){.image = info.image, .width = width, .height = height});
            else ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_FILE_MEDIA, .style = "zist-chat-photo-wait"});
            ca_btn_end();
            if (photo) ca_tooltip_for_widget(photo, &(Ca_TooltipDesc){.text = media->file.name});
            continue;
        }
        char size[32];
        zist_attachment_format_size(media->file.size, size, sizeof(size));
        ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-file"});
        ca_text(&(Ca_TextDesc){.text = media_icon(&media->file), .style = "zist-chat-file-icon"});
        ca_text(&(Ca_TextDesc){.text = media->file.name, .style = "zist-chat-file-name"});
        ca_text(&(Ca_TextDesc){.text = size, .style = "zist-chat-file-size"});
        ca_div_end();
    }
    ca_div_end();
}

/** Draw the viewer: a bar with the file's name, size, and close button over the picture fitted to the page. */
static void build_viewer(Ca_Div *div, void *context)
{
    (void)div;
    Zist_Chat *chat = context;
    if (!chat->viewing.path) return;
    Zist_ImageInfo info = media_image(chat, &chat->viewing);
    char meta[96], size[32];
    zist_attachment_format_size(chat->viewing.size, size, sizeof(size));
    if (info.state == ZIST_IMAGE_READY) snprintf(meta, sizeof(meta), "%s · %d × %d", size, info.width, info.height);
    else snprintf(meta, sizeof(meta), "%s", size);
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-viewer-bar"});
    ca_text(&(Ca_TextDesc){.text = chat->viewing.name, .style = "zist-chat-viewer-name"});
    ca_text(&(Ca_TextDesc){.text = meta, .style = "zist-chat-viewer-meta"});
    Ca_Button *close = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_CHROME_CLOSE, .style = "zist-button icon",
                                                  .on_click = viewer_close_clicked, .click_data = chat});
    ca_btn_end();
    if (close) ca_tooltip_for_widget(close, &(Ca_TooltipDesc){.text = "Close (Esc)"});
    ca_div_end();
    ca_btn_begin(&(Ca_BtnDesc){.style = "zist-chat-viewer-stage", .on_click = viewer_close_clicked, .click_data = chat});
    float box_width = chat->viewer_width - 2.0f * VIEWER_MARGIN;
    float box_height = chat->viewer_height - VIEWER_BAR - 2.0f * VIEWER_MARGIN;
    if (info.state == ZIST_IMAGE_READY && box_width >= 1.0f && box_height >= 1.0f) {
        float width, height;
        fit_image(&info, box_width, box_height, &width, &height);
        ca_image(&(Ca_ImageDesc){.image = info.image, .width = width, .height = height});
    } else {
        ca_text(&(Ca_TextDesc){.text = info.state == ZIST_IMAGE_LOADING ? "Loading…" : "This image cannot be previewed.",
                               .style = "zist-chat-viewer-note"});
    }
    ca_btn_end();
}

/** Draw the transcript, or the empty state before the first message. */
static void build_log(Ca_Div *div, void *context)
{
    (void)div;
    Zist_Chat *chat = context;
    if (!chat->turns.count) {
        chat->column = NULL;
        draw_empty_state(chat);
        return;
    }
    chat->column = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-column"});
    Turn **turns = chat->turns.data;
    for (size_t i = 0; i < chat->turns.count; ++i) {
        Turn *turn = turns[i];
        char key[48];
        snprintf(key, sizeof(key), "turn-%zu", i);
        ca_reconcile_key(key);
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-turn"});
        if (i && *turn->flow && strcmp(turn->flow, turns[i - 1]->flow)) {
            char mark[ZIST_FLOW_NAME_LIMIT + 32];
            snprintf(mark, sizeof(mark), "%s  Continued in %s", CA_ICON_NF_COD_LAYERS, turn->flow);
            ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-flow-mark"});
            ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-flow-line"});
            ca_div_end();
            ca_text(&(Ca_TextDesc){.text = mark});
            ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-flow-line"});
            ca_div_end();
            ca_div_end();
        }
        if (turn->media_count) draw_turn_media(chat, turn);
        if (*turn->message) {
            ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-user-row"});
            zist_copy_button("Copy message", copy_message, turn);
            ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-user"});
            ca_text(&(Ca_TextDesc){.text = turn->message, .wrap = true, .style = "zist-chat-user-text"});
            ca_div_end();
            ca_div_end();
        }
        Item **items = turn->items.data;
        for (size_t j = 0; j < turn->items.count; ++j) {
            snprintf(key, sizeof(key), "item-%zu-%zu", i, j);
            ca_reconcile_key(key);
            items[j]->div = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-block"});
            ca_div_end();
            if (items[j]->div) ca_div_set_builder(items[j]->div, build_item, items[j]);
        }
        ca_div_end();
    }
    ca_div_end();
}

/**
 * Follow the latest output after the window has resolved transcript layout and scroll input.
 * Following waits while text is selected, so new output never moves what the user is copying.
 */
static void follow_transcript(void *context)
{
    const float tolerance = 0.5f;
    Zist_Chat *chat = context;
    float viewport_y, width, height;
    ca_div_content_screen_rect(chat->log, NULL, &viewport_y, &width, &height);
    if (!chat->column || width <= 0.0f || height <= 0.0f) {
        chat->previous_scroll_y = -1.0f;
        return;
    }

    float bottom = fmaxf(0.0f, ca_div_get_layout_height(chat->column) - height);
    float y = ca_get_scroll_y(chat->window, CHAT_LOG_ID);
    float column_y;
    ca_div_screen_rect(chat->column, NULL, &column_y, NULL, NULL);
    if (y >= bottom - tolerance) {
        chat->follow = true;
    } else if (chat->previous_scroll_y >= 0.0f && y < fminf(chat->previous_scroll_y, bottom) - tolerance) {
        chat->follow = false;
    }
    if (chat->follow && y < bottom - tolerance && !ca_text_selection_active(chat->window)) {
        ca_scroll_to_bottom(chat->window, CHAT_LOG_ID);
        y = ca_get_scroll_y(chat->window, CHAT_LOG_ID);
    } else if (fabsf(viewport_y - column_y - y) > tolerance) {
        /* Layout can clamp the offset after placing the column. Apply that clamp before paint. */
        ca_set_scroll_y(chat->window, CHAT_LOG_ID, y);
    }
    chat->previous_scroll_y = y;
}

/** Translate runner events into transcript changes. */
static void transcript_event(const Zist_RunEvent *event, void *context)
{
    Zist_Chat *chat = context;
    Item *item = event->node ? find_item(chat, ITEM_AGENT, event->node) : NULL;
    switch (event->type) {
    case ZIST_RUN_STARTED: {
        clear_pause(chat);
        Turn *turn = calloc(1, sizeof(*turn));
        if (turn) {
            turn->chat = chat;
            ca_dyn_array_init(&turn->items, sizeof(Item *));
            turn->message = copy_text(event->text);
            snprintf(turn->flow, sizeof(turn->flow), "%s", event->title ? event->title : "");
            turn->media = event->attachment_count ? calloc(event->attachment_count, sizeof(Media)) : NULL;
            for (size_t i = 0; turn->media && i < event->attachment_count; ++i) {
                Media *media = &turn->media[turn->media_count];
                media->chat = chat;
                if (zist_attachment_copy(&media->file, &event->attachments[i])) ++turn->media_count;
            }
            if (!turn->message || !ca_dyn_array_push(&chat->turns, &turn)) {
                for (size_t i = 0; i < turn->media_count; ++i) zist_attachment_release(&turn->media[i].file);
                free(turn->media);
                free(turn->message);
                free(turn);
            }
        }
        ca_div_invalidate(chat->log);
        update_composer(chat);
        break;
    }
    case ZIST_RUN_STEP_STARTED:
        if (!item || (item->state != ZIST_STEP_RUNNING && item->state != ZIST_STEP_BLOCKED)) {
            add_item(chat, ITEM_AGENT, event, NULL);
            break;
        }
        item->state = ZIST_STEP_RUNNING;
        item->provider = event->provider;
        item->iteration = event->iteration;
        free(item->error);
        item->error = NULL;
        refresh_item(item);
        break;
    case ZIST_RUN_STEP_PAUSED:
        if (!item) break;
        item->state = ZIST_STEP_BLOCKED;
        free(item->error);
        item->error = copy_text(event->text ? event->text : "Paused.");
        refresh_item(item);
        break;
    case ZIST_RUN_STEP_TEXT:
        if (item && event->text) stream_text(item, SEGMENT_TEXT, event->text);
        break;
    case ZIST_RUN_STEP_THINKING:
        if (item && event->text) stream_text(item, SEGMENT_THINKING, event->text);
        break;
    case ZIST_RUN_STEP_ACTIVITY: {
        if (!item) break;
        Segment *tool = find_tool(item, event->id);
        if (!tool) {
            tool = add_segment(item, SEGMENT_TOOL);
            if (!tool) break;
            tool->id = copy_text(event->id);
        }
        if (event->text && !tool->name) tool->name = copy_text(event->text);
        if (!event->success) {
            if (event->detail && !tool->detail) tool->detail = copy_text(event->detail);
        } else {
            tool->state = event->error ? ZIST_STEP_FAILED : ZIST_STEP_DONE;
            if (event->detail && *event->detail && !tool->length) append_text(tool, event->detail);
        }
        refresh_segment(tool);
        break;
    }
    case ZIST_RUN_STEP_APPROVAL: {
        if (!item) break;
        Segment *request = add_segment(item, SEGMENT_APPROVAL);
        if (!request) {
            if (!event->success) zist_runner_approve(chat->runner, item->key, event->id, false);
            break;
        }
        request->id = copy_text(event->id);
        request->name = copy_text(event->text);
        request->detail = copy_prefix(event->detail, APPROVAL_DETAIL_LIMIT);
        request->automatic = event->success;
        request->approval = event->success ? APPROVAL_ALLOWED : APPROVAL_PENDING;
        refresh_item(item);
        break;
    }
    case ZIST_RUN_STEP_FINISHED: {
        if (!item) break;
        item->state = event->success ? ZIST_STEP_DONE : ZIST_STEP_FAILED;
        item->usage = event->usage;
        free(item->error);
        item->error = event->success ? NULL : copy_text(event->text ? event->text : "The agent did not finish.");
        Segment **segments = item->segments.data;
        for (size_t i = 0; i < item->segments.count; ++i) {
            end_thinking(segments[i]);
            if (segments[i]->kind == SEGMENT_TOOL && segments[i]->state == ZIST_STEP_RUNNING) {
                segments[i]->state = event->success ? ZIST_STEP_DONE : ZIST_STEP_FAILED;
            } else if (segments[i]->kind == SEGMENT_APPROVAL && segments[i]->approval == APPROVAL_PENDING) {
                segments[i]->approval = APPROVAL_CLOSED;
            }
        }
        refresh_item(item);
        break;
    }
    case ZIST_RUN_NOTICE:
        add_item(chat, ITEM_NOTICE, event, event->text);
        break;
    case ZIST_RUN_DECISION_REQUEST: {
        Item *ask = find_item(chat, ITEM_DECISION, event->node);
        if (!ask || !ask->asking) ask = add_item(chat, ITEM_DECISION, event, event->text);
        if (ask) {
            ask->asking = true;
            refresh_item(ask);
        }
        break;
    }
    case ZIST_RUN_DECISION: {
        Item *decided = find_item(chat, ITEM_DECISION, event->node);
        if (!decided || !decided->asking) decided = add_item(chat, ITEM_DECISION, event, event->text);
        if (!decided) break;
        decided->asking = false;
        decided->pass = event->success;
        free(decided->error);
        decided->error = event->text && *event->text ? copy_text(event->text) : NULL;
        refresh_item(decided);
        break;
    }
    case ZIST_RUN_LOOP:
        add_item(chat, ITEM_LOOP, event, event->detail);
        break;
    case ZIST_RUN_MEMORY:
        add_item(chat, ITEM_MEMORY, event, event->text);
        break;
    case ZIST_RUN_PAUSED:
        clear_pause(chat);
        chat->pause_reason = copy_text(event->text);
        snprintf(chat->pause_node, sizeof(chat->pause_node), "%s", event->node ? event->node : "");
        update_composer(chat);
        break;
    case ZIST_RUN_RESUMED:
        clear_pause(chat);
        update_composer(chat);
        break;
    case ZIST_RUN_FINISHED:
        if (!event->replay) clear_pause(chat);
        update_composer(chat);
        break;
    case ZIST_RUN_CLEARED:
        zist_chat_clear(chat);
        break;
    default:
        break;
    }
}

/** Send or stop from the composer's primary button. */
static void send_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    if (zist_runner_busy(chat->runner)) zist_chat_stop(chat);
    else zist_chat_send(chat);
}

/** Start a new conversation from the composer; the owner saves the current one first. */
static void reset_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    chat->callbacks.new_conversation(chat->callbacks.context);
}

/** Show the project's saved sessions. */
static void history_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    chat->callbacks.show_sessions(chat->callbacks.context);
}

/** Continue the paused run, or retry the failed steps, from the run bar. */
static void resume_clicked(Ca_Button *button, void *context)
{
    (void)button;
    zist_chat_resume(context);
}

/** End the paused run from the run bar. */
static void discard_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    zist_runner_discard(chat->runner);
}

/** Make the flow the paused run went through active, so it can resume. */
static void run_flow_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    const char *flow = zist_runner_run_flow(chat->runner);
    if (!flow) return;
    char name[ZIST_FLOW_NAME_LIMIT + 1];
    snprintf(name, sizeof(name), "%s", flow);
    if (!chat->callbacks.activate_flow(name, chat->callbacks.context)) {
        chat->run_error = "That flow no longer exists, so this message cannot resume. Discard it or send a new message.";
        ca_div_invalidate(chat->run_bar);
    }
}

/** Move the agent that paused the run to another installed provider, then continue. */
static void switch_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    const Zist_WorkflowNode *node = ca_dyn_array_at_const(&chat->workflow->nodes,
                                                          zist_workflow_index(chat->workflow, chat->pause_node));
    if (!node || node->type->kind != ZIST_NODE_AGENT) return;
    Zist_AgentProvider other = zist_fallback_provider(node->agent.provider);
    if (other == ZIST_PROVIDER_COUNT || !chat->callbacks.switch_provider(chat->pause_node, other, chat->callbacks.context)) {
        chat->run_error = "The agent could not be switched.";
        ca_div_invalidate(chat->run_bar);
        return;
    }
    zist_chat_resume(chat);
}

/** Draw the bar above the composer for a paused run, or for a finished one whose failed steps can be retried. */
static void build_run_bar(Ca_Div *div, void *context)
{
    (void)div;
    Zist_Chat *chat = context;
    bool paused = zist_runner_phase(chat->runner) == ZIST_RUN_HALTED;
    const char *run_flow = zist_runner_run_flow(chat->runner);
    bool elsewhere = run_flow && chat->flow_name && strcmp(run_flow, chat->flow_name);
    char text[480];
    if (chat->run_error) snprintf(text, sizeof(text), "%s", chat->run_error);
    else if (elsewhere) snprintf(text, sizeof(text), "%s · This message ran through %s. Switch back to it to %s.",
                                 paused ? "Paused" : "Did not finish", run_flow, paused ? "resume" : "retry");
    else if (paused) snprintf(text, sizeof(text), "Paused · %s Sending a new message discards this run.",
                              chat->pause_reason ? chat->pause_reason : "Resume to continue.");
    else snprintf(text, sizeof(text), "The last message did not finish. Retry runs its failed steps again.");
    ca_text(&(Ca_TextDesc){.text = paused ? CA_ICON_NF_COD_DEBUG_PAUSE : CA_ICON_NF_COD_WARNING, .style = "zist-chat-runbar-icon"});
    ca_text(&(Ca_TextDesc){.text = text, .wrap = true, .style = "zist-chat-runbar-text"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-row"});
    if (elsewhere) {
        char label[ZIST_FLOW_NAME_LIMIT + 32];
        snprintf(label, sizeof(label), "%s  Switch to %s", CA_ICON_NF_COD_LAYERS, run_flow);
        ca_btn_begin(&(Ca_BtnDesc){.text = label, .style = "zist-button primary", .on_click = run_flow_clicked,
                                   .click_data = chat});
        ca_btn_end();
        if (paused) {
            ca_btn_begin(&(Ca_BtnDesc){.text = "Discard", .style = "zist-button", .on_click = discard_clicked,
                                       .click_data = chat});
            ca_btn_end();
        }
        ca_div_end();
        return;
    }
    const Zist_WorkflowNode *node = paused && chat->pause_node[0] ?
        ca_dyn_array_at_const(&chat->workflow->nodes, zist_workflow_index(chat->workflow, chat->pause_node)) : NULL;
    Zist_AgentProvider other = node && node->type->kind == ZIST_NODE_AGENT ?
        zist_fallback_provider(node->agent.provider) : ZIST_PROVIDER_COUNT;
    if (other != ZIST_PROVIDER_COUNT) {
        char label[160];
        snprintf(label, sizeof(label), CA_ICON_NF_COD_ARROW_SWAP "  Continue %s on %s", zist_workflow_title(node),
                 zist_agent_provider_name(other));
        ca_btn_begin(&(Ca_BtnDesc){.text = label, .style = "zist-button", .on_click = switch_clicked, .click_data = chat});
        ca_btn_end();
    }
    ca_btn_begin(&(Ca_BtnDesc){.text = paused ? CA_ICON_NF_COD_DEBUG_CONTINUE "  Resume" : CA_ICON_NF_COD_DEBUG_RESTART "  Retry",
                               .style = "zist-button primary", .on_click = resume_clicked, .click_data = chat});
    ca_btn_end();
    if (paused) {
        ca_btn_begin(&(Ca_BtnDesc){.text = "Discard", .style = "zist-button", .on_click = discard_clicked, .click_data = chat});
        ca_btn_end();
    }
    ca_div_end();
}

/** Send when Enter is pressed in the composer; Shift+Enter inserts a newline instead. */
static void input_submitted(Ca_TextInput *input, void *context)
{
    (void)input;
    zist_chat_send(context);
}

/** Clear a stale error once the user edits the message. */
static void input_changed(Ca_TextInput *input, void *context)
{
    (void)input;
    Zist_Chat *chat = context;
    if (!chat->status) return;
    chat->status = NULL;
    update_flow(chat);
}

/** Attach the files chosen in the file browser. */
static void files_chosen(const char *const *paths, size_t count, void *context)
{
    zist_chat_attach(context, paths, count);
}

/** Open the file browser to pick attachments. */
static void attach_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    if (!chat->browser) chat->browser = ca_file_browser_create(ca_window_instance(chat->window));
    if (!chat->browser || !ca_file_browser_show(chat->browser, &(Ca_FileBrowserDesc){
            .mode = CA_FILE_BROWSER_OPEN_FILES, .title = "Attach files", .confirm_label = "Attach",
            .multiple = true, .on_confirm = files_chosen, .user_data = chat})) {
        chat->status = "The file browser could not be opened.";
        update_flow(chat);
    }
}

/** Redraw whatever shows an image that finished loading. */
static void image_ready(const char *path, void *context)
{
    (void)path;
    Zist_Chat *chat = context;
    ca_div_invalidate(chat->log);
    ca_div_invalidate(chat->tray);
    if (chat->viewing.path) ca_div_invalidate(chat->viewer);
}

/** Open the flow switcher from the composer's flow chip. */
static void flow_chip_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_Chat *chat = context;
    chat->callbacks.open_flows(chat->callbacks.context);
}

/** Run the transcript menu's Copy or Select all. */
static void log_menu_selected(int index, void *context)
{
    Zist_Chat *chat = context;
    if (index == 0) ca_text_selection_copy(chat->window);
    else ca_text_selection_select_all(chat->log);
}

Zist_Chat *zist_chat_mount(Ca_Window *window, Zist_Runner *runner, const Zist_Workflow *workflow,
                           const Zist_Settings *settings, const Zist_ChatCallbacks *callbacks)
{
    Zist_Chat *chat = calloc(1, sizeof(*chat));
    if (!chat) return NULL;
    *chat = (Zist_Chat){.window = window, .runner = runner, .workflow = workflow, .settings = settings,
                        .callbacks = *callbacks, .follow = true, .previous_scroll_y = -1.0f};
    ca_dyn_array_init(&chat->turns, sizeof(Turn *));
    chat->images = zist_image_cache_create(ca_window_instance(window));
    chat->page = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat"});
    chat->log = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .id = CHAT_LOG_ID,
                                           .style = "zist-chat-log zist-scroll"});
    ca_context_menu(&(Ca_CtxMenuDesc){.items = (const char *[]){"Copy", "Select all"}, .item_count = 2,
                                      .on_select = log_menu_selected, .select_data = chat});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-composer"});
    chat->run_bar = ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-runbar", .hidden = true});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-box"});
    chat->tray = ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-tray", .hidden = true});
    ca_div_end();
    chat->input = ca_input(&(Ca_InputDesc){.multiline = true, .style = "zist-chat-input",
        .placeholder = "Message the workflow…  Shift+Enter for a new line",
        .on_change = input_changed, .change_data = chat, .on_submit = input_submitted, .submit_data = chat});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-chat-bar"});
    chat->flow_chip = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_LAYERS, .style = "zist-chat-chip",
                                                 .on_click = flow_chip_clicked, .click_data = chat});
    ca_btn_end();
#ifdef __APPLE__
    ca_tooltip_for_widget(chat->flow_chip, &(Ca_TooltipDesc){.text = "Active flow. Click to switch (⌘K)"});
#else
    ca_tooltip_for_widget(chat->flow_chip, &(Ca_TooltipDesc){.text = "Active flow. Click to switch (Ctrl+K)"});
#endif
    chat->flow = ca_text(&(Ca_TextDesc){.text = "", .style = "zist-chat-flow"});
    chat->attach = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_MD_PAPERCLIP, .style = "zist-button icon",
                                              .on_click = attach_clicked, .click_data = chat});
    ca_btn_end();
    ca_tooltip_for_widget(chat->attach, &(Ca_TooltipDesc){.text = "Attach files or drop them here"});
    chat->history = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_HISTORY, .style = "zist-button icon",
                                               .on_click = history_clicked, .click_data = chat});
    ca_btn_end();
    ca_tooltip_for_widget(chat->history, &(Ca_TooltipDesc){.text = "Sessions"});
    chat->reset = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_ADD, .style = "zist-button icon disabled",
                                             .disabled = true, .on_click = reset_clicked, .click_data = chat});
    ca_btn_end();
    ca_tooltip_for_widget(chat->reset, &(Ca_TooltipDesc){.text = "New conversation"});
    chat->send = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_SEND "  Send", .style = "zist-button primary",
                                            .on_click = send_clicked, .click_data = chat});
    ca_btn_end();
    ca_div_end();
    ca_div_end();
    ca_div_end();
    chat->viewer = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-chat-viewer", .hidden = true});
    ca_div_end();
    ca_div_end();
    if (!chat->page || !chat->log || !chat->input || !chat->flow || !chat->flow_chip || !chat->send || !chat->reset ||
        !chat->attach || !chat->history || !chat->tray || !chat->viewer || !chat->run_bar || !chat->images ||
        !ca_div_set_builder(chat->log, build_log, chat) || !ca_div_set_builder(chat->tray, build_tray, chat) ||
        !ca_div_set_builder(chat->run_bar, build_run_bar, chat) ||
        !ca_div_set_builder(chat->viewer, build_viewer, chat) ||
        !zist_image_cache_observe(chat->images, image_ready, chat) ||
        !zist_runner_observe(runner, transcript_event, chat)) {
        zist_chat_destroy(chat);
        return NULL;
    }
    ca_window_set_on_frame(window, follow_transcript, chat);
    chat->scroll_frame_registered = true;
    update_flow(chat);
    return chat;
}

Ca_Div *zist_chat_page(const Zist_Chat *chat)
{
    return chat->page;
}

void zist_chat_send(Zist_Chat *chat)
{
    const char *text = ca_input_text(chat->input);
    size_t start = strspn(text, " \t\r\n");
    size_t end = strlen(text);
    while (end > start && strchr(" \t\r\n", text[end - 1])) --end;
    if ((end == start && !chat->pending_count) || zist_runner_busy(chat->runner)) return;
    char *message = malloc(end - start + 1);
    if (!message) return;
    memcpy(message, text + start, end - start);
    message[end - start] = '\0';
    Zist_Attachment files[ZIST_ATTACHMENT_COUNT_LIMIT];
    for (size_t i = 0; i < chat->pending_count; ++i) files[i] = chat->pending[i].file;
    const char *error;
    if (zist_runner_start(chat->runner, chat->workflow, message, files, chat->pending_count, &error)) {
        chat->status = NULL;
        ca_set_text(chat->input, "");
        for (size_t i = 0; i < chat->pending_count; ++i) zist_attachment_release(&chat->pending[i].file);
        chat->pending_count = 0;
        ca_set_hidden(chat->tray, true);
        ca_div_invalidate(chat->tray);
    } else {
        chat->status = error;
    }
    free(message);
    update_flow(chat);
}

void zist_chat_attach(Zist_Chat *chat, const char *const *paths, size_t count)
{
    const char *status = NULL;
    for (size_t i = 0; i < count; ++i) {
        bool duplicate = false;
        for (size_t j = 0; j < chat->pending_count && !duplicate; ++j) {
            duplicate = !strcmp(chat->pending[j].file.path, paths[i]);
        }
        if (duplicate) continue;
        if (chat->pending_count == ZIST_ATTACHMENT_COUNT_LIMIT) {
            status = "Attach at most 10 files to a message.";
            break;
        }
        Media *media = &chat->pending[chat->pending_count];
        const char *error;
        if (!zist_attachment_open(&media->file, paths[i], &error)) {
            status = error;
            continue;
        }
        media->chat = chat;
        ++chat->pending_count;
        media_image(chat, &media->file);
    }
    chat->status = status;
    update_flow(chat);
    ca_set_hidden(chat->tray, chat->pending_count == 0);
    ca_div_invalidate(chat->tray);
}

bool zist_chat_close_viewer(Zist_Chat *chat)
{
    if (!chat->viewing.path) return false;
    zist_attachment_release(&chat->viewing);
    ca_set_hidden(chat->viewer, true);
    ca_div_invalidate(chat->viewer);
    return true;
}

void zist_chat_stop(Zist_Chat *chat)
{
    zist_runner_stop(chat->runner);
}

void zist_chat_resume(Zist_Chat *chat)
{
    const char *error;
    chat->run_error = NULL;
    if (!zist_runner_resume(chat->runner, chat->workflow, &error)) {
        chat->run_error = error;
        ca_div_invalidate(chat->run_bar);
    }
}

void zist_chat_clear(Zist_Chat *chat)
{
    zist_chat_close_viewer(chat);
    clear_pause(chat);
    chat->run_error = NULL;
    ca_text_selection_clear(chat->window);
    free_turns(chat);
    if (chat->images) zist_image_cache_clear(chat->images);
    chat->status = NULL;
    chat->follow = true;
    chat->previous_scroll_y = -1.0f;
    ca_div_invalidate(chat->log);
    update_composer(chat);
    update_flow(chat);
}

void zist_chat_rename_flow(Zist_Chat *chat, const char *previous, const char *name)
{
    Turn **turns = chat->turns.data;
    for (size_t i = 0; i < chat->turns.count; ++i) {
        if (!strcmp(turns[i]->flow, previous)) snprintf(turns[i]->flow, sizeof(turns[i]->flow), "%s", name);
    }
    ca_div_invalidate(chat->log);
}

void zist_chat_set_flow(Zist_Chat *chat, const char *name)
{
    size_t size = strlen(name) + 1;
    char *copy = malloc(size);
    if (!copy) return;
    memcpy(copy, name, size);
    free(chat->flow_name);
    chat->flow_name = copy;
    char label[160];
    snprintf(label, sizeof(label), "%s  %s", CA_ICON_NF_COD_LAYERS, name);
    ca_set_text(chat->flow_chip, label);
    chat->run_error = NULL;
    ca_div_invalidate(chat->run_bar);
    update_flow(chat);
    ca_div_invalidate(chat->log);
}

void zist_chat_settings_changed(Zist_Chat *chat)
{
    ca_div_invalidate(chat->log);
}

void zist_chat_workflow_changed(Zist_Chat *chat)
{
    update_flow(chat);
    if (!chat->turns.count) ca_div_invalidate(chat->log);
}

bool zist_chat_tick(Zist_Chat *chat)
{
    if (chat->viewing.path) {
        float width = ca_div_get_layout_width(chat->page), height = ca_div_get_layout_height(chat->page);
        if (width != chat->viewer_width || height != chat->viewer_height) {
            chat->viewer_width = width;
            chat->viewer_height = height;
            ca_div_set_absolute_rect(chat->viewer, 0.0f, 0.0f, width, height);
            ca_div_invalidate(chat->viewer);
        }
    }
    return chat->images && zist_image_cache_tick(chat->images);
}

void zist_chat_close(Zist_Chat *chat)
{
    if (!chat) return;
    if (chat->scroll_frame_registered) {
        ca_window_set_on_frame(chat->window, NULL, NULL);
        chat->scroll_frame_registered = false;
    }
    ca_file_browser_destroy(chat->browser);
    chat->browser = NULL;
    zist_image_cache_destroy(chat->images);
    chat->images = NULL;
}

void zist_chat_destroy(Zist_Chat *chat)
{
    if (!chat) return;
    zist_chat_close(chat);
    free_turns(chat);
    ca_dyn_array_destroy(&chat->turns);
    for (size_t i = 0; i < chat->pending_count; ++i) zist_attachment_release(&chat->pending[i].file);
    zist_attachment_release(&chat->viewing);
    clear_pause(chat);
    free(chat->flow_name);
    free(chat);
}
