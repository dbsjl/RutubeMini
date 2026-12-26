#include "../client/services/rutube_playback_service.hpp"
#include "../client/services/rutube_hls.hpp"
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
        response.body = R"({"video_balancer":{"mp4_720":"https://cdn.example/video.mp4?token=x","mp4_480":"https://cdn.example/v/opaque?id=480","hls":"https://cdn.example/index.m3u8","hls_opaque":"https://cdn.example/live/stream?id=1","m3u8":"https://cdn.example/live/opaque?id=2","unknown":"https://cdn.example/file"}})";
        return response;
    });
    auto result = RutubePlaybackService(http).resolve("0123456789abcdef0123456789abcdef");
    assert(result);
    assert(requested.find("/api/play/options/0123456789abcdef0123456789abcdef/") != std::string::npos);
    assert(requested.find("mq=all") != std::string::npos);
    assert(result.value.candidates.size() == 6);
    const auto findKind = [&](const std::string &formatId) {
        for (const auto &candidate : result.value.candidates)
            if (candidate.formatId == formatId) return candidate.kind;
        return RutubeMediaKind::Unknown;
    };
    assert(findKind("mp4_720") == RutubeMediaKind::ProgressiveMp4);
    // Opaque CDN paths have no extension; use the balancer format key.
    assert(findKind("mp4_480") == RutubeMediaKind::ProgressiveMp4);
    assert(findKind("hls") == RutubeMediaKind::Hls);
    assert(findKind("hls_opaque") == RutubeMediaKind::Hls);\n    assert(findKind("m3u8") == RutubeMediaKind::Hls);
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
    RutubeHlsPlaylist playlist;
    std::string playlistError;
    const std::string master =
        "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=854x480\n"
        "../video/480/index.m3u8?sig=x\n";
    assert(parseRutubeHlsPlaylist("https://cdn.example/path/master.m3u8?token=a",
                                  master, playlist, &playlistError));
    assert(playlist.master && playlist.variants.size() == 1);
    assert(playlist.variants[0].url ==
           "https://cdn.example/video/480/index.m3u8?sig=x");
    assert(playlist.variants[0].bandwidth == 800000);
    assert(playlist.variants[0].width == 854 && playlist.variants[0].height == 480);

    const std::string media =
        "#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXTINF:5.0,\nseg0.ts\n"
        "#EXTINF:5.0,\n/sub/seg1.ts?token=z\n#EXT-X-ENDLIST\n";
    assert(parseRutubeHlsPlaylist("https://cdn.example/hls/index.m3u8",
                                  media, playlist, &playlistError));
    assert(!playlist.master && playlist.endList && playlist.segments.size() == 2);
    assert(playlist.segments[0] == "https://cdn.example/hls/seg0.ts");
    assert(playlist.segments[1] == "https://cdn.example/sub/seg1.ts?token=z");
    assert(!parseRutubeHlsPlaylist("https://cdn.example/a.m3u8",
        "#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=key.bin\nseg.ts\n#EXT-X-ENDLIST\n",
        playlist, &playlistError));
    assert(playlistError == "encrypted_hls_not_supported");

    std::vector<std::string> playlistRequests;
    HttpClient hlsHttp([&](const std::string &url, ErrorOperation op) {
        assert(op == ErrorOperation::PreparePlayback);
        playlistRequests.push_back(url);
        HttpResponse response;
        if (url == "https://cdn.example/master.m3u8") {
            response.body =
                "#EXTM3U\n"
                "#EXT-X-STREAM-INF:BANDWIDTH=250000,RESOLUTION=426x240\n"
                "low/index.m3u8\n"
                "#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=854x480\n"
                "high/index.m3u8\n";
        } else if (url == "https://cdn.example/high/index.m3u8") {
            response.body =
                "#EXTM3U\n#EXT-X-TARGETDURATION:6\n"
                "#EXTINF:5.0,\nseg0.ts\n"
                "#EXTINF:5.0,\nseg1.ts\n#EXT-X-ENDLIST\n";
        } else {
            assert(false && "unexpected HLS playlist URL");
        }
        return response;
    });
    RutubeMediaCandidate hlsCandidate{"hls", "https://cdn.example/master.m3u8",
                                      RutubeMediaKind::Hls};
    auto hlsSegments = RutubePlaybackService(hlsHttp).resolveHls(hlsCandidate);
    assert(hlsSegments && hlsSegments.value.size() == 2);
    assert(playlistRequests.size() == 2);
    assert(playlistRequests[1] == "https://cdn.example/high/index.m3u8");
    assert(hlsSegments.value[0] == "https://cdn.example/high/seg0.ts");
    assert(hlsSegments.value[1] == "https://cdn.example/high/seg1.ts");

    std::cout << "rutube playback metadata: PASS\n";
}
