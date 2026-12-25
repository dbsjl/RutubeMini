#include "../client/services/rutube_search_service.hpp"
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
        assert(op == ErrorOperation::Search);
        HttpResponse response;
        response.body = R"({"results":[{"id":"95ef778b7813674fab9f6dc9e43cc1fb","title":"Demo &amp; test","author":{"name":"Creator"},"thumbnail_url":"//img.example/a.jpg","duration":"2:05","views":321},{"id":"video-42","title":"Invalid identifier"}],"has_next":true})";
        return response;
    });
    RutubeSearchService service(http);
    auto result = service.search({"hello world", 1});
    assert(result);
    assert(requested.find("query=hello%20world") != std::string::npos);
    assert(requested.find("page=1") != std::string::npos);
    assert(result.value.videos.size() == 1);
    const auto &video = result.value.videos.front();
    assert(video.id == "95ef778b7813674fab9f6dc9e43cc1fb");
    assert(video.title == "Demo &amp; test");
    assert(video.author == "Creator");
    assert(video.thumbnail == "https://img.example/a.jpg");
    assert(video.durationSeconds == 125);
    assert(video.views == 321);
    assert(result.value.hasMore);


    auto popular = service.feed(RutubeFeed::Popular, 2);
    assert(popular);
    assert(requested.find("/api/feeds/popular/?page=2") != std::string::npos);
    assert(popular.value.request.keyword == "popular");
    assert(popular.value.request.page == 2);
    assert(popular.value.videos.size() == 1 && popular.value.videos[0].id == video.id);
    auto newest = service.feed(RutubeFeed::Newest, 1);
    assert(newest);
    assert(requested.find("/api/feeds/new/?page=1") != std::string::npos);
    assert(newest.value.videos.size() == 1);

    auto invalid = service.search({"", 1});
    assert(!invalid && invalid.error.kind == ErrorKind::InvalidResponse);

    HttpClient malformed([](const std::string &, ErrorOperation) {
        HttpResponse response;
        response.body = R"({"unexpected":[]})";
        return response;
    });
    auto bad = RutubeSearchService(malformed).search({"query", 1});
    assert(!bad && bad.error.kind == ErrorKind::InvalidResponse);
    std::cout << "rutube search: PASS\n";
}
