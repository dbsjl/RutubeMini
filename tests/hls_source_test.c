#include "hls_source.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail_download;
static int download_calls;

static int fake_download(const char *url, const char *path, size_t max_bytes,
                         const char *referer, volatile int *cancelled) {
    const char *body = NULL;
    ++download_calls;
    assert(max_bytes == 16u * 1024u * 1024u);
    assert(strcmp(referer, "https://rutube.ru/") == 0);
    if (*cancelled || fail_download) return -1;
    if (strcmp(url, "https://example.test/one.ts") == 0) body = "abc";
    else if (strcmp(url, "https://example.test/two.ts") == 0) body = "DEFG";
    else return -1;
    FILE *file = fopen(path, "wb");
    if (!file) return -1;
    size_t n = strlen(body);
    int ok = fwrite(body, 1, n, file) == n;
    if (fclose(file) != 0) ok = 0;
    return ok ? 0 : -1;
}

int main(void) {
    const char *segments[] = {
        "https://example.test/one.ts",
        "https://example.test/two.ts"
    };
    const char *path = "build/host-tests/hls-source-test.ts";
    HlsSource *source = hls_source_create(segments, 2, "https://rutube.ru/",
                                           path, fake_download);
    assert(source);
    const PspVideoSource *video = hls_source_video(source);
    assert(video && video->size == -1 && video->read_at);

    char buffer[16] = {0};
    assert(video->read_at(video->opaque, 0, buffer, 2) == 2);
    assert(memcmp(buffer, "ab", 2) == 0);
    assert(video->read_at(video->opaque, 2, buffer + 2, 4) == 4);
    assert(memcmp(buffer, "abcDEF", 6) == 0);
    assert(download_calls == 2);
    assert(video->read_at(video->opaque, 6, buffer + 6, 8) == 1);
    assert(buffer[6] == 'G');
    assert(video->read_at(video->opaque, 7, buffer, 1) == 0);
    assert(video->read_at(video->opaque, 0, buffer, 1) < 0);
    hls_source_destroy(source);
    assert(fopen(path, "rb") == NULL);

    download_calls = 0;
    fail_download = 1;
    source = hls_source_create(segments, 2, "https://rutube.ru/", path, fake_download);
    assert(source);
    video = hls_source_video(source);
    assert(video->read_at(video->opaque, 0, buffer, 1) < 0);
    assert(download_calls == 1);
    hls_source_destroy(source);
    fail_download = 0;

    source = hls_source_create(segments, 2, "https://rutube.ru/", path, fake_download);
    assert(source);
    video = hls_source_video(source);
    video->cancel(video->opaque);
    assert(video->read_at(video->opaque, 0, buffer, 1) < 0);
    hls_source_destroy(source);

    const char *bad[] = {"http://example.test/insecure.ts"};
    assert(hls_source_create(bad, 1, "https://rutube.ru/", path, fake_download) == NULL);
    puts("HLS sequential source, segment boundaries, EOF, cancellation and failure: PASS");
    return 0;
}
