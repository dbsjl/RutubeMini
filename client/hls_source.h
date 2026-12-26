#ifndef PSP_HLS_SOURCE_H
#define PSP_HLS_SOURCE_H

#include "psp_video.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HlsSource HlsSource;
typedef int (*HlsSourceDownload)(const char *url, const char *path, size_t max_bytes,
                                 const char *referer, volatile int *cancelled);

HlsSource *hls_source_create(const char *const *segments, int count, const char *referer,
                             const char *temporary_path, HlsSourceDownload download);
const PspVideoSource *hls_source_video(HlsSource *source);
void hls_source_cancel(HlsSource *source);
void hls_source_destroy(HlsSource *source);

#ifdef __cplusplus
}
#endif
#endif
