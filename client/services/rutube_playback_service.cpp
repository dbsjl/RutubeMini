#include "rutube_playback_service.hpp"
#include "rutube_hls.hpp"

#include <cstdio>
#include <stdexcept>
#include <cctype>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#if defined(__PSP__)
#include <wili_log.h>
#else
#define WLOG_I(...) ((void)0)
#define WLOG_E(...) ((void)0)
#endif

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
    std::string normalizedFormat = formatId;
    std::transform(normalizedFormat.begin(), normalizedFormat.end(), normalizedFormat.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string path = url.substr(0, url.find_first_of("?#"));
    std::transform(path.begin(), path.end(), path.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    auto endsWith = [&](const char *suffix) {
        const std::string value(suffix);
        return path.size() >= value.size() &&
               path.compare(path.size() - value.size(), value.size(), value) == 0;
    };

    // Some balancer URLs are opaque CDN paths without a file extension. In
    // that case the format key is the only reliable container hint.
    if (endsWith(".m3u8") || normalizedFormat.find("hls") != std::string::npos ||
        normalizedFormat.find("m3u8") != std::string::npos)
        return RutubeMediaKind::Hls;
    if (endsWith(".f4m") || normalizedFormat.find("f4m") != std::string::npos)
        return RutubeMediaKind::F4m;
    if (endsWith(".mp4") || normalizedFormat.find("mp4") != std::string::npos)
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
    WLOG_I(WLC_CLIENT, "RUTUBE_DIAG options_request video_id_valid=1");
    auto response = http_.get(url, ErrorOperation::PreparePlayback);
    if (!response) {
        WLOG_E(WLC_CLIENT, "RUTUBE_DIAG options_http_failed domain=%d kind=%d raw=%d",
               static_cast<int>(response.error.domain), static_cast<int>(response.error.kind),
               response.error.rawCode);
        return Result<RutubePlaybackOptions>::failure(response.error);
    }
    WLOG_I(WLC_CLIENT, "RUTUBE_DIAG options_response spilled=%d bytes=%u",
           response.value.spilled() ? 1 : 0, static_cast<unsigned>(response.value.bodyBytes));

    try {
        const auto root = parseBody(response.value);
        if (!root.is_object()) {
            WLOG_E(WLC_CLIENT, "RUTUBE_DIAG options_root_invalid type=%s", root.type_name());
            throw std::runtime_error("Invalid options object");
        }
        std::string rootKeys;
        for (auto it = root.begin(); it != root.end(); ++it) {
            if (!rootKeys.empty()) rootKeys += ",";
            if (rootKeys.size() + it.key().size() > 180) break;
            rootKeys += it.key();
        }
        WLOG_I(WLC_CLIENT, "RUTUBE_DIAG options_root_keys=%s", rootKeys.c_str());
        auto detail = root.find("detail");
        if (detail != root.end() && detail->is_object() &&
            detail->value("type", std::string()) == "blocking_rule") {
            WLOG_E(WLC_CLIENT, "RUTUBE_DIAG options_blocked detail_type=blocking_rule");
            return Result<RutubePlaybackOptions>::failure(
                {ErrorDomain::Playback, ErrorKind::ApiRejected, ErrorOperation::PreparePlayback});
        }

        auto balancer = root.find("video_balancer");
        if (balancer == root.end() || !balancer->is_object()) {
            WLOG_E(WLC_CLIENT, "RUTUBE_DIAG balancer_missing present=%d type=%s",
                   balancer != root.end() ? 1 : 0,
                   balancer != root.end() ? balancer->type_name() : "absent");
            throw std::runtime_error("Missing video_balancer");
        }

        unsigned fields = 0, strings = 0, secureUrls = 0, protocolRelative = 0;

        RutubePlaybackOptions options;
        options.videoId = videoId;
        for (auto it = balancer->begin(); it != balancer->end(); ++it) {
            ++fields;
            if (!it.value().is_string()) continue;
            ++strings;
            std::string mediaUrl = it.value().get<std::string>();
            if (mediaUrl.rfind("//", 0) == 0) {
                mediaUrl = "https:" + mediaUrl;
                ++protocolRelative;
            }
            if (mediaUrl.rfind("https://", 0) != 0) continue;
            ++secureUrls;
            const auto kind = classify(it.key(), mediaUrl);
            options.candidates.push_back({it.key(), std::move(mediaUrl), kind});
            WLOG_I(WLC_CLIENT, "RUTUBE_DIAG candidate format=%s kind=%d", it.key().c_str(),
                   static_cast<int>(kind));
        }
        WLOG_I(WLC_CLIENT, "RUTUBE_DIAG balancer_summary fields=%u strings=%u https=%u protocol_relative=%u candidates=%u",
               fields, strings, secureUrls, protocolRelative,
               static_cast<unsigned>(options.candidates.size()));
        if (options.candidates.empty()) throw std::runtime_error("No supported media candidates");
        return {std::move(options), {}};
    } catch (const std::bad_alloc &) {
        WLOG_E(WLC_CLIENT, "RUTUBE_DIAG options_parse_failed reason=out_of_memory");
        return Result<RutubePlaybackOptions>::failure(
            {ErrorDomain::Api, ErrorKind::OutOfMemory, ErrorOperation::PreparePlayback});
    } catch (const std::exception &e) {
        WLOG_E(WLC_CLIENT, "RUTUBE_DIAG options_parse_failed reason=%s", e.what());
        return Result<RutubePlaybackOptions>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});
    } catch (...) {
        WLOG_E(WLC_CLIENT, "RUTUBE_DIAG options_parse_failed reason=unknown");
        return Result<RutubePlaybackOptions>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});
    }
}


Result<std::vector<std::string>> RutubePlaybackService::resolveHls(
    const RutubeMediaCandidate &candidate) {
    const auto invalid = [] {
        return Result<std::vector<std::string>>::failure(
            {ErrorDomain::Playback, ErrorKind::InvalidResponse,
             ErrorOperation::PreparePlayback, 0, 0, "rutube_hls_playlist_invalid"});
    };
    if (candidate.kind != RutubeMediaKind::Hls ||
        candidate.url.rfind("https://", 0) != 0) return invalid();

    const auto fetchPlaylist = [&](const std::string &url,
                                   RutubeHlsPlaylist &playlist) -> AppError {
        auto response = http_.get(url, ErrorOperation::PreparePlayback, false);
        if (!response) return response.error;
        std::string body;
        if (response.value.spilled()) {
            if (response.value.bodyBytes == 0 || response.value.bodyBytes > 1024 * 1024)
                return {ErrorDomain::Playback, ErrorKind::InvalidResponse,
                        ErrorOperation::PreparePlayback, 0, 0, "rutube_hls_playlist_size"};
            std::ifstream file(response.value.bodyPath, std::ios::binary);
            if (!file) return {ErrorDomain::Network, ErrorKind::IoFailure,
                               ErrorOperation::PreparePlayback, 0, 0, "rutube_hls_playlist_read"};
            body.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        } else {
            body = response.value.body;
        }
        std::string parseError;
        if (!parseRutubeHlsPlaylist(url, body, playlist, &parseError))
            return {ErrorDomain::Playback, ErrorKind::InvalidResponse,
                    ErrorOperation::PreparePlayback, 0, 0, parseError};
        return {};
    };

    RutubeHlsPlaylist playlist;
    AppError fetchError = fetchPlaylist(candidate.url, playlist);
    if (fetchError) return Result<std::vector<std::string>>::failure(fetchError);

    if (playlist.master) {
        const RutubeHlsVariant *selected = nullptr;
        for (const auto &variant : playlist.variants) {
            if (!selected) { selected = &variant; continue; }
            const bool variantWithin = variant.height > 0 && variant.height <= 480;
            const bool selectedWithin = selected->height > 0 && selected->height <= 480;
            if (variantWithin != selectedWithin) {
                if (variantWithin) selected = &variant;
            } else if (variant.height > 0 && selected->height > 0) {
                if ((variantWithin && variant.height > selected->height) ||
                    (!variantWithin && variant.height < selected->height)) selected = &variant;
            } else if (variant.bandwidth && (!selected->bandwidth ||
                       variant.bandwidth < selected->bandwidth)) {
                selected = &variant;
            }
        }
        if (!selected) return invalid();
        const std::string selectedUrl = selected->url;
        fetchError = fetchPlaylist(selectedUrl, playlist);
        if (fetchError) return Result<std::vector<std::string>>::failure(fetchError);
    }

    if (playlist.master || !playlist.endList || playlist.segments.empty())
        return invalid();
    return {std::move(playlist.segments), {}};
}

} // namespace pspapp
