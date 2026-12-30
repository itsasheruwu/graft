#pragma once
#include <winrt/Windows.Data.Json.h>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace graft {
class State;
// No auth file is read by Graft. The installed official CLI owns authentication.
// Each operation owns a hidden, short-lived stdio App Server process.
class CodexIntegration {
public:
    static bool installed();
    static winrt::Windows::Data::Json::JsonObject monitor(State& state, std::function<bool()> const& running);
    static winrt::Windows::Data::Json::JsonObject readUsage();
    // Persist attemptId before this call. Keep it if CodexResetUncertain is thrown.
    // retryPending may only reconcile that same previously confirmed attempt.
    // Manual resets require per-use confirmation and a fresh check.
    static winrt::Windows::Data::Json::JsonObject consumeReset(
        std::wstring const& attemptId, std::wstring const& expectedAccountBinding,
        bool confirmed, bool retryPending = false);
};
class CodexResetUncertain : public std::runtime_error {
public:
    CodexResetUncertain() : std::runtime_error(
        "Codex did not confirm the reset outcome. Keep this attempt and use Resolve pending reset; do not start a new reset.") {}
};
class CodexRequestRejected : public std::runtime_error {
public:
    explicit CodexRequestRejected(char const* message) : std::runtime_error(message) {}
};

// Pure protocol seam: deterministic tests never contact an account or consume credits.
namespace codex_detail {
using Object = winrt::Windows::Data::Json::JsonObject;
using Rpc = std::function<Object(std::wstring_view, Object const&)>;
Object monitor(Rpc const& rpc, State& state, std::function<bool()> const& running);
Object summarizeUsage(Object const& response);
Object readUsage(Rpc const& rpc);
Object consumeReset(Rpc const& rpc, std::wstring const& attemptId, std::wstring const& expectedAccountBinding,
    bool confirmed, bool retryPending);
}
}
