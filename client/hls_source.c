#include "hls_source.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HLS_SEGMENT_LIMIT (16u * 1024u * 1024u)
#define HLS_URL_LIMIT 4096u
#define HLS_REFERER_LIMIT 256u
#define HLS_PATH_LIMIT 128u

struct HlsSource {
    char **segments;
    int count;
    int index;
    int failed;
    FILE *file;
    char path[HLS_PATH_LIMIT];
    char referer[HLS_REFERER_LIMIT];
    long long offset;
    volatile int cancelled;
    HlsSourceDownload download;
    PspVideoSource video;
};

static int hls_read_at(void *opaque, int64_t offset, void *buffer, int bytes) {
    HlsSource *source = (HlsSource *)opaque;
    if (!source || (!buffer && bytes) || bytes < 0 || offset != source->offset ||
        source->cancelled || source->failed) return -1;
    if (bytes == 0) return 0;

    int copied = 0;
    while (copied < bytes && source->index < source->count) {
        if (source->cancelled) return copied ? copied : -1;
        if (!source->file) {
            remove(source->path);
            if (source->download(source->segments[source->index], source->path,
                                 HLS_SEGMENT_LIMIT, source->referer,
                                 &source->cancelled) < 0 || source->cancelled) {
                remove(source->path);
                source->failed = 1;
                return copied ? copied : -1;
            }
            source->file = fopen(source->path, "rb");
            if (!source->file) {
                remove(source->path);
                source->failed = 1;
                return copied ? copied : -1;
            }
        }

        size_t n = fread((unsigned char *)buffer + copied, 1,
                         (size_t)(bytes - copied), source->file);
        if (n) {
            copied += (int)n;
            source->offset += (long long)n;
            continue;
        }
        if (ferror(source->file)) {
            source->failed = 1;
            return copied ? copied : -1;
        }
        fclose(source->file);
        source->file = NULL;
        remove(source->path);
        ++source->index;
    }
    return copied;
}

static void hls_source_cancel_callback(void *opaque) {
    hls_source_cancel((HlsSource *)opaque);
}

HlsSource *hls_source_create(const char *const *segments, int count, const char *referer,
                             const char *temporary_path, HlsSourceDownload download) {
    if (!segments || count < 1 || count > 4096 || !referer || !referer[0] ||
        strlen(referer) >= HLS_REFERER_LIMIT || !temporary_path ||
        !temporary_path[0] || strlen(temporary_path) >= HLS_PATH_LIMIT || !download)
        return NULL;

    HlsSource *source = (HlsSource *)calloc(1, sizeof(*source));
    if (!source) return NULL;
    source->segments = (char **)calloc((size_t)count, sizeof(*source->segments));
    if (!source->segments) { free(source); return NULL; }
    source->count = count;
    source->download = download;
    snprintf(source->path, sizeof(source->path), "%s", temporary_path);
    snprintf(source->referer, sizeof(source->referer), "%s", referer);

    for (int i = 0; i < count; ++i) {
        if (!segments[i] || strncmp(segments[i], "https://", 8) != 0 ||
            strlen(segments[i]) >= HLS_URL_LIMIT) {
            hls_source_destroy(source);
            return NULL;
        }
        source->segments[i] = (char *)malloc(strlen(segments[i]) + 1);
        if (!source->segments[i]) {
            hls_source_destroy(source);
            return NULL;
        }
        strcpy(source->segments[i], segments[i]);
    }
    source->video = (PspVideoSource){source, -1, hls_read_at,
                                     hls_source_cancel_callback, NULL, NULL};
    return source;
}

const PspVideoSource *hls_source_video(HlsSource *source) {
    return source ? &source->video : NULL;
}

void hls_source_cancel(HlsSource *source) {
    if (source) source->cancelled = 1;
}

void hls_source_destroy(HlsSource *source) {
    if (!source) return;
    source->cancelled = 1;
    if (source->file) fclose(source->file);
    remove(source->path);
    for (int i = 0; i < source->count; ++i) free(source->segments[i]);
    free(source->segments);
    free(source);
}
