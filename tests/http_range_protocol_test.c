#include "../client/services/http_range_protocol.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    uint64_t first = 0, last = 0, total = 0;
    const char good[] = "bytes 1048576-2097151/8388608";
    assert(psp_http_parse_content_range(good, strlen(good), &first, &last, &total) == 0);
    assert(first == 1048576 && last == 2097151 && total == 8388608);
    assert(psp_http_range_response_valid(206, first, 1, first, last, total));
    assert(!psp_http_range_response_valid(206, 0, 1, first, last, total));
    assert(!psp_http_range_response_valid(206, first, 0, 0, 0, 0));
    assert(psp_http_range_response_valid(200, 0, 0, 0, 0, 0));
    assert(!psp_http_range_response_valid(200, 1024, 0, 0, 0, 0));
    assert(!psp_http_range_response_valid(416, first, 0, 0, 0, 0));

    const char spaced[] = "  bytes 0-0/1\r\n";
    assert(psp_http_parse_content_range(spaced, strlen(spaced), &first, &last, &total) == 0);
    assert(first == 0 && last == 0 && total == 1);

    const char malformed[][48] = {
        "bytes */100", "bytes 2-1/10", "bytes 0-10/10",
        "bytes 0-1/2 trailing", "bytes 0-x/2",
        "bytes 18446744073709551616-9/20", "items 0-1/2"
    };
    for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); ++i)
        assert(psp_http_parse_content_range(malformed[i], strlen(malformed[i]),
                                            &first, &last, &total) < 0);
    puts("HTTP range protocol: PASS");
    return 0;
}
