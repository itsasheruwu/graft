#pragma once
#include <string_view>
#include <optional>

namespace graft::awake {
constexpr unsigned message = 0x8000 + 75;
enum Command : unsigned {
    status = 1,
    start,
    extend,
    end
};
enum Reply : int {
    failed = -1,
    alreadyOn = -2,
    noTimer = -3,
    off = 1,
    indefinite,
    application,
    timerBase
};
constexpr bool validMinutes(int minutes) {
    return minutes >= 1 && minutes <= 240;
}
constexpr int duration(std::wstring_view mode, int custom) {
    if (mode == L"untilTurnedOff" || mode == L"untilAppQuits")
        return 0;
    if (mode == L"thirtyMinutes")
        return 30;
    if (mode == L"oneHour")
        return 60;
    if (mode == L"twoHours")
        return 120;
    if (mode == L"fourHours")
        return 240;
    if (mode == L"custom" && validMinutes(custom))
        return custom;
    return -1;
}
struct Request {
    Command command;
    int minutes = 0;
};
inline std::optional<Request> parse(int count, wchar_t const *const *args) {
    if (count == 1 && std::wstring_view(args[0]) == L"end")
        return Request{end};
    if (count == 1 && std::wstring_view(args[0]) == L"status")
        return Request{status};
    if (count != 2)
        return {};
    std::wstring_view op(args[0]);
    if (op != L"start" && op != L"extend")
        return {};
    int minutes = 0;
    for (auto c : std::wstring_view(args[1])) {
        if (c < L'0' || c > L'9')
            return {};
        minutes = minutes * 10 + (c - L'0');
        if (minutes > 240)
            return {};
    }
    if (!validMinutes(minutes))
        return {};
    return Request{op == L"start" ? start : extend, minutes};
}
} // namespace graft::awake
