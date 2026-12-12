#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Files attached to a chat message. Images travel natively to the agents that read the message; small UTF-8
 * text files are inlined into the message; anything else is listed by absolute path for the agents' tools.
 */
typedef enum {
    ZIST_ATTACHMENT_IMAGE,  /* PNG, JPEG, GIF, or WebP within ZIST_ATTACHMENT_IMAGE_LIMIT, sent natively. */
    ZIST_ATTACHMENT_TEXT,   /* UTF-8 text within ZIST_ATTACHMENT_TEXT_LIMIT, inlined into the message. */
    ZIST_ATTACHMENT_FILE,   /* Any other file, referenced by path. */
} Zist_AttachmentKind;

enum {
    ZIST_ATTACHMENT_COUNT_LIMIT = 10,
    ZIST_ATTACHMENT_IMAGE_LIMIT = 15 * 1024 * 1024 / 4,  /* Base64 stays within the providers' 5 MiB cap. */
    ZIST_ATTACHMENT_TEXT_LIMIT = 128 * 1024,
};

/**
 * One attached file. Strings are owned. media_type is static and set for every recognized image, including one
 * too large to send natively, which then has kind FILE.
 */
typedef struct {
    char *path, *name;
    const char *media_type;
    Zist_AttachmentKind kind;
    uint64_t size;
} Zist_Attachment;

/**
 * Inspect a regular file and classify it by its contents.
 * @param path  Absolute UTF-8 path.
 * @param error Receives a static reason when the file cannot be attached.
 */
bool zist_attachment_open(Zist_Attachment *attachment, const char *path, const char **error);

/** Deep-copy an attachment. Returns false on allocation failure, leaving destination empty. */
bool zist_attachment_copy(Zist_Attachment *destination, const Zist_Attachment *source);

/** Release an attachment's strings and empty it. */
void zist_attachment_release(Zist_Attachment *attachment);

/** Format a file size for display, such as "820 B", "14 KB", or "2.4 MB". */
void zist_attachment_format_size(uint64_t size, char *out, size_t capacity);

/**
 * Compose the text an agent receives: the message followed by every attachment, inlining text files.
 * @return Owned UTF-8 text, or NULL on allocation failure.
 */
char *zist_attachment_compose(const char *message, const Zist_Attachment *attachments, size_t count);

/**
 * Read a file of at most limit bytes and return it base64-encoded, or NULL with a static reason.
 */
char *zist_attachment_base64(const char *path, size_t limit, const char **error);
