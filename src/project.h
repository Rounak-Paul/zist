#pragma once

#include <ca_array.h>

typedef enum { ZIST_FILE, ZIST_DIRECTORY, ZIST_LINK } Zist_EntryKind;

typedef struct Zist_ProjectEntry {
    char *path;
    const char *name;
    Zist_EntryKind kind;
    bool expanded, loaded, unreadable;
    Ca_DynArray children;
} Zist_ProjectEntry;

typedef struct {
    char *path;
    char *name;
} Zist_ProjectDocument;

/** A canonical root folder: an open project, or a library such as a flow folder. Only root is required. */
typedef struct {
    char *root;
    Zist_ProjectEntry *tree;
} Zist_Project;

typedef enum { ZIST_INSTRUCTION, ZIST_SKILL } Zist_DocumentKind;

enum { ZIST_DOCUMENT_NAME_LIMIT = 96, ZIST_DOCUMENT_LIMIT = 16384, ZIST_FILE_VIEW_LIMIT = 262144 };

/**
 * Resolve a home folder as a root for Zist's data under .zist, without building a tree.
 * @param directory Folder to use, or NULL for the user's home folder.
 */
bool zist_project_open_home(Zist_Project *home, const char *directory);

/** Open a directory as the project. A null directory means the current working directory. */
bool zist_project_open(Zist_Project *project, const char *directory);

/** Rescan visible folders, preserving expanded branches. */
bool zist_project_refresh(Zist_Project *project);

/** Release project tree storage. */
void zist_project_destroy(Zist_Project *project);

/** Lazily load the children of a project directory once. */
bool zist_project_expand(const Zist_Project *project, Zist_ProjectEntry *entry);

/** Get the last path component, recognizing the separators used by the platform. */
const char *zist_project_basename(const char *path);

/** Compare names case-insensitively for ASCII, then bytewise, for stable folder-style sorting. */
int zist_project_compare_names(const char *a, const char *b);

/** Recognize a Markdown file extension. */
bool zist_project_is_markdown(const char *path);

/** Resolve a regular file within the project and return an owned absolute path. */
char *zist_project_resolve_file(const Zist_Project *project, const char *path);

/** Read a UTF-8 file for the workspace, setting note if it cannot be edited or viewed. */
char *zist_project_read_file(const Zist_Project *project, const char *path, const char **note);

/** Load a bounded project-local raster image as an owned data URL. */
char *zist_project_image_uri(const Zist_Project *project, const char *path);

/** Atomically replace an unchanged file after revalidating its canonical path. */
bool zist_project_save_file(const Zist_Project *project, const char *path, const char *canonical,
                            const char *original, const char *content, const char **error);

/** Validate NUL-terminated UTF-8, rejecting invalid scalar values and incomplete sequences. */
bool zist_project_valid_utf8(const char *text);

/** Check that name is a portable file or folder name without an extension requirement. */
bool zist_project_valid_name(const char *name);

/**
 * List the Markdown documents of one library folder ("instructions" or "skills") under a library root.
 * @param documents Receives Zist_ProjectDocument entries sorted by name; release with zist_project_clear_documents.
 */
bool zist_project_list_documents(const Zist_Project *library, Zist_DocumentKind kind, Ca_DynArray *documents);

/** Release the strings owned by a document list and empty it. */
void zist_project_clear_documents(Ca_DynArray *documents);

/** Report whether path is an existing regular Markdown file directly inside the kind's library folder. */
bool zist_project_is_document(const Zist_Project *project, Zist_DocumentKind kind, const char *path);

/** Load a complete editable document from its library folder, or return NULL and a reason. */
char *zist_project_read_document(const Zist_Project *project, Zist_DocumentKind kind,
                                 const char *path, const char **note);

/** Save a new named document or update an existing path when the original still matches. */
char *zist_project_save_document(const Zist_Project *project, Zist_DocumentKind kind, const char *path,
                                 const char *name, const char *original, const char *content, const char **error);

/** Create a folder directly inside an existing folder of root if absent, keeping it within root. */
bool zist_project_ensure_directory(const Zist_Project *project, const char *path);

/** Read a bounded UTF-8 data file such as a flow document, or NULL when absent, binary, or too large. */
char *zist_project_read_data(const Zist_Project *project, const char *path);

/**
 * Read a UTF-8 data file like zist_project_read_data with a caller-chosen size limit.
 * @param limit Largest accepted file in bytes; a longer file reads as NULL.
 */
char *zist_project_read_data_limited(const Zist_Project *project, const char *path, size_t limit);

/** Atomically replace or create a data file whose parent folder exists within root. */
bool zist_project_write_data(const Zist_Project *project, const char *path, const char *content);
