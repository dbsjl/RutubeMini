#include "rutube_playback_service.hpp"

#include <cstdio>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace pspapp {
namespace {

bool validId(const std::string &id) {
    if (id.size() != 32) return false;
    for (unsigned char c : id) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

nlohmann::json parseBody(const HttpResponse &response) {
    if (!response.spilled()) return nlohmann::json::parse(response.body);
    std::FILE *file = std::fopen(response.bodyPath.c_str(), "rb");
    if (!file) throw std::runtime_error("Cannot open response spill file");
    try {
        auto value = nlohmann::json::parse(file);
        std::fclose(file);
        return value;
    } catch (...) {
        std::fclose(file);
        throw;
    }
}

RutubeMediaKind classify(const std::string &formatId, const std::string &url) {
    const auto query = url.find_first_of("?#");
    const std::string path = url.substr(0, query);
    auto endsWith = [&](const char *suffix) {
        const std::string value(suffix);
        return path.size() >= value.size() &&
               path.compare(path.size() - value.size(), value.size(), value) == 0;
    };

    // Some balancer URLs are opaque CDN paths without a file extension. In
    // that case the format key is the only reliable container hint.
    if (endsWith(".m3u8") || formatId.find("hls") != std::string::npos)
        return RutubeMediaKind::Hls;
    if (endsWith(".f4m") || formatId.find("f4m") != std::string::npos)
        return RutubeMediaKind::F4m;
    if (endsWith(".mp4") || formatId.find("mp4") != std::string::npos)
        return RutubeMediaKind::ProgressiveMp4;
    return RutubeMediaKind::Unknown;
}

} // namespace

Result<RutubePlaybackOptions> RutubePlaybackService::resolve(const std::string &videoId) {
    if (!validId(videoId)) {
        return Result<RutubePlaybackOptions>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});
    }

    // Undocumented public endpoint. Keep all assumptions isolated here.
    const std::string url = "https://rutube.ru/api/play/options/" + videoId +
                            "/?format=json&no_404=true&mq=all";
    auto response = http_.get(url, ErrorOperation::PreparePlayback);
    if (!response) return Result<RutubePlaybackOptions>::failure(response.error);

    try {
        const auto root = parseBody(response.value);
        if (!root.is_object()) throw std::runtime_error("Invalid options object");
        auto detail = root.find("detail");
        if (detail != root.end() && detail->is_object() &&
            detail->value("type", std::string()) == "blocking_rule") {
            return Result<RutubePlaybackOptions>::failure(
                {ErrorDomain::Playback, ErrorKind::ApiRejected, ErrorOperation::PreparePlayback});
        }

        auto balancer = root.find("video_balancer");
        if (balancer == root.end() || !balancer->is_object())
            throw std::runtime_error("Missing video_balancer");

        RutubePlaybackOptions options;
        options.videoId = videoId;
        for (auto it = balancer->begin(); it != balancer->end(); ++it) {
            if (!it.value().is_string()) continue;
            const std::string mediaUrl = it.value().get<std::string>();
            if (mediaUrl.rfind("https://", 0) != 0) continue;
            options.candidates.push_back({it.key(), mediaUrl, classify(it.key(), mediaUrl)});
        }
        if (options.candidates.empty()) throw std::runtime_error("No supported media candidates");
        return {std::move(options), {}};
    } catch (const std::bad_alloc &) {
        return Result<RutubePlaybackOptions>::failure(
            {ErrorDomain::Api, ErrorKind::OutOfMemory, ErrorOperation::PreparePlayback});
    } catch (...) {
        return Result<RutubePlaybackOptions>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});
    }
}

} // namespace pspapp
