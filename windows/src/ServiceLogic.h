#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cwctype>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace graft::logic {
inline std::wstring trim(std::wstring value) {
    auto first = value.find_first_not_of(L" \r\n\t");
    if (first == value.npos) return {};
    return value.substr(first, value.find_last_not_of(L" \r\n\t") - first + 1);
}
inline std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return value;
}
inline std::wstring normalizeRoblox(std::wstring value) {
    value = trim(value);
    auto position = value.find(L"/users/");
    if (position != value.npos) {
        auto start = position + 7;
        auto end = value.find_first_not_of(L"0123456789", start);
        if (start < value.size() && end != start && (end == value.npos || value[end] == L'/'))
            return value.substr(start, end - start);
    }
    while (!value.empty() && value.front() == L'@') value.erase(value.begin());
    while (!value.empty() && value.back() == L'@') value.pop_back();
    return value;
}
struct Presence {
    int64_t id = 0;
    std::wstring username;
    int type = 0;
    std::wstring location, game;
    int64_t place = 0, universe = 0;
};
inline bool sameGame(Presence const& previous, Presence const& next) {
    if (previous.type != 2 || next.type != 2) return false;
    if (!previous.game.empty() && !next.game.empty()) return previous.game == next.game;
    if (previous.place && next.place) return previous.place == next.place;
    if (previous.universe && next.universe) return previous.universe == next.universe;
    // Revealing or hiding details is not evidence of another join.
    return previous.location.empty() || next.location.empty() || previous.location == next.location;
}
inline std::vector<std::wstring> changes(Presence const& previous, Presence const& next) {
    std::vector<std::wstring> result;
    bool joined = next.type == 2 && !sameGame(previous, next);
    if (previous.type == 0 && next.type != 0 && !joined) result.push_back(L"online");
    else if (previous.type != 0 && next.type == 0) result.push_back(L"offline");
    if (joined) result.push_back(L"joinGame");
    return result;
}
inline bool allowJoin(double now, double last, bool antiSpam) {
    return !antiSpam || last <= 0 || now - last >= 180;
}

inline constexpr size_t MaximumHttpBytes = 256 * 1024;
struct HttpRequest {
    std::string method, path;
    std::map<std::string, std::string> headers;
    std::string body;
};
inline std::string asciiTrim(std::string value) {
    auto first = value.find_first_not_of(" \t");
    return first == value.npos ? std::string{} : value.substr(first, value.find_last_not_of(" \t") - first + 1);
}
inline bool httpToken(std::string const& value) {
    if (value.empty()) return false;
    for (unsigned char c : value) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              std::string("!#$%&'*+-.^_`|~").find(static_cast<char>(c)) != std::string::npos)) return false;
    }
    return true;
}
namespace http_detail {
struct Head { HttpRequest request; size_t bodyStart = 0, length = 0; };
inline std::optional<Head> parseHead(std::string const& raw) {
    if (raw.size() > MaximumHttpBytes) return {};
    auto split = raw.find("\r\n\r\n");
    auto first = raw.find("\r\n");
    if (split == raw.npos || first == raw.npos || first > split) return {};
    auto line = raw.substr(0, first);
    auto a = line.find(' ');
    if (a == line.npos) return {};
    auto b = line.find(' ', a + 1);
    if (b == line.npos || b == a + 1 || line.substr(b + 1) != "HTTP/1.1") return {};
    Head result;
    result.request.method = line.substr(0, a);
    result.request.path = line.substr(a + 1, b - a - 1);
    if (!httpToken(result.request.method) || result.request.path.front() != '/') return {};
    for (unsigned char c : result.request.path) if (c <= 32 || c >= 127) return {};
    for (size_t position = first + 2; position < split;) {
        auto end = raw.find("\r\n", position);
        auto colon = raw.find(':', position);
        if (end == raw.npos || end > split || colon == raw.npos || colon >= end) return {};
        auto key = raw.substr(position, colon - position);
        if (!httpToken(key)) return {};
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (result.request.headers.count(key)) return {};
        auto value = asciiTrim(raw.substr(colon + 1, end - colon - 1));
        for (unsigned char c : value) if ((c < 32 && c != '\t') || c == 127) return {};
        result.request.headers.emplace(std::move(key), std::move(value));
        position = end + 2;
    }
    if (result.request.headers.count("transfer-encoding")) return {};
    auto length = result.request.headers.find("content-length");
    if (length != result.request.headers.end()) {
        if (length->second.empty()) return {};
        for (unsigned char c : length->second) {
            if (c < '0' || c > '9') return {};
            result.length = result.length * 10 + (c - '0');
            // Bound during accumulation, before a large decimal can overflow.
            if (result.length > MaximumHttpBytes) return {};
        }
    }
    result.bodyStart = split + 4;
    if (result.length > MaximumHttpBytes - result.bodyStart) return {};
    return result;
}
}
// The server can recognize complete requests independently of header casing.
// A missing result means incomplete or invalid headers.
inline std::optional<size_t> expectedHttpSize(std::string const& raw) {
    auto head = http_detail::parseHead(raw);
    return head ? std::optional<size_t>(head->bodyStart + head->length) : std::nullopt;
}
inline std::optional<HttpRequest> parseHttp(std::string const& raw) {
    auto head = http_detail::parseHead(raw);
    if (!head || raw.size() != head->bodyStart + head->length) return {};
    head->request.body = raw.substr(head->bodyStart);
    return std::move(head->request);
}
inline bool tokenEquals(std::string const& a, std::string const& b) {
    size_t count = std::max(a.size(), b.size()), difference = a.size() ^ b.size();
    for (size_t i = 0; i < count; ++i)
        difference |= (i < a.size() ? static_cast<unsigned char>(a[i]) : 0) ^
                      (i < b.size() ? static_cast<unsigned char>(b[i]) : 0);
    return difference == 0;
}
inline bool listeningFresh(double activity, double now) {
    return now - activity >= -30 && now - activity < 900;
}
}
