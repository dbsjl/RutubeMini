#pragma once

#include "network.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace pspapp {

// Provider-neutral metadata. The opaque RuTube ID is deliberately not stored
// in VideoCard::bvid: that field is a Bilibili identity used by legacy routes.
struct RutubeVideo {
    std::string id;
    std::string title;
    std::string author;
    std::string thumbnail;
    int durationSeconds = 0;
    uint64_t views = 0;
};

enum class RutubeFeed { Popular, Newest };

struct RutubeSearchRequest {
    std::string keyword;
    unsigned page = 1;
};

struct RutubeSearchPage {
    RutubeSearchRequest request;
    std::vector<RutubeVideo> videos;
    bool hasMore = false;
};

// Read-only search adapter. RuTube's public search endpoint is undocumented;
// response parsing is defensive and playback is intentionally out of scope.
class RutubeSearchService {
  public:
    explicit RutubeSearchService(HttpClient &http = defaultHttpClient()) : http_(http) {}
    Result<RutubeSearchPage> search(const RutubeSearchRequest &request);
    Result<RutubeSearchPage> feed(RutubeFeed feed, unsigned page);

  private:
    HttpClient &http_;
};

} // namespace pspapp
