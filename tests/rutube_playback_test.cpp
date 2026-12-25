#include "../client/services/rutube_playback_service.hpp"
#include <cassert>
#include <iostream>
#include <utility>

namespace pspapp {
HttpClient::HttpClient(Transport transport, PostTransport postTransport)
    : transport_(std::move(transport)), postTransport_(std::move(postTransport)) {}
Result<HttpResponse> HttpClient::get(const std::string &url, ErrorOperation op, bool) const {
    HttpResponse response = transport_(url, op);
    if (response.error) return Result<HttpResponse>::failure(response.error);
    return {std::move(response), {}};
}
} // namespace pspapp

int main() {
    using namespace pspapp;
    std::string requested;
    HttpClient http([&](const std::string &url, ErrorOperation op) {
        requested = url;
        assert(op == ErrorOperation::PreparePlayback);
        HttpResponse response;
        response.body = R"({"video_balancer":{"mp4_720":"https://cdn.example/video.mp4?token=x","mp4_480":"https://cdn.example/v/opaque?id=480","hls":"https://cdn.example/index.m3u8","hls_opaque":"https://cdn.example/live/stream?id=1","unknown":"https://cdn.example/file"}})";
        return response;
    });
    auto result = RutubePlaybackService(http).resolve("0123456789abcdef0123456789abcdef");
    assert(result);
    assert(requested.find("/api/play/options/0123456789abcdef0123456789abcdef/") != std::string::npos);
    assert(requested.find("mq=all") != std::string::npos);
    assert(result.value.candidates.size() == 5);
    const auto findKind = [&](const std::string &formatId) {
        for (const auto &candidate : result.value.candidates)
            if (candidate.formatId == formatId) return candidate.kind;
        return RutubeMediaKind::Unknown;
    };
    assert(findKind("mp4_720") == RutubeMediaKind::ProgressiveMp4);
    // Opaque CDN paths have no extension; use the balancer format key.
    assert(findKind("mp4_480") == RutubeMediaKind::ProgressiveMp4);
    assert(findKind("hls") == RutubeMediaKind::Hls);
    assert(findKind("hls_opaque") == RutubeMediaKind::Hls);
    assert(findKind("unknown") == RutubeMediaKind::Unknown);

    auto invalid = RutubePlaybackService(http).resolve("0123456789abcdef0123456789abcdeg");
    assert(!invalid);

    HttpClient blocked([](const std::string &, ErrorOperation) {
        HttpResponse response;
        response.body = R"({"detail":{"type":"blocking_rule"}})";
        return response;
    });
    auto denied = RutubePlaybackService(blocked).resolve("0123456789abcdef0123456789abcdef");
    assert(!denied && denied.error.kind == ErrorKind::ApiRejected);

    HttpClient malformed([](const std::string &, ErrorOperation) {
        HttpResponse response;
        response.body = R"({"unexpected":true})";
        return response;
    });
    auto bad = RutubePlaybackService(malformed).resolve("0123456789abcdef0123456789abcdef");
    assert(!bad && bad.error.kind == ErrorKind::InvalidResponse);
    std::cout << "rutube playback metadata: PASS\n";
}
