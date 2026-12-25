#include "../client/services/vk_video_service.hpp"
#include <cassert>
#include <iostream>
#include <string>
#include <utility>

namespace pspapp {
HttpClient::HttpClient(Transport transport, PostTransport postTransport)
    : transport_(std::move(transport)), postTransport_(std::move(postTransport)) {}
Result<HttpResponse> HttpClient::post(const std::string &url, const std::string &body,
                                      ErrorOperation op) const {
    HttpResponse response = postTransport_(url, body, op);
    if (response.error) return Result<HttpResponse>::failure(response.error);
    return {std::move(response), {}};
}
} // namespace pspapp

int main() {
    using namespace pspapp;
    unsigned calls = 0;
    HttpClient http({}, [&](const std::string &url, const std::string &body, ErrorOperation op) {
        ++calls;
        assert(url == (calls == 1
            ? "https://api.vk.com/method/video.search"
            : "https://api.vk.com/method/video.get"));
        assert(body.find("access_token=test-token") != std::string::npos);
        assert(body.find("v=5.199") != std::string::npos);
        HttpResponse response;
        if (calls == 1) {
            assert(op == ErrorOperation::Search);
            assert(body.find("q=hello%20world") != std::string::npos);
            response.body = R"({"response":{"count":1,"items":[{"owner_id":-42,"id":1234,"access_key":"key123","title":"Sample video","duration":125,"views":99,"image":[{"url":"https://img.example/s.jpg","width":320,"height":180},{"url":"https://img.example/l.jpg","width":640,"height":360}]}]}})";
        } else {
            assert(op == ErrorOperation::PreparePlayback);
            assert(body.find("videos=-42_1234_key123") != std::string::npos);
            response.body = R"({"response":{"items":[{"owner_id":-42,"id":1234,"files":{"mp4_240":"https://cdn.example/240.mp4","mp4_360":"https://cdn.example/360.mp4","hls":"https://cdn.example/index.m3u8"}}]}})";
        }
        return response;
    });

    VkVideoService service(http);
    auto search = service.search("hello world", 0, "test-token");
    assert(search && search.value.videos.size() == 1);
    assert(search.value.total == 1 && !search.value.hasMore);
    const auto &video = search.value.videos.front();
    assert(video.ownerId == -42 && video.videoId == 1234);
    assert(video.accessKey == "key123");
    assert(video.title == "Sample video");
    assert(video.thumbnail == "https://img.example/l.jpg");
    assert(video.durationSeconds == 125 && video.views == 99);

    auto streams = service.resolve(video, "test-token");
    assert(streams && streams.value.size() == 2);
    assert(streams.value[0].quality == 360);
    assert(streams.value[0].url.find(".mp4") != std::string::npos);
    assert(streams.value[1].quality == 240);
    assert(calls == 2);

    auto noToken = service.search("query", 0, "");
    assert(!noToken);
    std::cout << "vk video provider: PASS\n";
}
