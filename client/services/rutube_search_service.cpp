#include "rutube_search_service.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <stdexcept>

namespace pspapp {
namespace {

bool validVideoId(const std::string &id) {
    if (id.size() != 32) return false;
    for (unsigned char c : id) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

std::string encodeQuery(const std::string &value) {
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

std::string stringField(const nlohmann::json &item,
                        std::initializer_list<const char *> names) {
    for (const char *name : names) {
        auto it = item.find(name);
        if (it == item.end() || it->is_null()) continue;
        if (it->is_string()) return it->get<std::string>();
        if (it->is_number_integer() || it->is_number_unsigned())
            return it->dump();
    }
    return {};
}

uint64_t unsignedField(const nlohmann::json &item,
                       std::initializer_list<const char *> names) {
    for (const char *name : names) {
        auto it = item.find(name);
        if (it == item.end() || it->is_null()) continue;
        if (it->is_number_unsigned()) return it->get<uint64_t>();
        if (it->is_number_integer()) {
            const auto value = it->get<int64_t>();
            return value > 0 ? static_cast<uint64_t>(value) : 0;
        }
        if (it->is_string()) {
            try { return static_cast<uint64_t>(std::stoull(it->get<std::string>())); }
            catch (...) { return 0; }
        }
    }
    return 0;
}

int durationField(const nlohmann::json &item) {
    auto it = item.find("duration");
    if (it == item.end() || it->is_null()) return 0;
    if (it->is_number()) return std::max(0, it->get<int>());
    if (!it->is_string()) return 0;
    const std::string text = it->get<std::string>();
    int total = 0, part = 0;
    bool digit = false;
    for (unsigned char c : text) {
        if (std::isdigit(c)) {
            digit = true;
            if (part < 1000000) part = part * 10 + (c - '0');
        } else if (c == ':') {
            total = total * 60 + part;
            part = 0;
        }
    }
    return digit ? std::max(0, total * 60 + part) : 0;
}

std::string authorField(const nlohmann::json &item) {
    std::string author = stringField(item, {"author", "author_name", "username", "channel_title"});
    if (!author.empty()) return author;
    for (const char *key : {"author", "owner", "channel"}) {
        auto it = item.find(key);
        if (it != item.end() && it->is_object()) {
            author = stringField(*it, {"name", "username", "title"});
            if (!author.empty()) return author;
        }
    }
    return {};
}

nlohmann::json parseBody(const HttpResponse &response) {
    if (!response.spilled()) return nlohmann::json::parse(response.body);
    std::FILE *file = std::fopen(response.bodyPath.c_str(), "rb");
    if (!file) throw std::runtime_error("Cannot open response spill file");
    char buffer[4096];
    std::setvbuf(file, buffer, _IOFBF, sizeof(buffer));
    try {
        auto value = nlohmann::json::parse(file);
        std::fclose(file);
        return value;
    } catch (...) {
        std::fclose(file);
        throw;
    }
}

const nlohmann::json *findResults(const nlohmann::json &root) {
    if (!root.is_object()) return nullptr;
    for (const char *key : {"results", "items", "videos"}) {
        auto it = root.find(key);
        if (it != root.end() && it->is_array()) return &*it;
    }
    auto data = root.find("data");
    if (data != root.end()) {
        if (data->is_array()) return &*data;
        if (data->is_object()) {
            for (const char *key : {"results", "items", "videos"}) {
                auto it = data->find(key);
                if (it != data->end() && it->is_array()) return &*it;
            }
        }
    }
    return nullptr;
}

bool hasNextPage(const nlohmann::json &root, unsigned page, size_t count) {
    for (const nlohmann::json *object : {&root, root.contains("data") && root["data"].is_object()
                                                        ? &root["data"] : nullptr}) {
        if (!object) continue;
        auto next = object->find("next");
        if (next != object->end()) return !next->is_null() && !(next->is_boolean() && !next->get<bool>());
        auto hasNext = object->find("has_next");
        if (hasNext != object->end() && hasNext->is_boolean()) return hasNext->get<bool>();
        auto pages = object->find("num_pages");
        if (pages != object->end() && pages->is_number_unsigned())
            return page < pages->get<unsigned>();
    }
    return count >= 20;
}

} // namespace

Result<RutubeSearchPage> RutubeSearchService::search(const RutubeSearchRequest &request) {
    if (request.keyword.empty() || request.page == 0 || request.page > 10000)
        return Result<RutubeSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::Search});

    // This endpoint is used by the public web client but is not a stable,
    // documented API. Keep it isolated here so it can be replaced centrally.
    const std::string url = "https://rutube.ru/api/search/video/?query=" +
                            encodeQuery(request.keyword) + "&page=" +
                            std::to_string(request.page);
    auto response = http_.get(url, ErrorOperation::Search);
    if (!response) return Result<RutubeSearchPage>::failure(response.error);

    try {
        const auto root = parseBody(response.value);
        const auto *items = findResults(root);
        if (!items) throw std::runtime_error("Unrecognized RuTube search response");

        RutubeSearchPage page;
        page.request = request;
        page.videos.reserve(std::min<size_t>(items->size(), 20));
        for (const auto &item : *items) {
            if (!item.is_object()) continue;
            RutubeVideo video;
            video.id = stringField(item, {"id", "video_id", "uuid"});
            video.title = stringField(item, {"title", "name"});
            video.author = authorField(item);
            video.thumbnail = stringField(item, {"thumbnail_url", "thumbnail", "picture", "cover"});
            video.durationSeconds = durationField(item);
            video.views = unsignedField(item, {"views", "hits", "view_count"});
            if (!validVideoId(video.id) || video.title.empty()) continue;
            if (video.thumbnail.rfind("//", 0) == 0)
                video.thumbnail = "https:" + video.thumbnail;
            page.videos.push_back(std::move(video));
            if (page.videos.size() == 20) break;
        }
        page.hasMore = hasNextPage(root, request.page, page.videos.size());
        return {std::move(page), {}};
    } catch (const std::bad_alloc &) {
        return Result<RutubeSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::OutOfMemory, ErrorOperation::Search});
    } catch (...) {
        return Result<RutubeSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::Search});
    }
}


Result<RutubeSearchPage> RutubeSearchService::feed(RutubeFeed feed, unsigned pageNumber) {
    if (pageNumber == 0 || pageNumber > 10000)
        return Result<RutubeSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::Search});

    const char *name = feed == RutubeFeed::Popular ? "popular" : "new";
    const std::string url = std::string("https://rutube.ru/api/feeds/") + name +
                            "/?page=" + std::to_string(pageNumber);
    auto response = http_.get(url, ErrorOperation::Search);
    if (!response) return Result<RutubeSearchPage>::failure(response.error);

    try {
        const auto root = parseBody(response.value);
        const auto *items = findResults(root);
        if (!items) throw std::runtime_error("Unrecognized RuTube feed response");

        RutubeSearchPage page;
        page.request.keyword = name;
        page.request.page = pageNumber;
        page.videos.reserve(std::min<size_t>(items->size(), 20));
        for (const auto &item : *items) {
            if (!item.is_object()) continue;
            RutubeVideo video;
            video.id = stringField(item, {"id", "video_id", "uuid"});
            video.title = stringField(item, {"title", "name"});
            video.author = authorField(item);
            video.thumbnail = stringField(item, {"thumbnail_url", "thumbnail", "picture", "cover"});
            video.durationSeconds = durationField(item);
            video.views = unsignedField(item, {"views", "hits", "view_count"});
            if (!validVideoId(video.id) || video.title.empty()) continue;
            if (video.thumbnail.rfind("//", 0) == 0)
                video.thumbnail = "https:" + video.thumbnail;
            page.videos.push_back(std::move(video));
            if (page.videos.size() == 20) break;
        }
        page.hasMore = hasNextPage(root, pageNumber, page.videos.size());
        return {std::move(page), {}};
    } catch (const std::bad_alloc &) {
        return Result<RutubeSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::OutOfMemory, ErrorOperation::Search});
    } catch (...) {
        return Result<RutubeSearchPage>::failure(
            {ErrorDomain::Api, ErrorKind::InvalidResponse, ErrorOperation::Search});
    }
}

} // namespace pspapp
