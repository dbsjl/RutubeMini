#pragma once

#include "network.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace pspapp {

enum class RutubeMediaKind { ProgressiveMp4, Hls, F4m, Unknown };

struct RutubeMediaCandidate {
    std::string formatId;
    std::string url;
    RutubeMediaKind kind = RutubeMediaKind::Unknown;
};

struct RutubePlaybackOptions {
    std::string videoId;
    std::vector<RutubeMediaCandidate> candidates;
};

// Reads public playback metadata only. It never downloads media or bypasses
// access restrictions. The PSP player may use only a verified, seekable MP4.
class RutubePlaybackService {
  public:
    explicit RutubePlaybackService(HttpClient &http = defaultHttpClient()) : http_(http) {}
    Result<RutubePlaybackOptions> resolve(const std::string &videoId);
    Result<std::vector<std::string>> resolveHls(const RutubeMediaCandidate &candidate);

  private:
    HttpClient &http_;
};

} // namespace pspapp
