#include "rutube_hls.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace pspapp {
namespace {

std::string trim(const std::string &s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r");
    return s.substr(first, last - first + 1);
}

bool starts(const std::string &s, const char *prefix) {
    return s.compare(0, std::char_traits<char>::length(prefix), prefix) == 0;
}

std::string resolveUrl(const std::string &base, const std::string &ref) {
    if (starts(ref, "https://") || starts(ref, "http://")) return ref;
    const auto scheme = base.find("://");
    if (scheme == std::string::npos) return {};
    const std::string schemePrefix = base.substr(0, scheme + 3);
    const auto authorityEnd = base.find('/', scheme + 3);
    const std::string authority = authorityEnd == std::string::npos
        ? base.substr(scheme + 3) : base.substr(scheme + 3, authorityEnd - (scheme + 3));
    if (authority.empty()) return {};
    if (starts(ref, "//")) return base.substr(0, scheme + 1) + ref;

    const auto suffixAt = ref.find_first_of("?#");
    const std::string refPath = ref.substr(0, suffixAt);
    const std::string suffix = suffixAt == std::string::npos ? "" : ref.substr(suffixAt);
    std::string combined;
    if (!ref.empty() && ref[0] == '/') {
        combined = refPath;
    } else if (refPath.empty()) {
        const auto baseSuffix = base.find_first_of("?#");
        return base.substr(0, baseSuffix) + suffix;
    } else {
        std::string basePath = authorityEnd == std::string::npos
            ? "/" : base.substr(authorityEnd, base.find_first_of("?#") - authorityEnd);
        const auto slash = basePath.find_last_of('/');
        combined = (slash == std::string::npos ? "/" : basePath.substr(0, slash + 1)) + refPath;
    }

    std::vector<std::string> parts;
    std::size_t pos = 0;
    while (pos <= combined.size()) {
        const auto slash = combined.find('/', pos);
        const auto part = combined.substr(pos, slash == std::string::npos ? slash : slash - pos);
        if (part == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    std::string normalized = "/";
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) normalized += "/";
        normalized += parts[i];
    }
    return schemePrefix + authority + normalized + suffix;
}

std::uint64_t attributeNumber(const std::string &line, const char *key) {
    const std::string needle = std::string(key) + "=";
    auto pos = line.find(needle);
    if (pos == std::string::npos) return 0;
    pos += needle.size();
    auto end = line.find(',', pos);
    const std::string value = line.substr(pos, end == std::string::npos ? end : end - pos);
    char *tail = nullptr;
    const auto parsed = std::strtoull(value.c_str(), &tail, 10);
    return tail && *tail == '\0' ? parsed : 0;
}

} // namespace

bool parseRutubeHlsPlaylist(const std::string &baseUrl, const std::string &body,
                            RutubeHlsPlaylist &out, std::string *error) {
    auto fail = [&](const char *why) { if (error) *error = why; return false; };
    out = {};
    if (body.empty() || body.size() > 1024 * 1024) return fail("playlist_size_invalid");
    if (!starts(body, "#EXTM3U")) return fail("playlist_header_missing");
    bool expectVariant = false;
    RutubeHlsVariant pending;
    std::size_t pos = 0;
    unsigned lines = 0;
    while (pos <= body.size()) {
        const auto end = body.find('\n', pos);
        std::string line = trim(body.substr(pos, end == std::string::npos ? end : end - pos));
        if (line.size() > 4096) return fail("playlist_line_too_long");
        if (!line.empty()) {
            if (++lines > 8192) return fail("playlist_line_limit");
            if (expectVariant && line[0] != '#') {
                pending.url = resolveUrl(baseUrl, line);
                if (pending.url.empty()) return fail("variant_url_invalid");
                out.variants.push_back(pending);
                pending = {};
                expectVariant = false;
                if (out.variants.size() > 64) return fail("variant_limit");
            } else if (starts(line, "#EXT-X-STREAM-INF:")) {
                if (expectVariant) return fail("variant_uri_missing");
                out.master = true;
                const auto attrs = line.substr(18);
                pending.bandwidth = attributeNumber(attrs, "BANDWIDTH");
                const auto r = attrs.find("RESOLUTION=");
                if (r != std::string::npos) {
                    const auto begin = r + 11;
                    const auto x = attrs.find('x', begin);
                    if (x != std::string::npos) {
                        pending.width = std::atoi(attrs.substr(begin, x - begin).c_str());
                        pending.height = std::atoi(attrs.c_str() + x + 1);
                    }
                }
                expectVariant = true;
            } else if (starts(line, "#EXT-X-TARGETDURATION:")) {
                out.targetDuration = std::atoi(line.c_str() + 22);
            } else if (starts(line, "#EXT-X-ENDLIST")) {
                out.endList = true;
            } else if (starts(line, "#EXT-X-KEY:")) {
                if (line.find("METHOD=NONE") == std::string::npos)
                    return fail("encrypted_hls_not_supported");
            } else if (starts(line, "#EXT-X-BYTERANGE:") || starts(line, "#EXT-X-MAP:")) {
                return fail("hls_byte_range_or_map_not_supported");
            } else if (line[0] == '#') {
                // EXTINF, discontinuities and program-date-time do not alter
                // the byte stream. Unknown tags are ignored conservatively.
            } else {
                if (out.master) return fail("master_playlist_missing_variant_tag");
                auto url = resolveUrl(baseUrl, line);
                if (url.empty()) return fail("segment_url_invalid");
                out.segments.push_back(std::move(url));
                if (out.segments.size() > 4096) return fail("segment_limit");
            }
        }
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    if (expectVariant) return fail("variant_uri_missing");
    if (out.master) {
        if (out.variants.empty()) return fail("master_playlist_empty");
    } else {
        if (out.segments.empty()) return fail("media_playlist_empty");
        if (!out.endList) return fail("live_playlist_not_supported");
    }
    return true;
}

} // namespace pspapp
