#ifndef PSP_HTTP_RANGE_PROTOCOL_H
#define PSP_HTTP_RANGE_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/* Strictly parse a satisfied byte Content-Range: "bytes first-last/total".
 * Returns 0 on success and -1 for malformed, truncated, or overflowing input. */
static inline int psp_http_parse_content_range(const char *value, size_t length,
                                               uint64_t *first, uint64_t *last,
                                               uint64_t *total) {
    if (!value || !first || !last || !total) return -1;
    size_t i = 0;
    while (i < length && (value[i] == ' ' || value[i] == '\t')) ++i;
    if (length - i < 7 || value[i++] != 'b' || value[i++] != 'y' ||
        value[i++] != 't' || value[i++] != 'e' || value[i++] != 's' ||
        value[i++] != ' ') return -1;
    uint64_t parts[3] = {0, 0, 0};
    for (int part = 0; part < 3; ++part) {
        size_t digits = 0;
        while (i < length && value[i] >= '0' && value[i] <= '9') {
            unsigned digit = (unsigned)(value[i++] - '0');
            if (parts[part] > (UINT64_MAX - digit) / 10) return -1;
            parts[part] = parts[part] * 10 + digit;
            ++digits;
        }
        if (!digits) return -1;
        if (part == 0 ? (i >= length || value[i++] != '-') :
            part == 1 ? (i >= length || value[i++] != '/') : 0) return -1;
    }
    while (i < length && (value[i] == ' ' || value[i] == '\t' ||
                           value[i] == '\r' || value[i] == '\n')) ++i;
    if (i != length || parts[1] < parts[0] || parts[2] <= parts[1]) return -1;
    *first = parts[0]; *last = parts[1]; *total = parts[2];
    return 0;
}

/* A 200 response is a valid range fallback only for the initial request.
 * A 206 response must carry an exact matching Content-Range. */
static inline int psp_http_range_response_valid(long status, uint64_t requested,
                                                int has_content_range,
                                                uint64_t first, uint64_t last,
                                                uint64_t total) {
    if (status == 200) return requested == 0 && !has_content_range;
    if (status != 206 || !has_content_range) return 0;
    return first == requested && last >= first && total > last;
}

#endif
