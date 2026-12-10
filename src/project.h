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

typedef struct {
    char *root;
    Zist_ProjectEntry *tree;
    Ca_DynArray instructions, skills;
} Zist_Project;

typedef enum { ZIST_INSTRUCTION, ZIST_SKILL } Zist_DocumentKind;

enum { ZIST_DOCUMENT_NAME_LIMIT = 96, ZIST_DOCUMENT_LIMIT = 16384, ZIST_FILE_VIEW_LIMIT = 262144 };

/** Open a directory as the project. A null directory means the current working directory. */
bool zist_project_open(Zist_Project *project, const char *directory);

/** Rescan project documents and visible folders, preserving expanded branches. */
bool zist_project_refresh(Zist_Project *project);

/** Release project tree and catalog storage. */
void zist_project_destroy(Zist_Project *project);

/** Lazily load the children of a project directory once. */
bool zist_project_expand(const Zist_Project *project, Zist_ProjectEntry *entry);

/** Get the last path component, recognizing the separators used by the platform. */
const char *zist_project_basename(const char *path);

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

/** Load a complete editable document from its Zist library, or return NULL and a reason. */
char *zist_project_read_document(const Zist_Project *project, Zist_DocumentKind kind,
                                 const char *path, const char **note);

/** Save a new named document or update an existing path when the original still matches. */
char *zist_project_save_document(const Zist_Project *project, Zist_DocumentKind kind, const char *path,
                                 const char *name, const char *original, const char *content, const char **error);
