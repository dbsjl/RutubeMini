#include "vk_video_service.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace pspapp {
namespace {

constexpr const char *kApiUrl = "https://api.vk.com/method/";
constexpr const char *kApiVersion = "5.199";

std::string encode(const std::string &value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3);
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

std::string requestBody(const std::string &token, const std::string &params) {
    return params + "&access_token=" + encode(token) + "&v=" + kApiVersion;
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

std::string stringField(const nlohmann::json &item, const char *key) {
    auto it = item.find(key);
    if (it == item.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    if (it->is_number_integer() || it->is_number_unsigned()) return it->dump();
    return {};
}

int64_t signedField(const nlohmann::json &item, const char *key) {
    auto it = item.find(key);
    if (it == item.end() || !it->is_number_integer()) return 0;
    return it->get<int64_t>();
}

uint64_t unsignedField(const nlohmann::json &item, const char *key) {
    auto it = item.find(key);
    if (it == item.end() || it->is_null()) return 0;
    if (it->is_number_unsigned()) return it->get<uint64_t>();
    if (it->is_number_integer()) {
        const auto value = it->get<int64_t>();
        return value > 0 ? static_cast<uint64_t>(value) : 0;
    }
    return 0;
}

std::string thumbnailField(const nlohmann::json &item) {
    auto images = item.find("image");
    if (images == item.end() || !images->is_array()) return {};
    std::string best;
    unsigned bestArea = 0;
    for (const auto &image : *images) {
        if (!image.is_object()) continue;
        const std::string url = stringField(image, "url");
        if (url.rfind("https://", 0) != 0) continue;
        const unsigned width = static_cast<unsigned>(std::max<int64_t>(0, signedField(image, "width")));
        const unsigned height = static_cast<unsigned>(std::max<int64_t>(0, signedField(image, "height")));
        const unsigned area = width * height;
        if (best.empty() || area >= bestArea) {
            best = url;
            bestArea = area;
        }
    }
    return best;
}

Result<nlohmann::json> call(HttpClient &http, const std::string &method,
                            const std::string &params, const std::string &token,
                            ErrorOperation operation) {
    if (token.empty())
        return Result<nlohmann::json>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, operation});
    auto response = http.post(std::string(kApiUrl) + method,
                              requestBody(token, params), operation);
    if (!response) return Result<nlohmann::json>::failure(response.error);
    try {
        auto root = parseBody(response.value);
        if (!root.is_object()) throw std::runtime_error("Invalid VK API response");
        auto error = root.find("error");
        if (error != root.end()) {
            // Do not include the server's message: it can contain request data.
            return Result<nlohmann::json>::failure(
                {ErrorDomain::Api, ErrorKind::ApiRejected, operation});
        }
        auto result = root.find("response");
        if (result == root.end() || !result->is_object())
            throw std::runtime_error("VK API response field missing");
        return {*result, {}};
    } catch (const std::bad_alloc &) {
        return Result<nlohmann::json>::failure(
            {ErrorDomain::Api, ErrorKind::OutOfMemory, operation});
    } catch (...) {
        return Result<nlohmann::json>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, operation});
    }
}

std::string videoIdentity(const VkVideo &video) {
    std::string identity = std::to_string(video.ownerId) + "_" + std::to_string(video.videoId);
    if (!video.accessKey.empty()) identity += "_" + video.accessKey;
    return identity;
}

} // namespace

Result<VkVideoSearchPage> VkVideoService::search(const std::string &query, unsigned offset,
                                                  const std::string &userAccessToken) {
    if (query.empty() || query.size() > 512 || offset > 1000000 || userAccessToken.empty())
        return Result<VkVideoSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::Search});

    const std::string params = "q=" + encode(query) + "&sort=2&adult=0&filters=vk"
                               "&count=20&offset=" + std::to_string(offset) + "&extended=1";
    auto result = call(http_, "video.search", params, userAccessToken, ErrorOperation::Search);
    if (!result) return Result<VkVideoSearchPage>::failure(result.error);

    try {
        auto items = result.value.find("items");
        if (items == result.value.end() || !items->is_array())
            throw std::runtime_error("VK search items missing");

        VkVideoSearchPage page;
        page.total = static_cast<unsigned>(std::min<uint64_t>(
            unsignedField(result.value, "count"), 0xffffffffu));
        page.videos.reserve(std::min<size_t>(items->size(), 20));
        for (const auto &item : *items) {
            if (!item.is_object()) continue;
            VkVideo video;
            video.ownerId = signedField(item, "owner_id");
            video.videoId = signedField(item, "id");
            video.accessKey = stringField(item, "access_key");
            video.title = stringField(item, "title");
            video.author = stringField(item, "user_name");
            if (video.author.empty()) video.author = stringField(item, "owner_name");
            video.thumbnail = thumbnailField(item);
            video.durationSeconds = static_cast<int>(std::min<int64_t>(
                signedField(item, "duration"), 2147483647));
            video.views = unsignedField(item, "views");
            if (video.ownerId == 0 || video.videoId <= 0 || video.title.empty()) continue;
            page.videos.push_back(std::move(video));
        }
        page.hasMore = offset + page.videos.size() < page.total;
        return {std::move(page), {}};
    } catch (const std::bad_alloc &) {
        return Result<VkVideoSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::OutOfMemory, ErrorOperation::Search});
    } catch (...) {
        return Result<VkVideoSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::Search});
    }
}

Result<std::vector<VkVideoStream>> VkVideoService::resolve(
    const VkVideo &video, const std::string &userAccessToken) {
    if (video.ownerId == 0 || video.videoId <= 0 || userAccessToken.empty())
        return Result<std::vector<VkVideoStream>>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});

    const std::string params = "videos=" + encode(videoIdentity(video));
    auto result = call(http_, "video.get", params, userAccessToken,
                       ErrorOperation::PreparePlayback);
    if (!result) return Result<std::vector<VkVideoStream>>::failure(result.error);

    try {
        auto items = result.value.find("items");
        if (items == result.value.end() || !items->is_array() || items->empty() ||
            !items->front().is_object())
            throw std::runtime_error("VK video details missing");
        auto files = items->front().find("files");
        if (files == items->front().end() || !files->is_object())
            return Result<std::vector<VkVideoStream>>::failure(
                {ErrorDomain::Playback, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});

        static const unsigned qualities[] = {480, 360, 240, 720, 1080, 1440, 2160};
        std::vector<VkVideoStream> streams;
        for (unsigned quality : qualities) {
            const std::string key = "mp4_" + std::to_string(quality);
            const std::string mediaUrl = stringField(*files, key.c_str());
            if (mediaUrl.rfind("https://", 0) == 0)
                streams.push_back({quality, mediaUrl});
        }
        if (streams.empty())
            return Result<std::vector<VkVideoStream>>::failure(
                {ErrorDomain::Playback, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});
        return {std::move(streams), {}};
    } catch (const std::bad_alloc &) {
        return Result<std::vector<VkVideoStream>>::failure(
            {ErrorDomain::Api, ErrorKind::OutOfMemory, ErrorOperation::PreparePlayback});
    } catch (...) {
        return Result<std::vector<VkVideoStream>>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::PreparePlayback});
    }
}

} // namespace pspapp
