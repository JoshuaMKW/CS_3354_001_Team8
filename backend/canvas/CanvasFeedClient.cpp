#include "canvas/CanvasFeedClient.h"

#include <drogon/HttpClient.h>

#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace cramberry::canvas {

namespace {

constexpr int kMaxRedirects = 3;

Error unavailable(std::string message) { return {ErrorCode::Unavailable, std::move(message), {}}; }
Error unprocessable(std::string message) { return {ErrorCode::Unprocessable, std::move(message), {}}; }

// Every address the host resolves to must be on the public internet.
Outcome<Done> checkResolvesPublic(const std::string& host) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(host.c_str(), "443", &hints, &found) != 0 || !found) {
        return unprocessable("Couldn't find that Canvas site. Check the link and try again.");
    }
    bool allPublic = true;
    for (const addrinfo* a = found; a; a = a->ai_next) {
        if (a->ai_family == AF_INET) {
            std::array<std::uint8_t, 4> bytes{};
            std::memcpy(bytes.data(), &reinterpret_cast<const sockaddr_in*>(a->ai_addr)->sin_addr, 4);
            allPublic = allPublic && isPublicIpv4(bytes);
        } else if (a->ai_family == AF_INET6) {
            std::array<std::uint8_t, 16> bytes{};
            std::memcpy(bytes.data(), &reinterpret_cast<const sockaddr_in6*>(a->ai_addr)->sin6_addr, 16);
            allPublic = allPublic && isPublicIpv6(bytes);
        }
    }
    freeaddrinfo(found);
    if (!allPublic) {
        return Error{ErrorCode::InvalidInput,
                     "That address points to a private network, so Cramberry won't fetch it.", {}};
    }
    return Done{};
}

}  // namespace

CanvasFeedClient::CanvasFeedClient() : loopThread_("canvas") { loopThread_.run(); }

Outcome<std::string> CanvasFeedClient::fetch(const FeedLocation& location) {
    FeedLocation at = location;
    for (int hop = 0; hop <= kMaxRedirects; ++hop) {
        if (const auto ok = checkResolvesPublic(at.host); !ok) return ok.error();

        const auto client = drogon::HttpClient::newHttpClient("https://" + at.host, loopThread_.getLoop());
        client->setUserAgent("Cramberry calendar import");
        auto request = drogon::HttpRequest::newHttpRequest();
        request->setMethod(drogon::Get);
        request->setPath(at.path);
        request->addHeader("Accept", "text/calendar");

        const auto [result, response] = client->sendRequest(request, kFetchTimeoutSeconds);
        if (result == drogon::ReqResult::Timeout) {
            return unavailable("Canvas took too long to answer. Try again in a minute.");
        }
        if (result != drogon::ReqResult::Ok || !response) {
            return unavailable("Couldn't reach Canvas. Check the link and try again.");
        }
        const int status = static_cast<int>(response->statusCode());
        if (status >= 300 && status < 400) {
            const auto next = followRedirect(at, response->getHeader("location"));
            if (!next) return next.error();
            at = next.value();
            continue;
        }
        if (status == 400 || status == 401 || status == 403 || status == 404 || status == 410) {
            return unprocessable("Canvas didn't recognize that feed link. Copy it again from Calendar Feed in Canvas.");
        }
        if (status != 200) {
            return unavailable("Canvas answered with an error (HTTP " + std::to_string(status) +
                               "). Try again in a minute.");
        }
        if (response->body().size() > kMaxFeedBytes) {
            return unprocessable("That calendar feed is over 2 MB, which is too big to import.");
        }
        return std::string(response->body());
    }
    return unprocessable("Canvas kept redirecting the feed, so Cramberry stopped.");
}

}  // namespace cramberry::canvas
