#include "CodexIntegration.h"
#include "State.h"
#include <windows.h>
#undef GetObject
#include <bcrypt.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>
#include <optional>
#include <vector>

using namespace winrt;
using namespace winrt::Windows::Data::Json;
namespace graft {
namespace {
using Object = JsonObject;
using Value = JsonValue;
constexpr size_t MaximumReplyBytes = 4 * 1024 * 1024;
struct Handle {
    HANDLE value{};
    Handle() = default;
    explicit Handle(HANDLE input) : value(input) {}
    ~Handle() { reset(); }
    Handle(Handle const&) = delete;
    Handle& operator=(Handle const&) = delete;
    void reset(HANDLE replacement = nullptr) {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = replacement;
    }
};
Object object(Object const& parent, std::wstring_view name) {
    auto value = parent.TryLookup(hstring(name));
    return value && value.ValueType() == JsonValueType::Object ? value.GetObject() : Object();
}
std::optional<double> number(Object const& parent, std::wstring_view name) {
    auto value = parent.TryLookup(hstring(name));
    if (!value || value.ValueType() != JsonValueType::Number) return {};
    auto result = value.GetNumber();
    return std::isfinite(result) ? std::optional<double>(result) : std::nullopt;
}
std::wstring string(Object const& parent, std::wstring_view name) {
    auto value = parent.TryLookup(hstring(name));
    return value && value.ValueType() == JsonValueType::String ? std::wstring(value.GetString()) : std::wstring();
}
void put(Object const& value, wchar_t const* key, bool data) { value.Insert(key, Value::CreateBooleanValue(data)); }
void put(Object const& value, wchar_t const* key, double data) { value.Insert(key, Value::CreateNumberValue(data)); }
void put(Object const& value, wchar_t const* key, std::wstring_view data) { value.Insert(key, Value::CreateStringValue(hstring(data))); }
double now() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
std::wstring accountBinding(Object const& response) {
    auto id = string(response, L"accountId");
    if (id.empty() || id.size() > 1024) return {};
    auto bytes = detail::ToUtf8(id);
    BCRYPT_ALG_HANDLE algorithm{};
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw std::runtime_error("Could not bind the Codex account safely.");
    std::array<unsigned char, 32> digest{};
    auto status = BCryptHash(algorithm, nullptr, 0, reinterpret_cast<PUCHAR>(bytes.data()),
        static_cast<ULONG>(bytes.size()), digest.data(), static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) throw std::runtime_error("Could not bind the Codex account safely.");
    constexpr wchar_t hex[] = L"0123456789abcdef"; std::wstring result;
    for (auto byte : digest) { result += hex[byte >> 4]; result += hex[byte & 15]; }
    return result;
}
std::filesystem::path cliPath() {
    std::array<wchar_t, 32768> local{};
    auto count = GetEnvironmentVariableW(L"LOCALAPPDATA", local.data(), static_cast<DWORD>(local.size()));
    if (count && count < local.size()) {
        auto installed = std::filesystem::path(local.data()) / L"Programs" / L"OpenAI" / L"Codex" / L"bin" / L"codex.exe";
        if (std::filesystem::is_regular_file(installed)) return installed;
    }
    // An explicit PATH excludes SearchPath's implicit current-directory lookup.
    std::array<wchar_t, 32768> paths{}, executable{};
    count = GetEnvironmentVariableW(L"PATH", paths.data(), static_cast<DWORD>(paths.size()));
    if (count && count < paths.size() && SearchPathW(paths.data(), L"codex.exe", nullptr,
            static_cast<DWORD>(executable.size()), executable.data(), nullptr) &&
            std::filesystem::is_regular_file(executable.data())) return executable.data();
    return {};
}
class Session {
    Handle job_, process_, input_, output_;
    unsigned requestId_ = 0;
    std::string buffered_;
    void send(Object const& message) {
        auto bytes = detail::ToUtf8(message.Stringify()) + "\n";
        if (bytes.size() > 16384) throw std::runtime_error("Codex request exceeded the local size limit.");
        DWORD written{};
        if (!WriteFile(input_.value, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) || written != bytes.size())
            throw std::runtime_error("The local Codex process disconnected.");
    }
    std::string readLine(ULONGLONG deadline) {
        while (GetTickCount64() < deadline) {
            if (auto newline = buffered_.find('\n'); newline != buffered_.npos) {
                auto line = buffered_.substr(0, newline); buffered_.erase(0, newline + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                return line;
            }
            DWORD available{};
            if (!PeekNamedPipe(output_.value, nullptr, 0, nullptr, &available, nullptr))
                throw std::runtime_error("The local Codex process disconnected.");
            if (available) {
                std::array<char, 8192> bytes{}; DWORD count{};
                if (!ReadFile(output_.value, bytes.data(), std::min(available, static_cast<DWORD>(bytes.size())), &count, nullptr) || !count)
                    throw std::runtime_error("The local Codex process disconnected.");
                if (buffered_.size() + count > MaximumReplyBytes) throw std::runtime_error("Codex reply exceeded the local size limit.");
                buffered_.append(bytes.data(), count);
            } else {
                if (WaitForSingleObject(process_.value, 15) != WAIT_TIMEOUT)
                    throw std::runtime_error("Codex could not start. Open Codex and check its sign-in and installation.");
            }
        }
        throw std::runtime_error("Codex did not respond in time. Open Codex and check its connection.");
    }
public:
    Session() {
        auto executable = cliPath();
        if (executable.empty()) throw std::runtime_error("Install the official Codex CLI or desktop app, then sign in with ChatGPT.");
        SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
        Handle childInput, childOutput, nullError;
        if (!CreatePipe(&childInput.value, &input_.value, &security, 4096) ||
            !CreatePipe(&output_.value, &childOutput.value, &security, 4096) ||
            !SetHandleInformation(input_.value, HANDLE_FLAG_INHERIT, 0) ||
            !SetHandleInformation(output_.value, HANDLE_FLAG_INHERIT, 0))
            throw std::runtime_error("Could not create local Codex messaging pipes.");
        nullError.value = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0, nullptr);
        if (nullError.value == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not create local Codex output routing.");
        STARTUPINFOEXW startup{}; startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        startup.StartupInfo.wShowWindow = SW_HIDE;
        startup.StartupInfo.hStdInput = childInput.value; startup.StartupInfo.hStdOutput = childOutput.value;
        startup.StartupInfo.hStdError = nullError.value;
        SIZE_T size{}; InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::vector<unsigned char> attributes(size);
        startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size))
            throw std::runtime_error("Could not initialize local Codex process isolation.");
        struct DeleteAttributes { LPPROC_THREAD_ATTRIBUTE_LIST value; ~DeleteAttributes(){ DeleteProcThreadAttributeList(value); } } cleanup{startup.lpAttributeList};
        HANDLE inherited[]{childInput.value, childOutput.value, nullError.value};
        if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                inherited, sizeof(inherited), nullptr, nullptr))
            throw std::runtime_error("Could not isolate local Codex messaging handles.");
        job_.value = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job_.value || !SetInformationJobObject(job_.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            throw std::runtime_error("Could not isolate the local Codex process.");
        std::wstring command = L"\"" + executable.wstring() + L"\" app-server --listen stdio://";
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &process))
            throw std::runtime_error("Could not launch the installed Codex CLI.");
        process_.value = process.hProcess; Handle thread(process.hThread);
        if (!AssignProcessToJobObject(job_.value, process_.value)) {
            TerminateProcess(process_.value, 1);
            throw std::runtime_error("Could not isolate the local Codex process.");
        }
        if (ResumeThread(thread.value) == static_cast<DWORD>(-1)) throw std::runtime_error("Could not start the local Codex process.");
        childInput.reset(); childOutput.reset(); nullError.reset();
        Object client; put(client, L"name", std::wstring_view(L"graft_windows"));
        put(client, L"title", std::wstring_view(L"Graft for Windows")); put(client, L"version", std::wstring_view(L"0.1.0"));
        Object initialization; initialization.Insert(L"clientInfo", client);
        request(L"initialize", initialization);
        Object initialized; put(initialized, L"method", std::wstring_view(L"initialized")); initialized.Insert(L"params", Object()); send(initialized);
    }
    ~Session() {
        input_.reset();
        if (process_.value) WaitForSingleObject(process_.value, 750);
        // Closing this job also reaps child processes if Codex has not exited.
        job_.reset();
    }
    Object request(std::wstring_view method, Object const& parameters) {
        auto id = ++requestId_; Object message; put(message, L"method", method);
        put(message, L"id", static_cast<double>(id)); message.Insert(L"params", parameters); send(message);
        auto deadline = GetTickCount64() + 20000;
        while (GetTickCount64() < deadline) {
            auto bytes = readLine(deadline); if (bytes.empty()) continue;
            auto reply = detail::ParseObject(bytes, MaximumReplyBytes);
            if (!string(reply, L"method").empty()) {
                // No credential, attestation, permission, command or thread APIs are implemented.
                if (reply.HasKey(L"id")) {
                    Object rejection; rejection.Insert(L"id", reply.Lookup(L"id")); Object error;
                    put(error, L"code", -32601.); put(error, L"message", std::wstring_view(L"Graft only supports account rate-limit requests."));
                    rejection.Insert(L"error", error); send(rejection);
                }
                continue;
            }
            auto replyId = number(reply, L"id"); if (!replyId || *replyId != id) continue;
            if (reply.HasKey(L"error")) {
                auto error = object(reply, L"error");
                auto code = number(error, L"code");
                if (code == -32601.) throw CodexRequestRejected("This Codex version does not support this account operation. Update Codex, then retry.");
                if (code == -32600. || code == -32602.) throw CodexRequestRejected("Codex rejected this account request before execution. No reset was applied.");
                throw std::runtime_error("Codex could not read account limits. Open Codex, confirm ChatGPT sign-in, and retry.");
            }
            auto result = reply.TryLookup(L"result");
            if (!result || result.ValueType() != JsonValueType::Object) throw std::runtime_error("Codex returned an invalid account response.");
            return result.GetObject();
        }
        throw std::runtime_error("Codex did not respond in time.");
    }
};
void validateAttempt(std::wstring const& attemptId) {
    if (attemptId.empty() || attemptId.size() > 128 ||
        attemptId.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != attemptId.npos)
        throw std::runtime_error("The Codex reset attempt ID is invalid.");
}
Object outcome(std::wstring_view value) { Object result; put(result, L"outcome", value); put(result, L"terminal", true); return result; }
}

namespace codex_detail {
Object summarizeUsage(Object const& response) {
    Object result; JsonArray windows; auto buckets = object(response, L"rateLimitsByLimitId"); Object core;
    auto binding = accountBinding(response);
    if (!binding.empty()) put(result, L"accountBinding", std::wstring_view(binding));
    if (buckets.HasKey(L"codex")) core = object(buckets, L"codex");
    else if (!buckets.Size()) {
        auto legacy = object(response, L"rateLimits"); auto id = string(legacy, L"limitId");
        if (id.empty() || id == L"codex") core = legacy;
    }
    bool eligible = false;
    for (auto key : {L"primary", L"secondary"}) {
        auto window = object(core, key); auto used = number(window, L"usedPercent"), duration = number(window, L"windowDurationMins");
        if (!used || !duration || *duration <= 0 || std::floor(*duration) != *duration) continue;
        auto remaining = std::clamp(100. - *used, 0., 100.); auto resetAt = number(window, L"resetsAt");
        Object row; put(row, L"remainingPercent", remaining); put(row, L"durationMinutes", *duration);
        put(row, L"label", std::wstring_view(*duration == 300 ? L"Five-hour" : *duration == 10080 ? L"Weekly" : L"Usage window"));
        if (resetAt) put(row, L"resetsAt", *resetAt);
        windows.Append(row);
        if ((*duration == 300 || *duration == 10080) && resetAt && *resetAt > now()) eligible = true;
    }
    auto credits = number(object(response, L"rateLimitResetCredits"), L"availableCount");
    bool countKnown = credits && *credits >= 0 && std::floor(*credits) == *credits;
    if (countKnown) put(result, L"availableResetCount", *credits);
    auto rows = object(response, L"rateLimitResetCredits").TryLookup(L"credits");
    if (rows && rows.ValueType() == JsonValueType::Array) {
        JsonArray expiries;
        for (auto const& item : rows.GetArray()) {
            if (item.ValueType() != JsonValueType::Object) continue;
            auto credit = item.GetObject();
            auto expiry = number(credit, L"expiresAt");
            if (expiry && *expiry > now() && string(credit, L"status") == L"available" && !string(credit,L"id").empty())
                expiries.Append(Value::CreateNumberValue(*expiry));
        }
        result.Insert(L"expiries", expiries);
    }
    put(result, L"available", windows.Size() > 0); put(result, L"eligible", eligible);
    put(result, L"canReset", eligible && countKnown && *credits > 0 && !binding.empty()); put(result, L"checkedAt", now());
    result.Insert(L"windows", windows);
    put(result, L"status", std::wstring_view(windows.Size() ? L"Connected to Codex" : L"Codex usage unavailable"));
    put(result, L"detail", std::wstring_view(!windows.Size() ? L"Codex returned no current core usage windows. Check its ChatGPT sign-in." :
        !countKnown ? L"Usage loaded; the banked reset count is unavailable." :
        binding.empty() ? L"Usage loaded; Codex did not provide an account identity for safe reset attempts. Use Codex's own usage menu." :
        *credits <= 0 ? L"No banked resets are available." : eligible ? L"Manual use requires confirmation. Codex decides whether a reset applies." :
        L"Waiting for a current Codex usage window. Codex decides whether a reset applies."));
    return result;
}
// Only a credit with its own expiry and ID can be used automatically. A
// quota window's reset date is unrelated to the lifetime of a banked credit.
Object monitor(Rpc const& rpc, State& state, std::function<bool()> const& running) {
    auto settings = state.local();
    auto binding = string(settings, L"codexAutoBinding");
    auto allowed = [&](Object const& local) {
        return running() && !binding.empty() && local.GetNamedBoolean(L"codexAutoUseResetsEnabled", false) &&
            string(local, L"codexAutoBinding") == binding && string(local, L"codexResetPendingAttempt").empty();
    };
    if (!allowed(settings)) return outcome(L"paused");
    auto response = rpc(L"account/rateLimits/read", Object());
    if (accountBinding(response) != binding) return outcome(L"accountChanged");
    auto usage = summarizeUsage(response);
    auto result = outcome(L"monitoring");
    result.Insert(L"usage", usage);
    auto inventory = object(response, L"rateLimitResetCredits");
    auto rows = inventory.TryLookup(L"credits");
    if (!rows || rows.ValueType() != JsonValueType::Array || !number(usage,L"availableResetCount"))
        return outcome(L"inventoryUnavailable");
    auto date = now();
    Object ledger;
    for (auto const& pair : object(settings, L"codexAutoLedger")) {
        if (pair.Value().ValueType() == JsonValueType::Object &&
            number(pair.Value().GetObject(),L"expiresAt").value_or(0)>date)
            ledger.Insert(pair.Key(),pair.Value());
    }
    std::wstring id, key;
    double expiry = 0;
    for (auto const& item : rows.GetArray()) {
        if (item.ValueType()!=JsonValueType::Object) continue;
        auto credit = item.GetObject();
        auto candidate = string(credit,L"id");
        auto time = number(credit,L"expiresAt").value_or(0);
        if (candidate.empty() || candidate.size()>1024 || time<=date || std::floor(time)!=time ||
            string(credit,L"status")!=L"available") continue;
        Object identity;
        put(identity,L"accountId",std::wstring_view(binding + L"/" + candidate));
        auto hash = accountBinding(identity);
        if (hash.empty() || object(ledger,hash).GetNamedBoolean(L"complete",false)) continue;
        if (!expiry || time < expiry || (time == expiry && candidate < id)) {
            id=candidate; key=hash; expiry=time;
        }
    }
    if (expiry) put(result,L"nextCheck",std::max(date+1,expiry-300));
    if (!expiry || expiry-date>300 || number(usage,L"availableResetCount").value_or(0)<=0) {
        if (expiry-date<=300) put(result,L"nextCheck",date+60);
        return result;
    }
    // Re-read immediately before dispatch. Never silently substitute a
    // different credit or a newly signed-in account if the first read is stale.
    auto current = rpc(L"account/rateLimits/read", Object());
    if (accountBinding(current)!=binding) return outcome(L"accountChanged");
    if (number(summarizeUsage(current),L"availableResetCount").value_or(0)<=0) return outcome(L"noCredit");
    auto freshRows=object(current,L"rateLimitResetCredits").TryLookup(L"credits");
    bool present=false;
    if (freshRows && freshRows.ValueType()==JsonValueType::Array) {
        for (auto const& item:freshRows.GetArray()) {
            if(item.ValueType()!=JsonValueType::Object)continue;
            auto row=item.GetObject();
            if(string(row,L"id")==id && string(row,L"status")==L"available" &&
               number(row,L"expiresAt")==expiry)present=true;
        }
    }
    if (!present || !allowed(state.local()) || expiry<=now() || expiry-now()>300) return outcome(L"paused");
    auto attempt=object(ledger,key);
    if (!attempt.HasKey(L"request")) put(attempt,L"request",std::wstring_view(detail::NewToken()));
    auto request=string(attempt,L"request");
    validateAttempt(request);
    put(attempt,L"expiresAt",expiry);
    ledger.Insert(key,attempt);
    state.setLocal(L"codexAutoLedger",ledger);
    if (!allowed(state.local()) || expiry<=now()) return outcome(L"paused");
    Object params;
    put(params,L"creditId",std::wstring_view(id));
    put(params,L"idempotencyKey",std::wstring_view(request));
    auto reply=rpc(L"account/rateLimitResetCredit/consume",params);
    auto code=string(reply,L"outcome");
    if (code!=L"reset" && code!=L"alreadyRedeemed" && code!=L"nothingToReset" && code!=L"noCredit")
        throw CodexResetUncertain();
    put(attempt,L"complete",true);
    Object updates;
    updates.Insert(L"codexAutoLedger",ledger);
    if(code==L"reset")put(updates,L"codexLastAutomaticReset",now());
    state.updateLocal(updates);
    return outcome(code);
}
Object readUsage(Rpc const& rpc) { return summarizeUsage(rpc(L"account/rateLimits/read", Object())); }
Object consumeReset(Rpc const& rpc, std::wstring const& attemptId, std::wstring const& expectedAccountBinding, bool confirmed, bool retryPending) {
    if (!confirmed) return outcome(L"notConfirmed");
    validateAttempt(attemptId);
    if (expectedAccountBinding.size() != 64 || expectedAccountBinding.find_first_not_of(L"0123456789abcdef") != expectedAccountBinding.npos)
        throw std::runtime_error("Refresh Codex usage before confirming a reset. Its account identity must be known.");
    auto fresh = readUsage(rpc);
    if (string(fresh, L"accountBinding") != expectedAccountBinding)
        throw std::runtime_error("The Codex account changed or its identity is unavailable. Sign into the original account before resolving this reset attempt.");
    if (!retryPending) {
        auto count = number(fresh, L"availableResetCount");
        if (!count || !fresh.GetNamedBoolean(L"available", false))
            throw std::runtime_error("Codex did not provide current usage and banked reset availability. No reset was requested.");
        if (count && *count == 0) { auto result = outcome(L"noCredit"); result.Insert(L"usage", fresh); return result; }
        if (!fresh.GetNamedBoolean(L"eligible", false)) {
            auto result = outcome(L"nothingToReset"); result.Insert(L"usage", fresh); return result;
        }
    }
    Object parameters; put(parameters, L"idempotencyKey", std::wstring_view(attemptId)); Object reply;
    try { reply = rpc(L"account/rateLimitResetCredit/consume", parameters); }
    catch (CodexRequestRejected const&) { throw; }
    catch (...) { throw CodexResetUncertain(); }
    auto value = string(reply, L"outcome");
    if (value != L"reset" && value != L"alreadyRedeemed" && value != L"nothingToReset" && value != L"noCredit") throw CodexResetUncertain();
    auto result = outcome(value);
    try { result.Insert(L"usage", readUsage(rpc)); }
    catch (...) { put(result, L"usageRefreshFailed", true); }
    return result;
}
}
Object CodexIntegration::monitor(State& state, std::function<bool()> const& running) {
    Session session;
    return codex_detail::monitor([&](auto method,auto const& params){return session.request(method,params);},state,running);
}
bool CodexIntegration::installed() { try { return !cliPath().empty(); } catch (...) { return false; } }
Object CodexIntegration::readUsage() { Session session; return codex_detail::readUsage([&](auto method, auto const& params) { return session.request(method, params); }); }
Object CodexIntegration::consumeReset(std::wstring const& attemptId, std::wstring const& expectedAccountBinding, bool confirmed, bool retryPending) {
    if (!confirmed) return outcome(L"notConfirmed");
    validateAttempt(attemptId);
    Session session; return codex_detail::consumeReset([&](auto method, auto const& params) { return session.request(method, params); }, attemptId, expectedAccountBinding, true, retryPending);
}
}
