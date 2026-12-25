#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pspapp {

struct RutubeHlsVariant {
    std::string url;
    std::uint64_t bandwidth = 0;
    int width = 0;
    int height = 0;
};

struct RutubeHlsPlaylist {
    bool master = false;
    bool endList = false;
    int targetDuration = 0;
    std::vector<RutubeHlsVariant> variants;
    std::vector<std::string> segments;
};

// Parses the VOD subset of RFC 8216 used by RuTube. Relative URLs are resolved
// against the playlist URL. Encryption, byte ranges and initialization maps
// are rejected explicitly rather than silently producing corrupt playback.
bool parseRutubeHlsPlaylist(const std::string &baseUrl, const std::string &body,
                            RutubeHlsPlaylist &out, std::string *error = nullptr);

} // namespace pspapp
