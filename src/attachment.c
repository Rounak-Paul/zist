#include "attachment.h"
#include "project.h"

#include <uv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define MODE_TYPE _S_IFMT
#define MODE_FILE _S_IFREG
#else
#define MODE_TYPE S_IFMT
#define MODE_FILE S_IFREG
#endif

/** A growable UTF-8 buffer for composing agent text. */
typedef struct {
    char *data;
    size_t length, capacity;
    bool failed;
} Buffer;

/** Append bytes, remembering an allocation failure so callers check once at the end. */
static void buffer_append(Buffer *buffer, const char *bytes, size_t length)
{
    if (buffer->failed) return;
    if (buffer->length + length + 1 > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 1024;
        while (capacity < buffer->length + length + 1) capacity *= 2;
        char *data = realloc(buffer->data, capacity);
        if (!data) {
            buffer->failed = true;
            return;
        }
        buffer->data = data;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->length, bytes, length);
    buffer->length += length;
    buffer->data[buffer->length] = '\0';
}

/** Append a NUL-terminated string. */
static void buffer_text(Buffer *buffer, const char *text)
{
    buffer_append(buffer, text, strlen(text));
}

/** Append an attribute value, replacing double quotes so the attribute stays well formed. */
static void buffer_attribute(Buffer *buffer, const char *text)
{
    for (const char *quote; (quote = strchr(text, '"')); text = quote + 1) {
        buffer_append(buffer, text, (size_t)(quote - text));
        buffer_append(buffer, "'", 1);
    }
    buffer_text(buffer, text);
}

/** Copy a string. */
static char *copy_text(const char *text)
{
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/**
 * Read at most limit bytes of a regular file, NUL-terminated.
 * @param size Receives the whole file's size.
 */
static char *read_prefix(const char *path, size_t limit, size_t *length, uint64_t *size, const char **error)
{
    *error = "The file could not be read";
    uv_fs_t request;
    int fd = uv_fs_open(NULL, &request, path, UV_FS_O_RDONLY, 0, NULL);
    uv_fs_req_cleanup(&request);
    if (fd < 0) return NULL;
    char *data = NULL;
    int stat = uv_fs_fstat(NULL, &request, fd, NULL);
    bool regular = stat >= 0 && (request.statbuf.st_mode & MODE_TYPE) == MODE_FILE;
    *size = stat >= 0 ? request.statbuf.st_size : 0;
    uv_fs_req_cleanup(&request);
    if (!regular) *error = "Only files can be attached";
    else data = malloc(limit + 1);
    size_t total = 0;
    while (data && total < limit) {
        uv_buf_t buffer = uv_buf_init(data + total, (unsigned int)(limit - total));
        int count = uv_fs_read(NULL, &request, fd, &buffer, 1, (int64_t)total, NULL);
        uv_fs_req_cleanup(&request);
        if (count < 0) {
            free(data);
            data = NULL;
        } else if (count == 0) {
            break;
        } else {
            total += (size_t)count;
        }
    }
    uv_fs_close(NULL, &request, fd, NULL);
    uv_fs_req_cleanup(&request);
    if (!data) return NULL;
    data[total] = '\0';
    *length = total;
    *error = NULL;
    return data;
}

/** Identify an image format from its leading bytes; returns its MIME type or NULL. */
static const char *sniff_image(const unsigned char *bytes, size_t length)
{
    if (length >= 8 && !memcmp(bytes, "\x89PNG\r\n\x1a\n", 8)) return "image/png";
    if (length >= 3 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF) return "image/jpeg";
    if (length >= 6 && (!memcmp(bytes, "GIF87a", 6) || !memcmp(bytes, "GIF89a", 6))) return "image/gif";
    if (length >= 12 && !memcmp(bytes, "RIFF", 4) && !memcmp(bytes + 8, "WEBP", 4)) return "image/webp";
    return NULL;
}

/** Report whether text holds exactly length bytes of valid UTF-8 with no NUL. */
static bool is_text(const char *text, size_t length)
{
    return strlen(text) == length && zist_project_valid_utf8(text);
}

bool zist_attachment_open(Zist_Attachment *attachment, const char *path, const char **error)
{
    *attachment = (Zist_Attachment){0};
    size_t length;
    uint64_t size;
    char *head = path && *path ? read_prefix(path, ZIST_ATTACHMENT_TEXT_LIMIT, &length, &size, error) : NULL;
    if (!head) {
        if (!path || !*path) *error = "The file could not be read";
        return false;
    }
    const char *media_type = sniff_image((const unsigned char *)head, length);
    Zist_AttachmentKind kind = ZIST_ATTACHMENT_FILE;
    if (media_type && size <= ZIST_ATTACHMENT_IMAGE_LIMIT) kind = ZIST_ATTACHMENT_IMAGE;
    else if (!media_type && size <= ZIST_ATTACHMENT_TEXT_LIMIT && is_text(head, length)) kind = ZIST_ATTACHMENT_TEXT;
    free(head);
    *attachment = (Zist_Attachment){.path = copy_text(path), .name = copy_text(zist_project_basename(path)),
                                    .media_type = media_type, .kind = kind, .size = size};
    if (!attachment->path || !attachment->name) {
        zist_attachment_release(attachment);
        *error = "Out of memory";
        return false;
    }
    *error = NULL;
    return true;
}

bool zist_attachment_copy(Zist_Attachment *destination, const Zist_Attachment *source)
{
    *destination = *source;
    destination->path = copy_text(source->path);
    destination->name = copy_text(source->name);
    if (destination->path && destination->name) return true;
    zist_attachment_release(destination);
    return false;
}

void zist_attachment_release(Zist_Attachment *attachment)
{
    free(attachment->path);
    free(attachment->name);
    *attachment = (Zist_Attachment){0};
}

void zist_attachment_format_size(uint64_t size, char *out, size_t capacity)
{
    if (size < 1024) snprintf(out, capacity, "%u B", (unsigned)size);
    else if (size < 1024 * 1024) snprintf(out, capacity, "%u KB", (unsigned)((size + 512) / 1024));
    else if (size < 1024ull * 1024 * 1024) snprintf(out, capacity, "%.1f MB", (double)size / (1024.0 * 1024.0));
    else snprintf(out, capacity, "%.1f GB", (double)size / (1024.0 * 1024.0 * 1024.0));
}

char *zist_attachment_compose(const char *message, const Zist_Attachment *attachments, size_t count)
{
    Buffer buffer = {0};
    buffer_text(&buffer, message ? message : "");
    for (size_t i = 0; i < count; ++i) {
        const Zist_Attachment *attachment = &attachments[i];
        buffer_text(&buffer, buffer.length ? "\n\n<attachment name=\"" : "<attachment name=\"");
        buffer_attribute(&buffer, attachment->name);
        buffer_text(&buffer, "\" path=\"");
        buffer_attribute(&buffer, attachment->path);
        buffer_text(&buffer, "\">");
        char *content = NULL;
        if (attachment->kind == ZIST_ATTACHMENT_TEXT) {
            size_t length;
            uint64_t size;
            const char *error;
            content = read_prefix(attachment->path, ZIST_ATTACHMENT_TEXT_LIMIT, &length, &size, &error);
            if (content && (size > ZIST_ATTACHMENT_TEXT_LIMIT || !is_text(content, length))) {
                free(content);
                content = NULL;
            }
        }
        if (content) {
            buffer_text(&buffer, "\n");
            buffer_text(&buffer, content);
            buffer_text(&buffer, content[0] && content[strlen(content) - 1] == '\n' ? "" : "\n");
        } else if (attachment->kind == ZIST_ATTACHMENT_IMAGE) {
            buffer_text(&buffer, "Attached as an image. If you cannot see it, open it from the path.");
        } else {
            buffer_text(&buffer, "Not inlined. Read it from the path if you need it.");
        }
        free(content);
        buffer_text(&buffer, "</attachment>");
    }
    if (!buffer.failed && !buffer.data) buffer_text(&buffer, "");
    if (!buffer.failed) return buffer.data;
    free(buffer.data);
    return NULL;
}

char *zist_attachment_base64(const char *path, size_t limit, const char **error)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t length;
    uint64_t size;
    char *data = read_prefix(path, limit, &length, &size, error);
    if (!data) return NULL;
    if (size > limit) {
        free(data);
        *error = "The file is too large to send";
        return NULL;
    }
    char *out = malloc((length + 2) / 3 * 4 + 1);
    if (!out) {
        free(data);
        *error = "Out of memory";
        return NULL;
    }
    const unsigned char *in = (const unsigned char *)data;
    size_t o = 0;
    for (size_t i = 0; i < length; i += 3) {
        uint32_t chunk = (uint32_t)in[i] << 16 | (i + 1 < length ? (uint32_t)in[i + 1] << 8 : 0) |
                         (i + 2 < length ? in[i + 2] : 0);
        out[o++] = alphabet[chunk >> 18 & 63];
        out[o++] = alphabet[chunk >> 12 & 63];
        out[o++] = i + 1 < length ? alphabet[chunk >> 6 & 63] : '=';
        out[o++] = i + 2 < length ? alphabet[chunk & 63] : '=';
    }
    out[o] = '\0';
    free(data);
    *error = NULL;
    return out;
}
