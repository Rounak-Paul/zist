#pragma once

#include <causality.h>

/**
 * Decoded images keyed by absolute path. Files are read and decoded on libuv's thread pool, scaled to fit
 * ZIST_IMAGE_TEXTURE_LIMIT, and uploaded on the UI thread when the default loop is polled. Observers hear when a
 * requested image finishes so views can redraw. PNG, JPEG, GIF (first frame), and BMP decode; other formats fail.
 */
typedef struct Zist_ImageCache Zist_ImageCache;

enum { ZIST_IMAGE_TEXTURE_LIMIT = 2048, ZIST_IMAGE_FILE_LIMIT = 64 * 1024 * 1024 };

typedef enum { ZIST_IMAGE_LOADING, ZIST_IMAGE_READY, ZIST_IMAGE_FAILED } Zist_ImageState;

/** A cache entry's state. image and the size are set only when READY; the size is the texture's. */
typedef struct {
    Zist_ImageState state;
    Ca_Image *image;
    int width, height;
} Zist_ImageInfo;

/** Receive the path of an image that finished loading or failed. The path is borrowed for the call. */
typedef void (*Zist_ImageObserver)(const char *path, void *context);

/** Create an empty cache that uploads textures to instance. */
Zist_ImageCache *zist_image_cache_create(Ca_Instance *instance);

/** Register an observer for finished images. Returns false when it cannot be stored. */
bool zist_image_cache_observe(Zist_ImageCache *cache, Zist_ImageObserver observer, void *context);

/** Return an image's state, starting to load it on first request. Unknown paths report FAILED on error. */
Zist_ImageInfo zist_image_cache_get(Zist_ImageCache *cache, const char *path);

/**
 * Forget every image. Textures are released only after two further zist_image_cache_tick calls, so views that
 * still reference them can rebuild first.
 */
void zist_image_cache_clear(Zist_ImageCache *cache);

/**
 * Release textures retired by zist_image_cache_clear once it is safe. Call once per frame.
 * @return True while images are still decoding.
 */
bool zist_image_cache_tick(Zist_ImageCache *cache);

/**
 * Release the cache and its textures. Loads still in flight are cancelled or discarded when the default loop
 * next runs their completion, which also frees the remaining state.
 */
void zist_image_cache_destroy(Zist_ImageCache *cache);
