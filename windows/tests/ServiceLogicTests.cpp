#include "ServiceLogic.h"
#include <iostream>
#include <stdexcept>

namespace {
using namespace graft::logic;
void Check(bool value, char const* message) { if (!value) throw std::runtime_error(message); }
Presence Snapshot(int type, std::wstring location = {}, std::wstring game = {}, int64_t place = 0, int64_t universe = 0) {
    return { 1, L"Ash", type, location, game, place, universe };
}
void RobloxTests() {
    Check(normalizeRoblox(L"  @Builderman@ \r\n") == L"Builderman", "Username normalization failed");
    Check(normalizeRoblox(L"https://www.roblox.com/users/156/profile") == L"156", "Profile URL normalization failed");
    Check(normalizeRoblox(L"/users/156") == L"156", "Trailing ID normalization failed");
    Check(normalizeRoblox(L"/users/156abc") == L"/users/156abc", "Malformed ID was accepted");
    Check(normalizeRoblox(L"  ").empty(), "Empty normalization failed");
    auto offline = Snapshot(0), online = Snapshot(1), inGame = Snapshot(2, L"Adopt Me", L"abc", 10, 20);
    Check(changes(offline, online) == std::vector<std::wstring>{ L"online" }, "Online transition failed");
    Check(changes(online, inGame) == std::vector<std::wstring>{ L"joinGame" }, "Join transition failed");
    Check(changes(offline, inGame) == std::vector<std::wstring>{ L"joinGame" }, "Direct join repeated online alert");
    Check(changes(inGame, offline) == std::vector<std::wstring>{ L"offline" }, "Offline transition failed");
    Check(changes(inGame, online).empty(), "Leaving game repeated online alert");
    Check(changes(inGame, inGame).empty(), "Stable session repeated join");
    auto hidden = Snapshot(2), revealed = Snapshot(2, L"Adopt Me", {}, 0, 20);
    Check(changes(hidden, revealed).empty() && changes(revealed, hidden).empty(), "Detail visibility repeated join");
    Check(changes(revealed, Snapshot(2, L"Other", {}, 0, 30)) == std::vector<std::wstring>{ L"joinGame" }, "Different game not detected");
    Check(changes(inGame, Snapshot(2, L"Adopt Me", L"other", 10, 20)) == std::vector<std::wstring>{ L"joinGame" }, "Different server not detected");
    Check(!sameGame(inGame, online), "Non-game presence considered same session");
    Check(allowJoin(1000, 0, true), "First join throttled");
    Check(!allowJoin(1000, 970, true), "Rapid join repeated");
    Check(allowJoin(1000, 820, true), "Cooldown boundary did not allow join");
    Check(allowJoin(1000, 970, false), "Disabled anti-spam still throttled");
}
void HttpTests() {
    std::string body = R"({"capability":"ready"})";
    std::string head = "POST /v1/spotify/friends-snapshot HTTP/1.1\r\nOrigin: https://xpui.app.spotify.com\r\nX-Graft-Bridge-Token: secret\r\nCoNtEnT-LeNgTh: " + std::to_string(body.size()) + "\r\n\r\n";
    auto request = parseHttp(head + body);
    Check(request && request->method == "POST" && request->path == "/v1/spotify/friends-snapshot", "Authenticated request failed");
    Check(request->headers.at("origin") == "https://xpui.app.spotify.com" && request->body == body, "Request content changed");
    Check(expectedHttpSize(head) == head.size() + body.size(), "Mixed-case framing failed");
    Check(!parseHttp(head) && !parseHttp(head + body.substr(1)), "Incomplete body accepted");
    Check(!parseHttp(head + body + "x"), "Extra body bytes accepted");
    Check(parseHttp("OPTIONS / HTTP/1.1\r\n\r\n").has_value(), "Empty preflight rejected");
    Check(!parseHttp("POST / HTTP/1.1\r\n"), "Incomplete headers accepted");
    Check(!parseHttp("POST  HTTP/1.1\r\n\r\n"), "Empty request path accepted");
    Check(!parseHttp("POST / HTTP/1.0\r\n\r\n"), "Unexpected HTTP version accepted");
    Check(!parseHttp("POST / HTTP/1.1\r\nContent-Length: 0\r\ncOnTeNt-LeNgTh: 0\r\n\r\n"), "Duplicate length accepted");
    Check(!parseHttp("POST / HTTP/1.1\r\nContent-Length : 0\r\n\r\n"), "Whitespace header name accepted");
    Check(!parseHttp("POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n"), "Unsupported chunking accepted");
    for (auto length : { "-1", "+1", "1x", "", "9999999999999999999999999999999999" })
        Check(!parseHttp("POST / HTTP/1.1\r\nContent-Length: " + std::string(length) + "\r\n\r\n"), "Invalid length accepted");
    Check(!parseHttp(std::string(MaximumHttpBytes + 1, 'x')), "Oversized request accepted");
    Check(!parseHttp("POST / HTTP/1.1\r\n: x\r\n\r\n"), "Empty header name accepted");
    Check(!parseHttp("POST / HTTP/1.1\r\nHeader: a\nb\r\n\r\n"), "Header control character accepted");
    Check(tokenEquals("secret", "secret") && !tokenEquals("secret", "secreu") &&
          !tokenEquals("secret", "secretx") && !tokenEquals("", "secret"), "Token validation failed");
    Check(!tokenEquals(std::string("a\0", 2), "a"), "Embedded null hid token length mismatch");
}
void FreshnessTests() {
    Check(listeningFresh(990, 1000), "Fresh Spotify activity rejected");
    Check(listeningFresh(101, 1000), "Freshness boundary rejected early");
    Check(!listeningFresh(100, 1000), "Expired Spotify activity retained");
    Check(listeningFresh(1030, 1000) && !listeningFresh(1031, 1000), "Future clock tolerance incorrect");
}
}
int main() {
    try {
        RobloxTests(); HttpTests(); FreshnessTests();
        std::cout << "PASS: Roblox transitions/normalization, Spotify freshness, bounded HTTP framing and authentication tokens\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "FAIL: " << error.what() << '\n'; return 1;
    }
}
