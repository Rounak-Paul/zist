#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "git.h"
#include "git_model.h"
#include "git_process.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

#ifndef _WIN32
#include <unistd.h>
#endif

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

#define CHECK_STR(actual, expected) do { \
    const char *a_ = (actual), *e_ = (expected); \
    if (!a_ || strcmp(a_, e_)) { \
        fprintf(stderr, "FAIL %s:%d: %s is \"%s\", expected \"%s\"\n", __FILE__, __LINE__, #actual, \
                a_ ? a_ : "(null)", e_); \
        ++failures; \
    } \
} while (0)

/* ---- Parsers ---- */

static void test_status(void)
{
    static const char data[] =
        "# branch.oid 0123456789abcdef0123456789abcdef01234567\0"
        "# branch.head feature/x\0"
        "# branch.upstream origin/feature/x\0"
        "# branch.ab +2 -3\0"
        "1 .M N... 100644 100644 100644 abc abc src/main file.c\0"
        "1 A. N... 000000 100644 100644 000 abc \xc3\xbcn\xc3\xaf" "code.txt\0"
        "2 R. N... 100644 100644 100644 abc abc R100 new name.md\0old name.md\0"
        "u UU N... 100644 100644 100644 100644 a b c conflict.c\0"
        "1 .M SCMU 160000 160000 160000 abc abc vendors/lib\0"
        "? notes/todo (1).txt\0"
        "! ignored.o\0";
    Zist_GitStatus status = {0};
    const char *error = NULL;
    CHECK(zist_git_parse_status(data, sizeof(data) - 1, &status, &error));
    CHECK_STR(status.branch, "feature/x");
    CHECK_STR(status.upstream, "origin/feature/x");
    CHECK(status.tracking && status.ahead == 2 && status.behind == 3);
    CHECK(!status.detached && !status.unborn);
    CHECK(status.file_count == 6);
    CHECK_STR(status.files[0].path, "src/main file.c");
    CHECK(status.files[0].staged == '.' && status.files[0].unstaged == 'M');
    CHECK_STR(status.files[1].path, "\xc3\xbcn\xc3\xaf" "code.txt");
    CHECK(status.files[2].kind == ZIST_GIT_RENAMED);
    CHECK_STR(status.files[2].path, "new name.md");
    CHECK_STR(status.files[2].original, "old name.md");
    CHECK(status.files[3].kind == ZIST_GIT_UNMERGED);
    CHECK(status.files[4].submodule && status.files[4].submodule_commit && status.files[4].submodule_modified &&
          status.files[4].submodule_untracked);
    CHECK(status.files[5].kind == ZIST_GIT_UNTRACKED);
    CHECK_STR(status.files[5].path, "notes/todo (1).txt");
    CHECK(status.staged == 2 && status.unstaged == 2 && status.untracked == 1 && status.conflicted == 1);
    zist_git_status_clear(&status);

    static const char unborn[] = "# branch.oid (initial)\0# branch.head main\0";
    CHECK(zist_git_parse_status(unborn, sizeof(unborn) - 1, &status, NULL));
    CHECK(status.unborn && !status.oid && status.file_count == 0);
    zist_git_status_clear(&status);

    static const char detached[] = "# branch.oid 0123\0# branch.head (detached)\0";
    CHECK(zist_git_parse_status(detached, sizeof(detached) - 1, &status, NULL));
    CHECK(status.detached && !status.branch);
    zist_git_status_clear(&status);

    static const char broken[] = "2 R. N... 100644 100644 100644 abc abc R100 only-new\0";
    CHECK(!zist_git_parse_status(broken, sizeof(broken) - 1, &status, &error));
    CHECK(error != NULL);
    static const char unknown[] = "Z what\0";
    CHECK(!zist_git_parse_status(unknown, sizeof(unknown) - 1, &status, &error));
}

static void test_lists(void)
{
    Zist_GitSnapshot snapshot = {0};
    static const char branches[] =
        "*\0refs/heads/main\0main\0origin/main\0ahead 1\0abc1234\0First commit\n"
        " \0refs/heads/topic\0topic\0\0\0def5678\0Topic work\n"
        " \0refs/remotes/origin/HEAD\0origin/HEAD\0\0\0abc1234\0First commit\n"
        " \0refs/remotes/origin\0origin\0\0\0abc1234\0First commit\n"
        " \0refs/remotes/origin/main\0origin/main\0\0\0abc1234\0First commit\n";
    CHECK(zist_git_parse_branches(branches, sizeof(branches) - 1, &snapshot));
    CHECK(snapshot.branch_count == 3);
    CHECK(snapshot.branches[0].current && !snapshot.branches[0].remote);
    CHECK_STR(snapshot.branches[0].track, "ahead 1");
    CHECK(!snapshot.branches[1].upstream && !snapshot.branches[1].track);
    CHECK(snapshot.branches[2].remote);
    CHECK_STR(snapshot.branches[2].name, "origin/main");

    static const char remotes[] =
        "origin\tgit@example.com:me/repo.git (fetch)\n"
        "origin\tgit@example.com:me/push.git (push)\n"
        "backup\t/srv/backup repo (fetch)\n"
        "backup\t/srv/backup repo (push)\n";
    CHECK(zist_git_parse_remotes(remotes, sizeof(remotes) - 1, &snapshot));
    CHECK(snapshot.remote_count == 2);
    CHECK_STR(snapshot.remotes[0].fetch_url, "git@example.com:me/repo.git");
    CHECK_STR(snapshot.remotes[0].push_url, "git@example.com:me/push.git");
    CHECK_STR(snapshot.remotes[1].fetch_url, "/srv/backup repo");

    static const char stashes[] = "stash@{0}\x1f" "2 hours ago\x1f" "On main: tidy up\nstash@{1}\x1f" "3 days ago\x1f" "WIP on main: abc\n";
    CHECK(zist_git_parse_stashes(stashes, sizeof(stashes) - 1, &snapshot));
    CHECK(snapshot.stash_count == 2);
    CHECK_STR(snapshot.stashes[1].ref, "stash@{1}");
    CHECK_STR(snapshot.stashes[0].message, "On main: tidy up");

    static const char log[] =
        "aaaa\x1f" "aa\x1f" "Ana\x1f" "2026-01-02\x1f" "HEAD -> main, origin/main\x1f" "Second\0"
        "\nbbbb\x1f" "bb\x1f" "Bo\x1f" "2026-01-01\x1f\x1f" "First\0";
    CHECK(zist_git_parse_log(log, sizeof(log) - 1, &snapshot));
    CHECK(snapshot.commit_count == 2);
    CHECK_STR(snapshot.commits[0].refs, "HEAD -> main, origin/main");
    CHECK(!snapshot.commits[1].refs);
    CHECK_STR(snapshot.commits[1].hash, "bbbb");
    zist_git_snapshot_clear(&snapshot);
}

static void test_submodules(void)
{
    Zist_GitSnapshot snapshot = {0};
    static const char working[] =
        " 1111111111111111111111111111111111111111 libs/core (v1.0)\n"
        "+2222222222222222222222222222222222222222 libs/core/nested (heads/main)\n"
        "-3333333333333333333333333333333333333333 docs (old)/site\n"
        "U0000000000000000000000000000000000000000 conflicted\n";
    static const char cached[] =
        " 1111111111111111111111111111111111111111 libs/core (v1.0)\n"
        "+4444444444444444444444444444444444444444 libs/core/nested (heads/main)\n"
        "-3333333333333333333333333333333333333333 docs (old)/site\n"
        "U0000000000000000000000000000000000000000 conflicted\n";
    const char *error = NULL;
    CHECK(zist_git_parse_submodules(working, sizeof(working) - 1, cached, sizeof(cached) - 1, &snapshot, &error));
    CHECK(snapshot.submodule_count == 4);
    const Zist_GitSubmodule *core = &snapshot.submodules[0], *nested = &snapshot.submodules[1];
    CHECK_STR(core->path, "libs/core");
    CHECK_STR(core->describe, "v1.0");
    CHECK(core->state == ZIST_GIT_SUBMODULE_CLEAN && core->has_children);
    CHECK_STR(core->recorded, core->checked_out);
    CHECK(nested->state == ZIST_GIT_SUBMODULE_CHANGED && nested->parent == 0 && nested->depth == 1);
    CHECK_STR(nested->checked_out, "2222222222222222222222222222222222222222");
    CHECK_STR(nested->recorded, "4444444444444444444444444444444444444444");
    CHECK_STR(zist_git_submodule_relative(&snapshot, 1), "nested");
    CHECK_STR(snapshot.submodules[2].path, "docs (old)/site");
    CHECK(snapshot.submodules[2].state == ZIST_GIT_SUBMODULE_UNINITIALIZED && !snapshot.submodules[2].checked_out);
    CHECK(snapshot.submodules[3].state == ZIST_GIT_SUBMODULE_CONFLICT && !snapshot.submodules[3].recorded);

    static const char config[] =
        "submodule.core.lib.path\nlibs/core\0"
        "submodule.core.lib.url\nhttps://example.com/core.git\0"
        "submodule.core.lib.branch\nstable\0"
        "submodule.site.path\ndocs (old)/site\0"
        "submodule.site.url\n../site.git\0";
    zist_git_apply_gitmodules(config, sizeof(config) - 1, ZIST_GIT_NO_PARENT, &snapshot);
    CHECK_STR(core->name, "core.lib");
    CHECK_STR(core->url, "https://example.com/core.git");
    CHECK_STR(core->tracking_branch, "stable");
    CHECK_STR(snapshot.submodules[2].url, "../site.git");
    CHECK(!nested->url);
    static const char nested_config[] = "submodule.n.path\nnested\0submodule.n.url\ngit://n\0";
    zist_git_apply_gitmodules(nested_config, sizeof(nested_config) - 1, 0, &snapshot);
    CHECK_STR(nested->url, "git://n");

    Zist_GitStatus status = {0};
    static const char parent_status[] = "1 .M S.MU 160000 160000 160000 a a nested\0";
    CHECK(zist_git_parse_status(parent_status, sizeof(parent_status) - 1, &status, NULL));
    zist_git_apply_submodule_status(&status, 0, &snapshot);
    CHECK(nested->modified && nested->untracked && !core->modified);
    zist_git_status_clear(&status);

    static const char bad[] = "?zz path\n";
    CHECK(!zist_git_parse_submodules(bad, sizeof(bad) - 1, NULL, 0, &snapshot, &error));
    zist_git_snapshot_clear(&snapshot);
}

static void test_location_and_text(void)
{
    Zist_GitLocation location = {0};
    static const char top[] = "/work/repo\n/work/repo/.git\n.git\n\n";
    CHECK(zist_git_parse_location(top, sizeof(top) - 1, "/work/repo", &location));
    CHECK_STR(location.root, "/work/repo");
    CHECK_STR(location.common_dir, "/work/repo/.git");
    CHECK_STR(location.prefix, "");
    CHECK(!location.worktree && !location.superproject);
    static const char inner[] = "/work/repo\n/work/repo/.git\n../.git\nsrc/\n";
    CHECK(zist_git_parse_location(inner, sizeof(inner) - 1, "/work/repo/src", &location));
    CHECK_STR(location.common_dir, "/work/repo/.git");
    CHECK_STR(location.prefix, "src/");
    static const char linked[] = "/work/wt\n/work/repo/.git/worktrees/wt\n/work/repo/.git\n\n";
    CHECK(zist_git_parse_location(linked, sizeof(linked) - 1, "/work/wt", &location));
    CHECK(location.worktree);
    static const char sub[] = "/work/repo/lib\n/work/repo/.git/modules/lib\n/work/repo/.git/modules/lib\n\n/work/repo\n";
    CHECK(zist_git_parse_location(sub, sizeof(sub) - 1, "/work/repo/lib", &location));
    CHECK(!location.worktree);
    CHECK_STR(location.superproject, "/work/repo");
    zist_git_location_clear(&location);

    size_t length = 0;
    char *clean = zist_git_clean_text("a\r\nb\xff\0c\xe2\x82", 9, &length);
    CHECK_STR(clean, "a\nb\xef\xbf\xbd c\xef\xbf\xbd\xef\xbf\xbd");
    CHECK(length == strlen(clean));
    free(clean);

    char *folder = zist_git_clone_folder("https://example.com/me/project.git/");
    CHECK_STR(folder, "project");
    free(folder);
    folder = zist_git_clone_folder("git@host:group/lib");
    CHECK_STR(folder, "lib");
    free(folder);
}

#ifndef _WIN32

/* ---- End-to-end ---- */

static char base[512];

typedef struct {
    int changed, worktree, outputs;
    char cloned[1024];
} Observer;

static void on_changed(void *context) { ++((Observer *)context)->changed; }
static void on_worktree(const char *root, void *context) { (void)root; ++((Observer *)context)->worktree; }
static void on_output(void *context) { ++((Observer *)context)->outputs; }
static void on_cloned(const char *path, void *context)
{
    snprintf(((Observer *)context)->cloned, sizeof(((Observer *)context)->cloned), "%s", path);
}

/** Run a shell command for test setup, formatted with printf rules. */
static int shell(const char *pattern, ...)
{
    char command[4096];
    va_list args;
    va_start(args, pattern);
    vsnprintf(command, sizeof(command), pattern, args);
    va_end(args);
    char quiet[4200];
    snprintf(quiet, sizeof(quiet), "( %s ) >/dev/null 2>&1", command);
    return system(quiet);
}

/** Write text to base/path. */
static void write_file(const char *path, const char *text)
{
    char full[1024];
    snprintf(full, sizeof(full), "%s/%s", base, path);
    FILE *file = fopen(full, "wb");
    if (!file) {
        fprintf(stderr, "could not write %s\n", full);
        ++failures;
        return;
    }
    fputs(text, file);
    fclose(file);
}

/** Read base/path into a static buffer. */
static const char *read_file(const char *path)
{
    static char buffer[4096];
    char full[1024];
    snprintf(full, sizeof(full), "%s/%s", base, path);
    FILE *file = fopen(full, "rb");
    if (!file) return NULL;
    size_t length = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    buffer[length] = '\0';
    return buffer;
}

/** Report whether base/path exists. */
static bool exists(const char *path)
{
    char full[1024];
    snprintf(full, sizeof(full), "%s/%s", base, path);
    return access(full, F_OK) == 0;
}

/** Drive the loop until the controller has nothing left to do. */
static bool settle(Zist_Git *git)
{
    for (int i = 0; i < 6000; ++i) {
        uv_run(uv_default_loop(), UV_RUN_NOWAIT);
        if (zist_git_idle(git)) return true;
        struct timespec pause = {0, 5000000};
        nanosleep(&pause, NULL);
    }
    fprintf(stderr, "timed out waiting for Git\n");
    return false;
}

/** Queue a request, wait for it and the refresh after it, and return whether it succeeded. */
static bool run(Zist_Git *git, Zist_GitAction action, const char *text, const char *extra, bool flag)
{
    const char *error = NULL;
    if (!zist_git_request(git, &(Zist_GitRequest){.action = action, .text = text, .extra = extra, .flag = flag}, &error)) {
        fprintf(stderr, "  request %d rejected: %s\n", (int)action, error ? error : "?");
        return false;
    }
    if (!settle(git)) return false;
    bool failed = false;
    const char *message = zist_git_message(git, &failed);
    if (failed && message) fprintf(stderr, "  request %d: %s\n", (int)action, message);
    return !failed;
}

/** Path of base/name in a static buffer. */
static const char *at(const char *name)
{
    static char paths[4][1024];
    static int next;
    char *path = paths[next++ % 4];
    snprintf(path, sizeof(paths[0]), "%s/%s", base, name);
    return path;
}

static const Zist_GitFile *file_named(Zist_Git *git, const char *path)
{
    return zist_git_find_file(git, path);
}

static int submodule_index(Zist_Git *git, const char *path)
{
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(git);
    for (size_t i = 0; i < snapshot->submodule_count; ++i) {
        if (!strcmp(snapshot->submodules[i].path, path)) return (int)i;
    }
    return -1;
}

typedef struct {
    bool done, timed_out, cancelled, truncated;
    int status;
    char out[256];
} Captured;

static void captured(const Zist_GitResult *result, void *context)
{
    Captured *capture = context;
    capture->done = true;
    capture->timed_out = result->timed_out;
    capture->cancelled = result->cancelled;
    capture->truncated = result->truncated;
    capture->status = result->status;
    snprintf(capture->out, sizeof(capture->out), "%s", result->out);
}

static void wait_capture(Captured *capture)
{
    for (int i = 0; i < 4000 && !capture->done; ++i) {
        uv_run(uv_default_loop(), UV_RUN_NOWAIT);
        struct timespec pause = {0, 5000000};
        nanosleep(&pause, NULL);
    }
}

static void test_process(void)
{
    Captured capture = {0};
    const char *version[] = {"version", NULL};
    CHECK(zist_git_spawn(base, version, 10000, 1 << 20, captured, &capture, NULL));
    wait_capture(&capture);
    CHECK(capture.done && capture.status == 0 && !strncmp(capture.out, "git version", 11));

    capture = (Captured){0};
    CHECK(zist_git_spawn(base, version, 10000, 4, captured, &capture, NULL));
    wait_capture(&capture);
    CHECK(capture.done && capture.truncated);

    capture = (Captured){0};
    const char *slow[] = {"-c", "alias.nap=!sleep 20", "nap", NULL};
    CHECK(zist_git_spawn(base, slow, 300, 1 << 20, captured, &capture, NULL));
    wait_capture(&capture);
    CHECK(capture.done && capture.timed_out);

    capture = (Captured){0};
    Zist_GitProcess *process = zist_git_spawn(base, slow, 0, 1 << 20, captured, &capture, NULL);
    CHECK(process);
    uv_run(uv_default_loop(), UV_RUN_NOWAIT);
    zist_git_process_cancel(process);
    wait_capture(&capture);
    CHECK(capture.done && capture.cancelled);

    const char *error = NULL;
    CHECK(!zist_git_spawn(at("missing-folder"), version, 1000, 100, captured, &capture, &error));
    CHECK(error && strstr(error, "no longer exists"));

    char *path = getenv("PATH") ? strdup(getenv("PATH")) : NULL;
    setenv("PATH", "/nonexistent-zist", 1);
    error = NULL;
    CHECK(!zist_git_spawn(base, version, 1000, 100, captured, &capture, &error));
    CHECK(error && strstr(error, "not found"));
    Observer observer = {0};
    Zist_Git *git = zist_git_create(&(Zist_GitCallbacks){.changed = on_changed, .context = &observer});
    zist_git_set_project(git, base);
    settle(git);
    CHECK(zist_git_state(git) == ZIST_GIT_STATE_MISSING);
    zist_git_destroy(git);
    if (path) setenv("PATH", path, 1);
    free(path);
}

static void test_repository(void)
{
    shell("mkdir -p '%s/work' '%s/remote.git' && git init -q --bare '%s/remote.git'", base, base, base);
    Observer observer = {0};
    Zist_Git *git = zist_git_create(&(Zist_GitCallbacks){
        .changed = on_changed, .worktree_changed = on_worktree, .output_ready = on_output, .cloned = on_cloned,
        .context = &observer,
    });
    zist_git_set_project(git, at("work"));
    CHECK(settle(git));
    CHECK(zist_git_state(git) == ZIST_GIT_STATE_NOT_REPOSITORY);
    CHECK(observer.changed > 0);

    /* Initialize, stage on an unborn branch, and commit. */
    CHECK(run(git, ZIST_GIT_INIT, NULL, NULL, false));
    CHECK(zist_git_state(git) == ZIST_GIT_STATE_READY);
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(git);
    CHECK(snapshot->status.unborn);
    CHECK_STR(snapshot->status.branch, "main");
    write_file("work/a b.txt", "one\n");
    write_file("work/\xc3\xbcn\xc3\xaf" "code.txt", "u\n");
    zist_git_refresh(git);
    settle(git);
    CHECK(snapshot->status.untracked == 2);
    CHECK(run(git, ZIST_GIT_STAGE, "a b.txt", NULL, false));
    CHECK(file_named(git, "a b.txt") && file_named(git, "a b.txt")->staged == 'A');
    CHECK(run(git, ZIST_GIT_UNSTAGE, "a b.txt", NULL, false));
    CHECK(file_named(git, "a b.txt") && file_named(git, "a b.txt")->kind == ZIST_GIT_UNTRACKED);
    const char *error = NULL;
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_COMMIT, .text = "x"}, &error));
    CHECK(run(git, ZIST_GIT_STAGE_ALL, NULL, NULL, false));
    CHECK(snapshot->status.staged == 2);
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_COMMIT, .text = "  \n"}, &error));
    CHECK(run(git, ZIST_GIT_COMMIT, "First commit\n\nWith a body", NULL, false));
    CHECK(!snapshot->status.unborn && snapshot->status.file_count == 0);
    CHECK(snapshot->commit_count == 1);
    CHECK_STR(snapshot->commits[0].subject, "First commit");
    CHECK(run(git, ZIST_GIT_COMMIT, "First commit, amended", NULL, true));
    CHECK(snapshot->commit_count == 1);
    CHECK_STR(snapshot->commits[0].subject, "First commit, amended");

    /* A newline in a filename must survive status parsing and argument-array commands. */
    write_file("work/line\nbreak.txt", "unusual name\n");
    zist_git_refresh(git);
    CHECK(settle(git));
    CHECK(file_named(git, "line\nbreak.txt") && file_named(git, "line\nbreak.txt")->kind == ZIST_GIT_UNTRACKED);
    CHECK(run(git, ZIST_GIT_STAGE, "line\nbreak.txt", NULL, false));
    CHECK(file_named(git, "line\nbreak.txt") && file_named(git, "line\nbreak.txt")->staged == 'A');
    CHECK(run(git, ZIST_GIT_UNSTAGE, "line\nbreak.txt", NULL, false));
    CHECK(run(git, ZIST_GIT_DISCARD, "line\nbreak.txt", NULL, false));
    CHECK(!exists("work/line\nbreak.txt"));

    /* A command cannot wait behind a change that removes the file it targets. */
    write_file("work/busy.txt", "temporary\n");
    zist_git_refresh(git);
    CHECK(settle(git));
    CHECK(zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_DISCARD, .text = "busy.txt"}, &error));
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_STAGE, .text = "busy.txt"}, &error));
    CHECK(error && strstr(error, "busy"));
    CHECK(settle(git));
    CHECK(!exists("work/busy.txt") && !file_named(git, "busy.txt"));

    /* Diff, blame, and commit views. */
    write_file("work/a b.txt", "one\ntwo\n");
    zist_git_refresh(git);
    settle(git);
    int outputs = observer.outputs;
    CHECK(run(git, ZIST_GIT_SHOW_DIFF, "a b.txt", NULL, false));
    CHECK(observer.outputs > outputs);
    const Zist_GitOutput *output = zist_git_output(git);
    CHECK(!output->loading && !output->failed && strstr(output->text, "+two"));
    write_file("work/new.txt", "fresh\n");
    zist_git_refresh(git);
    settle(git);
    CHECK(run(git, ZIST_GIT_SHOW_DIFF, "new.txt", NULL, false));
    CHECK(strstr(zist_git_output(git)->text, "+fresh"));
    FILE *binary = fopen(at("work/image.bin"), "wb");
    CHECK(binary);
    if (binary) {
        const unsigned char bytes[] = {0, 1, 2};
        CHECK(fwrite(bytes, 1, sizeof(bytes), binary) == sizeof(bytes));
        fclose(binary);
        zist_git_refresh(git);
        CHECK(settle(git));
        CHECK(run(git, ZIST_GIT_SHOW_DIFF, "image.bin", NULL, false));
        CHECK(strstr(zist_git_output(git)->text, "Binary files"));
        CHECK(run(git, ZIST_GIT_DISCARD, "image.bin", NULL, false));
    }
    size_t huge_size = 9u * 1024u * 1024u;
    char *huge = malloc(huge_size + 1);
    CHECK(huge);
    if (huge) {
        for (size_t i = 0; i < huge_size; i += 2) {
            huge[i] = 'x';
            huge[i + 1] = '\n';
        }
        huge[huge_size] = '\0';
        write_file("work/huge.txt", huge);
        free(huge);
        zist_git_refresh(git);
        CHECK(settle(git));
        CHECK(run(git, ZIST_GIT_SHOW_DIFF, "huge.txt", NULL, false));
        CHECK(zist_git_output(git)->truncated && !zist_git_output(git)->failed);
        CHECK(run(git, ZIST_GIT_DISCARD, "huge.txt", NULL, false));
    }
    CHECK(run(git, ZIST_GIT_BLAME, "a b.txt", NULL, false));
    CHECK(strstr(zist_git_output(git)->text, "one"));
    CHECK(run(git, ZIST_GIT_SHOW_COMMIT, snapshot->commits[0].hash, NULL, false));
    CHECK(strstr(zist_git_output(git)->text, "First commit, amended"));

    /* Discard restores tracked files and deletes untracked ones. */
    int worktree = observer.worktree;
    CHECK(run(git, ZIST_GIT_DISCARD, "a b.txt", NULL, false));
    CHECK_STR(read_file("work/a b.txt"), "one\n");
    CHECK(run(git, ZIST_GIT_DISCARD, "new.txt", NULL, false));
    CHECK(!exists("work/new.txt"));
    CHECK(observer.worktree > worktree);
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_DISCARD, .text = "a b.txt"}, &error));

    /* Push to a new remote sets the upstream. */
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_PUSH}, &error));
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_REMOTE_ADD, .text = "-bad", .extra = "x"}, &error));
    CHECK(run(git, ZIST_GIT_REMOTE_ADD, "origin", at("remote.git"), false));
    CHECK(snapshot->remote_count == 1);
    CHECK_STR(snapshot->remotes[0].fetch_url, at("remote.git"));
    CHECK(run(git, ZIST_GIT_PUSH, NULL, NULL, false));
    CHECK_STR(snapshot->status.upstream, "origin/main");
    CHECK(snapshot->status.tracking && snapshot->status.ahead == 0);

    /* Branches. */
    CHECK(run(git, ZIST_GIT_CREATE_BRANCH, "feature/one", NULL, false));
    CHECK_STR(snapshot->status.branch, "feature/one");
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_CREATE_BRANCH, .text = "bad name"}, &error));
    write_file("work/a b.txt", "feature\n");
    CHECK(run(git, ZIST_GIT_STAGE_ALL, NULL, NULL, false));
    CHECK(run(git, ZIST_GIT_COMMIT, "Feature", NULL, false));
    CHECK(run(git, ZIST_GIT_SWITCH, "main", NULL, false));
    CHECK_STR(snapshot->status.branch, "main");
    /* Switching with a conflicting local change fails and keeps the change. */
    write_file("work/a b.txt", "local edit\n");
    CHECK(!run(git, ZIST_GIT_SWITCH, "feature/one", NULL, false));
    CHECK_STR(read_file("work/a b.txt"), "local edit\n");
    CHECK_STR(snapshot->status.branch, "main");

    /* Stashes. */
    CHECK(run(git, ZIST_GIT_STASH, "tidy", NULL, false));
    CHECK(snapshot->stash_count == 1 && snapshot->status.file_count == 0);
    CHECK(strstr(snapshot->stashes[0].message, "tidy"));
    CHECK(run(git, ZIST_GIT_SHOW_STASH, "stash@{0}", NULL, false));
    CHECK(strstr(zist_git_output(git)->text, "+local edit"));
    CHECK(run(git, ZIST_GIT_STASH_APPLY, "stash@{0}", NULL, false));
    CHECK(snapshot->stash_count == 1 && snapshot->status.unstaged == 1);
    CHECK(run(git, ZIST_GIT_DISCARD_ALL, NULL, NULL, false));
    CHECK(snapshot->status.file_count == 0);
    CHECK(run(git, ZIST_GIT_STASH_POP, "stash@{0}", NULL, false));
    CHECK(snapshot->stash_count == 0);
    CHECK_STR(read_file("work/a b.txt"), "local edit\n");
    write_file("work/scratch.txt", "x\n");
    zist_git_refresh(git);
    settle(git);
    CHECK(run(git, ZIST_GIT_STASH, NULL, NULL, true));
    CHECK(!exists("work/scratch.txt") && snapshot->stash_count == 1);
    CHECK(run(git, ZIST_GIT_STASH_DROP, "stash@{0}", NULL, false));
    CHECK(snapshot->stash_count == 0);
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_STASH_DROP, .text = "stash@{x}"}, &error));

    /* Delete the feature branch after merging it. */
    CHECK(!run(git, ZIST_GIT_DELETE_BRANCH, "feature/one", NULL, false));
    CHECK(run(git, ZIST_GIT_DELETE_BRANCH, "feature/one", NULL, true));
    CHECK(snapshot->branch_count == 2);

    /* Clone into a folder, push from it, then fetch and pull. */
    observer.cloned[0] = '\0';
    CHECK(run(git, ZIST_GIT_CLONE, at("remote.git"), "copy", false));
    CHECK(!strcmp(observer.cloned, at("work/copy")));
    shell("cd '%s/work/copy' && echo upstream > up.txt && git add up.txt && git commit -qm Upstream && git push -q",
          base);
    shell("rm -rf '%s/work/copy'", base);
    CHECK(run(git, ZIST_GIT_FETCH, NULL, NULL, false));
    CHECK(snapshot->status.behind == 1);
    /* A pull that would overwrite a local file fails and keeps the file. */
    write_file("work/up.txt", "mine\n");
    zist_git_refresh(git);
    settle(git);
    CHECK(!run(git, ZIST_GIT_PULL, NULL, NULL, false));
    CHECK_STR(read_file("work/up.txt"), "mine\n");
    CHECK(run(git, ZIST_GIT_DISCARD, "up.txt", NULL, false));
    CHECK(run(git, ZIST_GIT_PULL, NULL, NULL, false));
    CHECK(snapshot->status.behind == 0);
    CHECK_STR(read_file("work/up.txt"), "upstream\n");

    /* A merge conflict, resolved by keeping ours. */
    shell("cd '%s/work' && git switch -qc side && echo side > c.txt && git add c.txt && git commit -qm Side && "
          "git switch -q main && echo main > c.txt && git add c.txt && git commit -qm Main && git merge side",
          base);
    zist_git_refresh(git);
    settle(git);
    CHECK(snapshot->operation == ZIST_GIT_MERGING);
    CHECK(snapshot->status.conflicted == 1);
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_COMMIT, .text = "x"}, &error));
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_DISCARD, .text = "c.txt"}, &error));
    CHECK(run(git, ZIST_GIT_RESOLVE, "c.txt", NULL, false));
    CHECK(snapshot->status.conflicted == 0);
    CHECK_STR(read_file("work/c.txt"), "main\n");
    CHECK(run(git, ZIST_GIT_CONTINUE, NULL, NULL, false));
    CHECK(snapshot->operation == ZIST_GIT_IDLE);
    CHECK(strstr(snapshot->commits[0].subject, "Merge"));

    /* An aborted merge returns the branch to where it was. */
    shell("cd '%s/work' && git switch -qc side2 HEAD~1 && echo s2 > c.txt && git commit -qam S2 && "
          "git switch -q main && echo m2 > c.txt && git commit -qam M2 && git merge side2", base);
    zist_git_refresh(git);
    settle(git);
    CHECK(snapshot->operation == ZIST_GIT_MERGING);
    CHECK(run(git, ZIST_GIT_ABORT, NULL, NULL, false));
    CHECK(snapshot->operation == ZIST_GIT_IDLE && snapshot->status.file_count == 0);

    /* Detached HEAD. */
    shell("cd '%s/work' && git switch -q --detach HEAD~1", base);
    zist_git_refresh(git);
    settle(git);
    CHECK(snapshot->status.detached);
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_PUSH}, &error));
    CHECK(run(git, ZIST_GIT_SWITCH, "main", NULL, false));

    /* A project folder inside the repository uses the repository root. */
    shell("mkdir -p '%s/work/sub/dir'", base);
    write_file("work/sub/dir/f.txt", "f\n");
    zist_git_set_project(git, at("work/sub"));
    settle(git);
    CHECK(zist_git_state(git) == ZIST_GIT_STATE_READY);
    CHECK_STR(snapshot->location.root, at("work"));
    CHECK_STR(snapshot->location.prefix, "sub/");
    CHECK(file_named(git, "sub/dir/f.txt"));

    /* A linked worktree. */
    shell("cd '%s/work' && git worktree add -q '%s/wt' -b wt-branch", base, base);
    zist_git_set_project(git, at("wt"));
    settle(git);
    CHECK(zist_git_state(git) == ZIST_GIT_STATE_READY && snapshot->location.worktree);
    CHECK_STR(snapshot->status.branch, "wt-branch");
    zist_git_set_project(git, at("work"));
    settle(git);
    CHECK(!snapshot->location.worktree);

    /* A project switch cancels the old repository's open output; another request is rejected while Git is busy. */
    write_file("work/queued.txt", "keep untracked\n");
    zist_git_refresh(git);
    CHECK(settle(git));
    CHECK(file_named(git, "queued.txt") && file_named(git, "queued.txt")->kind == ZIST_GIT_UNTRACKED);
    CHECK(zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_SHOW_DIFF, .text = "a b.txt"}, &error));
    CHECK(zist_git_output(git)->loading);
    CHECK(!zist_git_request(git, &(Zist_GitRequest){.action = ZIST_GIT_STAGE, .text = "queued.txt"}, &error));
    CHECK(error && strstr(error, "busy"));
    zist_git_set_project(git, at("wt"));
    CHECK(!zist_git_output(git)->loading && !zist_git_output(git)->title);
    CHECK(settle(git));
    CHECK_STR(snapshot->status.branch, "wt-branch");
    zist_git_set_project(git, at("work"));
    CHECK(settle(git));
    CHECK(file_named(git, "queued.txt") && file_named(git, "queued.txt")->kind == ZIST_GIT_UNTRACKED);

    CHECK(run(git, ZIST_GIT_REMOTE_REMOVE, "origin", NULL, false));
    CHECK(snapshot->remote_count == 0);
    zist_git_destroy(git);
}

static void test_submodule_workflow(void)
{
    /* inner <- middle (submodule inner) <- top (submodule middle) */
    shell("mkdir -p '%s/s' && cd '%s/s' && git init -q inner && cd inner && echo i > i.txt && git add . && "
          "git commit -qm Inner", base, base);
    shell("cd '%s/s' && git init -q middle && cd middle && echo m > m.txt && git add . && git commit -qm Middle && "
          "git submodule add -q '%s/s/inner' inner && git commit -qm 'Add inner'", base, base);
    shell("cd '%s/s' && git init -q top && cd top && echo t > t.txt && git add . && git commit -qm Top", base);
    Observer observer = {0};
    Zist_Git *git = zist_git_create(&(Zist_GitCallbacks){.changed = on_changed, .worktree_changed = on_worktree,
                                                         .context = &observer});
    zist_git_set_project(git, at("s/top"));
    settle(git);
    const Zist_GitSnapshot *snapshot = zist_git_snapshot(git);
    CHECK(zist_git_state(git) == ZIST_GIT_STATE_READY && snapshot->submodule_count == 0);

    /* Add a submodule, then initialize its nested submodule. */
    CHECK(run(git, ZIST_GIT_SUBMODULE_ADD, at("s/middle"), "deps/middle", false));
    CHECK(snapshot->submodule_count == 2);
    int middle = submodule_index(git, "deps/middle");
    int inner = submodule_index(git, "deps/middle/inner");
    CHECK(middle >= 0 && inner >= 0);
    if (middle < 0 || inner < 0) {
        zist_git_destroy(git);
        return;
    }
    CHECK(snapshot->submodules[middle].state == ZIST_GIT_SUBMODULE_CLEAN);
    CHECK_STR(snapshot->submodules[middle].url, at("s/middle"));
    CHECK_STR(snapshot->submodules[middle].branch, "main");
    CHECK(snapshot->submodules[inner].state == ZIST_GIT_SUBMODULE_UNINITIALIZED);
    CHECK(snapshot->submodules[inner].parent == middle && snapshot->submodules[inner].depth == 1);
    CHECK(snapshot->submodules[inner].recorded != NULL);
    CHECK(!zist_git_enter_submodule(git, "deps/middle/inner"));
    CHECK(run(git, ZIST_GIT_SUBMODULE_UPDATE, "deps/middle/inner", NULL, true));
    inner = submodule_index(git, "deps/middle/inner");
    CHECK(inner >= 0 && snapshot->submodules[inner].state == ZIST_GIT_SUBMODULE_CLEAN);
    CHECK(inner >= 0 && snapshot->submodules[inner].detached);
    CHECK(inner >= 0 && snapshot->submodules[inner].url && strstr(snapshot->submodules[inner].url, "inner"));
    CHECK(snapshot->status.staged == 2);
    CHECK(run(git, ZIST_GIT_COMMIT, "Add middle", NULL, false));

    /* Untracked content in the nested submodule is reported on it. */
    write_file("s/top/deps/middle/inner/scratch.txt", "x\n");
    zist_git_refresh(git);
    settle(git);
    inner = submodule_index(git, "deps/middle/inner");
    middle = submodule_index(git, "deps/middle");
    CHECK(inner >= 0 && snapshot->submodules[inner].untracked);
    CHECK(middle >= 0 && snapshot->submodules[middle].untracked && !snapshot->submodules[middle].modified);
    shell("rm '%s/s/top/deps/middle/inner/scratch.txt'", base);

    /* A new commit inside the submodule changes its revision, and the gitlink can be staged and committed. */
    shell("cd '%s/s/top/deps/middle' && echo more >> m.txt && git commit -qam More", base);
    zist_git_refresh(git);
    settle(git);
    middle = submodule_index(git, "deps/middle");
    CHECK(middle >= 0 && snapshot->submodules[middle].state == ZIST_GIT_SUBMODULE_CHANGED);
    CHECK(middle >= 0 && snapshot->submodules[middle].checked_out && snapshot->submodules[middle].recorded &&
          strcmp(snapshot->submodules[middle].checked_out, snapshot->submodules[middle].recorded));
    const Zist_GitFile *link = file_named(git, "deps/middle");
    CHECK(link && link->submodule && link->submodule_commit);
    CHECK(run(git, ZIST_GIT_SHOW_SUBMODULE, "deps/middle", NULL, false));
    CHECK(strstr(zist_git_output(git)->text, "more"));
    CHECK(run(git, ZIST_GIT_STAGE, "deps/middle", NULL, false));
    CHECK(file_named(git, "deps/middle") && file_named(git, "deps/middle")->staged == 'M');
    CHECK(run(git, ZIST_GIT_COMMIT, "Bump middle", NULL, false));
    middle = submodule_index(git, "deps/middle");
    CHECK(middle >= 0 && snapshot->submodules[middle].state == ZIST_GIT_SUBMODULE_CLEAN);

    /* Open the submodule as the selected repository, then return. */
    CHECK(zist_git_enter_submodule(git, "deps/middle"));
    settle(git);
    size_t depth = 0;
    const char *const *trail = zist_git_trail(git, &depth);
    CHECK(depth == 1 && !strcmp(trail[0], "deps/middle"));
    CHECK_STR(snapshot->location.root, at("s/top/deps/middle"));
    CHECK_STR(snapshot->location.superproject, at("s/top"));
    CHECK(snapshot->submodule_count == 1);
    CHECK_STR(snapshot->submodules[0].path, "inner");
    write_file("s/top/deps/middle/m.txt", "changed in submodule\n");
    zist_git_refresh(git);
    settle(git);
    CHECK(run(git, ZIST_GIT_STAGE, "m.txt", NULL, false));
    CHECK(run(git, ZIST_GIT_COMMIT, "From Zist", NULL, false));
    CHECK_STR(snapshot->commits[0].subject, "From Zist");
    zist_git_leave_submodule(git);
    settle(git);
    zist_git_trail(git, &depth);
    CHECK(depth == 0);
    CHECK_STR(snapshot->location.root, at("s/top"));
    CHECK(file_named(git, "deps/middle") && file_named(git, "deps/middle")->submodule_commit);

    /* Update returns it to the recorded commit; sync, deinitialize, initialize, and remove. */
    CHECK(run(git, ZIST_GIT_SUBMODULE_UPDATE, "deps/middle", NULL, false));
    middle = submodule_index(git, "deps/middle");
    CHECK(middle >= 0 && snapshot->submodules[middle].state == ZIST_GIT_SUBMODULE_CLEAN);
    CHECK(run(git, ZIST_GIT_SUBMODULE_SYNC, "deps/middle", NULL, false));
    CHECK(run(git, ZIST_GIT_SUBMODULE_SYNC, NULL, NULL, false));
    CHECK(run(git, ZIST_GIT_SUBMODULE_DEINIT, "deps/middle", NULL, false));
    middle = submodule_index(git, "deps/middle");
    CHECK(middle >= 0 && snapshot->submodules[middle].state == ZIST_GIT_SUBMODULE_UNINITIALIZED);
    CHECK(!exists("s/top/deps/middle/m.txt"));
    CHECK(submodule_index(git, "deps/middle/inner") < 0);
    CHECK(run(git, ZIST_GIT_SUBMODULE_UPDATE_ALL, NULL, NULL, false));
    inner = submodule_index(git, "deps/middle/inner");
    CHECK(inner >= 0 && snapshot->submodules[inner].state == ZIST_GIT_SUBMODULE_CLEAN);
    CHECK(exists("s/top/deps/middle/inner/i.txt"));
    CHECK(run(git, ZIST_GIT_SUBMODULE_REMOVE, "deps/middle", NULL, false));
    CHECK(snapshot->submodule_count == 0);
    CHECK(file_named(git, "deps/middle") && file_named(git, "deps/middle")->staged == 'D');
    CHECK(run(git, ZIST_GIT_COMMIT, "Remove middle", NULL, false));
    zist_git_destroy(git);
}

#endif

int main(void)
{
    test_status();
    test_lists();
    test_submodules();
    test_location_and_text();
#ifndef _WIN32
    uv_fs_t request;
    if (uv_fs_mkdtemp(NULL, &request, "/tmp/zist-git-XXXXXX", NULL) < 0) {
        uv_fs_req_cleanup(&request);
        fputs("could not create a temporary folder\n", stderr);
        return 1;
    }
    char *real = realpath(request.path, NULL);
    snprintf(base, sizeof(base), "%s", real ? real : request.path);
    free(real);
    uv_fs_req_cleanup(&request);
    /* An isolated Git configuration keeps the user's settings out of the results. */
    char config[600];
    snprintf(config, sizeof(config), "%s/gitconfig", base);
    FILE *file = fopen(config, "wb");
    if (file) {
        fputs("[user]\n\tname = Zist Test\n\temail = test@example.com\n[init]\n\tdefaultBranch = main\n"
              "[protocol \"file\"]\n\tallow = always\n[advice]\n\tdetachedHead = false\n[pull]\n\trebase = false\n"
              "[commit]\n\tgpgSign = false\n", file);
        fclose(file);
    }
    setenv("GIT_CONFIG_GLOBAL", config, 1);
    setenv("GIT_CONFIG_NOSYSTEM", "1", 1);
    test_process();
    test_repository();
    test_submodule_workflow();
    uv_run(uv_default_loop(), UV_RUN_DEFAULT);
    if (!failures) shell("rm -rf '%s'", base);
    else fprintf(stderr, "test repositories kept in %s\n", base);
#endif
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("git tests passed");
    return 0;
}
