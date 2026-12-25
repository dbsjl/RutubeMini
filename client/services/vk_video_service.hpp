#pragma once

#include "network.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace pspapp {

struct VkVideo {
    int64_t ownerId = 0;
    int64_t videoId = 0;
    std::string accessKey;
    std::string title;
    std::string author;
    std::string thumbnail;
    int durationSeconds = 0;
    uint64_t views = 0;
};

struct VkVideoSearchPage {
    std::vector<VkVideo> videos;
    unsigned total = 0;
    bool hasMore = false;
};

struct VkVideoStream {
    unsigned quality = 0;
    std::string url;
};

// Uses the documented VK API. A user access token is required by video.search
// and video.get; callers must obtain it through VK's supported authorization
// flow. Tokens are sent in POST bodies and are never logged by this service.
class VkVideoService {
  public:
    explicit VkVideoService(HttpClient &http = defaultHttpClient()) : http_(http) {}

    Result<VkVideoSearchPage> search(const std::string &query, unsigned offset,
                                     const std::string &userAccessToken);
    Result<std::vector<VkVideoStream>> resolve(const VkVideo &video,
                                               const std::string &userAccessToken);

  private:
    HttpClient &http_;
};

} // namespace pspapp
