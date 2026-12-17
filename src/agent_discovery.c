#include "agent_discovery.h"
#include "agent_internal.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>

typedef wchar_t PathChar;
#define PATH_TEXT(value) L##value
#define path_length wcslen
#define path_find wcschr
#define PATH_LIST_SEPARATOR L';'
#define PATH_SEPARATOR L'\\'
#else
#include <sys/stat.h>
#include <unistd.h>

typedef char PathChar;
#define PATH_TEXT(value) value
#define path_length strlen
#define path_find strchr
#define PATH_LIST_SEPARATOR ':'
#define PATH_SEPARATOR '/'
#endif

typedef struct {
    const char *name;
    const PathChar *command;
    const Zist_AgentDriver *driver;
    Zist_AgentProvider provider;
} AgentProvider;

static const AgentProvider providers[] = {
    {"Codex", PATH_TEXT("codex"), &zist_codex_driver, ZIST_PROVIDER_CODEX},
    {"Claude Code", PATH_TEXT("claude"), &zist_claude_driver, ZIST_PROVIDER_CLAUDE},
    {"Cursor CLI", PATH_TEXT("cursor-agent"), &zist_cursor_driver, ZIST_PROVIDER_CURSOR},
};

/** Check for an executable file at path, following normal OS link resolution. */
static bool is_executable(const PathChar *path)
{
#ifdef _WIN32
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat info;
    return stat(path, &info) == 0 && S_ISREG(info.st_mode) && access(path, X_OK) == 0;
#endif
}

/** Check directory, a path slice of the given length, for a CLI command. */
static char *find_command(const PathChar *directory, size_t length, const PathChar *command)
{
#ifdef _WIN32
    static const PathChar extensions[][sizeof(L".exe") / sizeof(PathChar)] = {
        L".exe", L".cmd", L".bat", L".com"
    };
    if (length >= 2 && directory[0] == L'"' && directory[length - 1] == L'"') {
        ++directory;
        length -= 2;
    }
    bool drive = length >= 3 && directory[1] == L':' &&
                 (directory[2] == L'\\' || directory[2] == L'/');
    bool unc = length >= 2 && ((directory[0] == L'\\' && directory[1] == L'\\') ||
                              (directory[0] == L'/' && directory[1] == L'/'));
    if (!drive && !unc) return NULL;
    bool needs_separator = directory[length - 1] != L'\\' && directory[length - 1] != L'/';
#else
    static const PathChar extensions[][1] = {""};
    if (length == 0 || directory[0] != '/') return NULL;
    bool needs_separator = directory[length - 1] != '/';
#endif

    size_t command_offset = length + needs_separator;
    size_t command_length = path_length(command);
    size_t prefix_length = command_offset + command_length;
    PathChar *candidate = malloc(prefix_length * sizeof(*candidate) + sizeof(extensions[0]));
    if (!candidate) return NULL;

    memcpy(candidate, directory, length * sizeof(*candidate));
    if (needs_separator) candidate[length] = PATH_SEPARATOR;
    memcpy(candidate + command_offset, command, command_length * sizeof(*candidate));

    bool found = false;
    for (size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); ++i) {
        memcpy(candidate + prefix_length, extensions[i], sizeof(extensions[i]));
        if (is_executable(candidate)) {
            found = true;
            break;
        }
    }
    if (!found) {
        free(candidate);
        return NULL;
    }
#ifdef _WIN32
    int bytes = WideCharToMultiByte(CP_UTF8, 0, candidate, -1, NULL, 0, NULL, NULL);
    char *executable = bytes > 0 ? malloc((size_t)bytes) : NULL;
    if (executable && !WideCharToMultiByte(CP_UTF8, 0, candidate, -1, executable, bytes, NULL, NULL)) {
        free(executable);
        executable = NULL;
    }
    free(candidate);
    return executable;
#else
    return candidate;
#endif
}

/** Search each absolute directory in a platform-delimited PATH list. */
static char *search_path(const PathChar *path, const PathChar *command)
{
    while (path) {
        const PathChar *end = path_find(path, PATH_LIST_SEPARATOR);
        char *executable = find_command(path, end ? (size_t)(end - path) : path_length(path), command);
        if (executable) return executable;
        path = end ? end + 1 : NULL;
    }
    return NULL;
}

/** Check for command in the user's standard per-user installation directories. */
static char *search_user_directories(const PathChar *command)
{
#ifdef _WIN32
    static const struct {
        const wchar_t *variable;
        const wchar_t *directory;
    } locations[] = {
        {L"USERPROFILE", L"\\.local\\bin"},
        {L"LOCALAPPDATA", L"\\Microsoft\\WinGet\\Links"},
        {L"APPDATA", L"\\npm"},
        {L"LOCALAPPDATA", L"\\cursor-agent"},
    };
    for (size_t i = 0; i < sizeof(locations) / sizeof(locations[0]); ++i) {
        DWORD size = GetEnvironmentVariableW(locations[i].variable, NULL, 0);
        if (!size) continue;
        size_t suffix_length = wcslen(locations[i].directory);
        wchar_t *directory = malloc(((size_t)size + suffix_length) * sizeof(*directory));
        if (!directory) return NULL;
        DWORD length = GetEnvironmentVariableW(locations[i].variable, directory, size);
        char *executable = NULL;
        if (length && length < size) {
            memcpy(directory + length, locations[i].directory, suffix_length * sizeof(*directory));
            executable = find_command(directory, length + suffix_length, command);
        }
        free(directory);
        if (executable) return executable;
    }
    return NULL;
#else
    const char *home = getenv("HOME");
    if (!home || home[0] != '/') return NULL;

    const char suffix[] = "/.local/bin";
    size_t length = strlen(home);
    char *directory = malloc(length + sizeof(suffix));
    if (!directory) return NULL;
    memcpy(directory, home, length);
    memcpy(directory + length, suffix, sizeof(suffix));
    char *executable = find_command(directory, length + sizeof(suffix) - 1, command);
    free(directory);
    return executable;
#endif
}

/** Search PATH, per-user, and platform installation directories for one command. */
static char *locate_command(const PathChar *command, const PathChar *path)
{
    char *executable = search_path(path, command);
    if (!executable) executable = search_user_directories(command);
#ifndef _WIN32
    if (!executable) executable = search_path(
#ifdef __APPLE__
        "/opt/homebrew/bin:/Applications/ChatGPT.app/Contents/Resources/codex-cli/CodexCLI.app/Contents/MacOS:"
#endif
        "/usr/local/bin:/usr/bin", command);
#endif
    return executable;
}

/** Report whether an executable belongs to Cursor, going by the folder it is installed in. */
static bool installed_by_cursor(const char *executable)
{
#ifdef _WIN32
    return strstr(executable, "cursor") != NULL;
#else
    char *resolved = realpath(executable, NULL);
    bool cursor = resolved && strstr(resolved, "cursor");
    free(resolved);
    return cursor;
#endif
}

/** Find a provider's CLI. Cursor's is also installed as plain `agent`, which counts only when it is Cursor's. */
static char *locate(const AgentProvider *provider, const PathChar *path)
{
    char *executable = locate_command(provider->command, path);
    if (executable || provider->provider != ZIST_PROVIDER_CURSOR) return executable;
    executable = locate_command(PATH_TEXT("agent"), path);
    if (!executable || installed_by_cursor(executable)) return executable;
    free(executable);
    return NULL;
}

/** Visit installed providers, optionally only the requested one, and return the match count. */
static size_t discover(const AgentProvider *only, Zist_AgentVisitor visitor, void *context)
{
#ifdef _WIN32
    DWORD path_size = GetEnvironmentVariableW(L"PATH", NULL, 0);
    wchar_t *path = path_size ? malloc((size_t)path_size * sizeof(*path)) : NULL;
    if (path) {
        DWORD length = GetEnvironmentVariableW(L"PATH", path, path_size);
        if (!length || length >= path_size) path[0] = L'\0';
    }
#else
    const char *path = getenv("PATH");
#endif

    size_t count = 0;
    for (size_t i = 0; i < sizeof(providers) / sizeof(providers[0]); ++i) {
        const AgentProvider *provider = &providers[i];
        if (only && only != provider) continue;
        char *executable = locate(provider, path);
        if (executable) {
            if (visitor) visitor(provider->name, executable, provider->driver, context);
            free(executable);
            ++count;
        }
    }
#ifdef _WIN32
    free(path);
#endif
    return count;
}

size_t zist_discover_agents(Zist_AgentVisitor visitor, void *context)
{
    return discover(NULL, visitor, context);
}

/** Copy the first visited executable path into the caller's result. */
static void keep_executable(const char *name, const char *executable, const Zist_AgentDriver *driver, void *context)
{
    (void)name;
    Zist_AgentLocation *location = context;
    char *copy = zist_agent_copy(executable);
    if (!copy) return;
    free(location->executable);
    location->executable = copy;
    location->driver = driver;
}

bool zist_locate_agent(Zist_AgentProvider provider, Zist_AgentLocation *location)
{
    *location = (Zist_AgentLocation){0};
    for (size_t i = 0; i < sizeof(providers) / sizeof(providers[0]); ++i) {
        if (providers[i].provider == provider) discover(&providers[i], keep_executable, location);
    }
    return location->executable != NULL;
}

Zist_AgentProvider zist_fallback_provider(Zist_AgentProvider provider)
{
    for (int i = 0; i < ZIST_PROVIDER_COUNT; ++i) {
        Zist_AgentLocation location;
        if (i == (int)provider || !zist_locate_agent((Zist_AgentProvider)i, &location)) continue;
        free(location.executable);
        return (Zist_AgentProvider)i;
    }
    return ZIST_PROVIDER_COUNT;
}
