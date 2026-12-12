#include "image_cache.h"

#include <ca_array.h>
#include <uv.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 16384
#include "stb_image.h"

enum { PIXEL_LIMIT = 64 * 1024 * 1024 };

typedef struct Entry Entry;

/** One image: its path, its texture once ready, and the worker's decoded pixels while loading. */
struct Entry {
    Entry *next;
    Zist_ImageCache *cache;
    char *path;
    Zist_ImageInfo info;
    uv_work_t work;
    unsigned char *pixels;
    int width, height;
    bool orphaned;
};

typedef struct {
    Zist_ImageObserver observe;
    void *context;
} Observer;

struct Zist_ImageCache {
    Ca_Instance *instance;
    Entry *entries, *retired;
    unsigned retired_ticks;
    size_t in_flight;
    Ca_DynArray observers;
    bool destroyed;
};

/** Release an entry's texture, pixels, and storage. */
static void free_entry(Ca_Instance *instance, Entry *entry)
{
    if (entry->info.image && instance) ca_image_destroy(instance, entry->info.image);
    stbi_image_free(entry->pixels);
    free(entry->path);
    free(entry);
}

/** Read a whole file of at most ZIST_IMAGE_FILE_LIMIT bytes with libuv's synchronous calls. */
static unsigned char *read_file(const char *path, size_t *length)
{
    uv_fs_t request;
    int fd = uv_fs_open(NULL, &request, path, UV_FS_O_RDONLY, 0, NULL);
    uv_fs_req_cleanup(&request);
    if (fd < 0) return NULL;
    unsigned char *data = NULL;
    int stat = uv_fs_fstat(NULL, &request, fd, NULL);
    uint64_t size = stat >= 0 ? request.statbuf.st_size : 0;
    uv_fs_req_cleanup(&request);
    if (size > 0 && size <= ZIST_IMAGE_FILE_LIMIT) data = malloc((size_t)size);
    size_t total = 0;
    while (data && total < size) {
        uv_buf_t buffer = uv_buf_init((char *)data + total, (unsigned int)(size - total));
        int count = uv_fs_read(NULL, &request, fd, &buffer, 1, (int64_t)total, NULL);
        uv_fs_req_cleanup(&request);
        if (count <= 0) {
            free(data);
            data = NULL;
        } else {
            total += (size_t)count;
        }
    }
    uv_fs_close(NULL, &request, fd, NULL);
    uv_fs_req_cleanup(&request);
    *length = total;
    return data;
}

/** Average RGBA blocks so the larger side fits limit. Returns new pixels owned by stbi_image_free, or NULL. */
static unsigned char *downscale(const unsigned char *source, int width, int height, int limit,
                                int *out_width, int *out_height)
{
    double scale = (double)(width > height ? width : height) / (double)limit;
    int target_width = (int)((double)width / scale + 0.5), target_height = (int)((double)height / scale + 0.5);
    if (target_width < 1) target_width = 1;
    if (target_height < 1) target_height = 1;
    unsigned char *target = STBI_MALLOC((size_t)target_width * (size_t)target_height * 4);
    if (!target) return NULL;
    for (int y = 0; y < target_height; ++y) {
        int y0 = (int)((int64_t)y * height / target_height);
        int y1 = (int)((int64_t)(y + 1) * height / target_height);
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < target_width; ++x) {
            int x0 = (int)((int64_t)x * width / target_width);
            int x1 = (int)((int64_t)(x + 1) * width / target_width);
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t sum[4] = {0};
            for (int sy = y0; sy < y1; ++sy) {
                const unsigned char *row = source + ((size_t)sy * (size_t)width + (size_t)x0) * 4;
                for (int sx = x0; sx < x1; ++sx, row += 4) {
                    for (int c = 0; c < 4; ++c) sum[c] += row[c];
                }
            }
            uint32_t count = (uint32_t)((y1 - y0) * (x1 - x0));
            unsigned char *pixel = target + ((size_t)y * (size_t)target_width + (size_t)x) * 4;
            for (int c = 0; c < 4; ++c) pixel[c] = (unsigned char)((sum[c] + count / 2) / count);
        }
    }
    *out_width = target_width;
    *out_height = target_height;
    return target;
}

/** Decode an entry's file to RGBA on the thread pool, scaled to the texture limit. */
static void decode(uv_work_t *work)
{
    Entry *entry = work->data;
    size_t length = 0;
    unsigned char *file = read_file(entry->path, &length);
    int width = 0, height = 0, channels = 0;
    bool sized = file && length <= INT32_MAX && stbi_info_from_memory(file, (int)length, &width, &height, &channels) &&
                 width > 0 && height > 0 && (int64_t)width * height <= PIXEL_LIMIT;
    unsigned char *pixels = sized ? stbi_load_from_memory(file, (int)length, &width, &height, &channels, 4) : NULL;
    free(file);
    if (pixels && (width > ZIST_IMAGE_TEXTURE_LIMIT || height > ZIST_IMAGE_TEXTURE_LIMIT)) {
        unsigned char *scaled = downscale(pixels, width, height, ZIST_IMAGE_TEXTURE_LIMIT, &width, &height);
        stbi_image_free(pixels);
        pixels = scaled;
    }
    entry->pixels = pixels;
    entry->width = width;
    entry->height = height;
}

/** Notify every observer that an image finished. */
static void notify(Zist_ImageCache *cache, const char *path)
{
    const Observer *observers = cache->observers.data;
    for (size_t i = 0; i < cache->observers.count; ++i) observers[i].observe(path, observers[i].context);
}

/** Upload decoded pixels on the loop thread, or discard them when the entry was forgotten meanwhile. */
static void decoded(uv_work_t *work, int status)
{
    Entry *entry = work->data;
    Zist_ImageCache *cache = entry->cache;
    --cache->in_flight;
    if (entry->orphaned || cache->destroyed) {
        free_entry(NULL, entry);
        if (cache->destroyed && !cache->in_flight) {
            ca_dyn_array_destroy(&cache->observers);
            free(cache);
        }
        return;
    }
    Ca_Image *image = status == 0 && entry->pixels ?
        ca_image_create(cache->instance, entry->pixels, entry->width, entry->height) : NULL;
    stbi_image_free(entry->pixels);
    entry->pixels = NULL;
    entry->info = image ? (Zist_ImageInfo){.state = ZIST_IMAGE_READY, .image = image, .width = entry->width,
                                           .height = entry->height} :
                          (Zist_ImageInfo){.state = ZIST_IMAGE_FAILED};
    notify(cache, entry->path);
}

Zist_ImageCache *zist_image_cache_create(Ca_Instance *instance)
{
    Zist_ImageCache *cache = calloc(1, sizeof(*cache));
    if (!cache) return NULL;
    cache->instance = instance;
    ca_dyn_array_init(&cache->observers, sizeof(Observer));
    return cache;
}

bool zist_image_cache_observe(Zist_ImageCache *cache, Zist_ImageObserver observer, void *context)
{
    Observer entry = {.observe = observer, .context = context};
    return observer && ca_dyn_array_push(&cache->observers, &entry);
}

Zist_ImageInfo zist_image_cache_get(Zist_ImageCache *cache, const char *path)
{
    if (!path || !*path) return (Zist_ImageInfo){.state = ZIST_IMAGE_FAILED};
    for (Entry *entry = cache->entries; entry; entry = entry->next) {
        if (!strcmp(entry->path, path)) return entry->info;
    }
    Entry *entry = calloc(1, sizeof(*entry));
    size_t size = strlen(path) + 1;
    char *copy = entry ? malloc(size) : NULL;
    if (!copy) {
        free(entry);
        return (Zist_ImageInfo){.state = ZIST_IMAGE_FAILED};
    }
    memcpy(copy, path, size);
    *entry = (Entry){.next = cache->entries, .cache = cache, .path = copy, .info = {.state = ZIST_IMAGE_LOADING}};
    entry->work.data = entry;
    cache->entries = entry;
    if (uv_queue_work(uv_default_loop(), &entry->work, decode, decoded) == 0) {
        ++cache->in_flight;
    } else {
        entry->info.state = ZIST_IMAGE_FAILED;
    }
    return entry->info;
}

void zist_image_cache_clear(Zist_ImageCache *cache)
{
    while (cache->entries) {
        Entry *entry = cache->entries;
        cache->entries = entry->next;
        if (entry->info.state == ZIST_IMAGE_LOADING) {
            entry->orphaned = true;
        } else {
            entry->next = cache->retired;
            cache->retired = entry;
        }
    }
    cache->retired_ticks = 0;
}

bool zist_image_cache_tick(Zist_ImageCache *cache)
{
    if (cache->retired && ++cache->retired_ticks >= 2) {
        while (cache->retired) {
            Entry *entry = cache->retired;
            cache->retired = entry->next;
            free_entry(cache->instance, entry);
        }
    }
    return cache->in_flight > 0;
}

void zist_image_cache_destroy(Zist_ImageCache *cache)
{
    if (!cache) return;
    for (Entry *entry = cache->entries, *next; entry; entry = next) {
        next = entry->next;
        if (entry->info.state == ZIST_IMAGE_LOADING) {
            entry->orphaned = true;
            uv_cancel((uv_req_t *)&entry->work);
        } else {
            free_entry(cache->instance, entry);
        }
    }
    for (Entry *entry = cache->retired, *next; entry; entry = next) {
        next = entry->next;
        free_entry(cache->instance, entry);
    }
    cache->entries = cache->retired = NULL;
    cache->destroyed = true;
    if (!cache->in_flight) {
        ca_dyn_array_destroy(&cache->observers);
        free(cache);
    }
}
