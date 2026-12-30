#include "NativeHost.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <thread>

namespace graft {
namespace {
using winrt::Windows::Data::Json::JsonValueType;
std::wstring Trim(std::wstring_view input) {
    size_t first = 0, last = input.size();
    while (first < last && std::iswspace(input[first])) ++first;
    while (last > first && std::iswspace(input[last - 1])) --last;
    return std::wstring(input.substr(first, last - first));
}
std::wstring String(JsonObject const& object, wchar_t const* key, size_t maximum = 512) {
    auto value = object.TryLookup(key);
    if (!value || value.ValueType() != JsonValueType::String || value.GetString().size() > maximum)
        throw std::runtime_error("Invalid native message string");
    return std::wstring(value.GetString());
}
JsonObject Message(wchar_t const* type) {
    JsonObject result; result.Insert(L"type", JsonValue::CreateStringValue(type)); return result;
}
bool ExactRead(ByteReader const& read, std::span<uint8_t> target, bool cleanEofAllowed = false) {
    size_t offset = 0;
    while (offset < target.size()) {
        auto count = read(target.subspan(offset));
        if (count > target.size() - offset) throw std::runtime_error("Native reader returned invalid byte count");
        if (!count) {
            if (!offset && cleanEofAllowed) return false;
            throw std::runtime_error("Truncated native message frame");
        }
        offset += count;
    }
    return true;
}
void ExactWrite(ByteWriter const& write, std::span<uint8_t const> bytes) {
    size_t offset = 0;
    while (offset < bytes.size()) {
        auto count = write(bytes.subspan(offset));
        if (!count || count > bytes.size() - offset) throw std::runtime_error("Could not finish native message write");
        offset += count;
    }
}
std::vector<JsonObject> PendingMessages(State& state) {
    auto root = state.snapshot();
    auto changes = root.GetNamedObject(L"pendingBrowserChanges");
    auto allTokens = root.GetNamedObject(L"browserChangeTokens");
    std::vector<JsonObject> result;
    JsonObject chunk, tokens;
    auto makeMessage = [&] {
        auto message = Message(L"applySettings");
        message.Insert(L"changes", chunk);
        message.Insert(L"tokens", tokens);
        message.Insert(L"revision", root.Lookup(L"revision"));
        return message;
    };
    for (auto const& pair : changes) {
        chunk.Insert(pair.Key(), pair.Value());
        if (allTokens.HasKey(pair.Key())) tokens.Insert(pair.Key(), allTokens.Lookup(pair.Key()));
        if (detail::ToUtf8(makeMessage().Stringify()).size() > MaximumOutgoingFrameBytes) {
            chunk.Remove(pair.Key());
            if (tokens.HasKey(pair.Key())) tokens.Remove(pair.Key());
            if (chunk.Size()) result.push_back(makeMessage());
            chunk = JsonObject(); tokens = JsonObject();
            chunk.Insert(pair.Key(), pair.Value());
            if (allTokens.HasKey(pair.Key())) tokens.Insert(pair.Key(), allTokens.Lookup(pair.Key()));
            if (detail::ToUtf8(makeMessage().Stringify()).size() > MaximumOutgoingFrameBytes)
                throw std::runtime_error("One Graft browser setting exceeds Chrome's native-message limit");
        }
    }
    if (chunk.Size()) result.push_back(makeMessage());
    return result;
}
[[noreturn]] void RegistryError(LSTATUS status, char const* operation) {
    throw std::system_error(static_cast<int>(status), std::system_category(), operation);
}
struct Registration {
    HKEY key{};
    std::wstring path;
    bool created{};
    bool hadValue{};
    bool wroteValue{};
    DWORD type{};
    std::vector<BYTE> old;
    ~Registration() { if (key) RegCloseKey(key); }
    void open(wchar_t const* browser) {
        path = std::wstring(L"Software\\") + browser + L"\\NativeMessagingHosts\\" + NativeHostName;
        DWORD disposition{};
        auto status = RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0,
            KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &key, &disposition);
        if (status != ERROR_SUCCESS) RegistryError(status, "Open per-user browser bridge registration");
        created = disposition == REG_CREATED_NEW_KEY;
        DWORD size{};
        status = RegQueryValueExW(key, nullptr, nullptr, &type, nullptr, &size);
        if (status == ERROR_FILE_NOT_FOUND) return;
        if (status != ERROR_SUCCESS) RegistryError(status, "Read existing browser bridge registration");
        if (size > 65536) throw std::runtime_error("Existing browser bridge registration is too large");
        old.resize(size);
        status = RegQueryValueExW(key, nullptr, nullptr, &type, old.data(), &size);
        if (status != ERROR_SUCCESS) RegistryError(status, "Read existing browser bridge registration");
        old.resize(size); hadValue = true;
    }
    void write(std::filesystem::path const& manifest) {
        auto text = manifest.native();
        wroteValue = true;
        auto status = RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<BYTE const*>(text.c_str()),
            static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
        if (status != ERROR_SUCCESS) RegistryError(status, "Register per-user browser bridge");
    }
    bool restore() noexcept {
        if (!key) return true;
        bool restored = true;
        if (wroteValue) {
            auto status = hadValue ? RegSetValueExW(key, nullptr, 0, type, old.data(), static_cast<DWORD>(old.size())) : RegDeleteValueW(key, nullptr);
            restored = status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
        }
        if (created && restored) {
            RegCloseKey(key); key = nullptr;
            auto status = RegDeleteKeyExW(HKEY_CURRENT_USER, path.c_str(), KEY_WOW64_64KEY, 0);
            restored = status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
        }
        return restored;
    }
};
bool RegisteredFor(wchar_t const* browser, std::filesystem::path const& expected) {
    auto path = std::wstring(L"Software\\") + browser + L"\\NativeMessagingHosts\\" + NativeHostName;
    HKEY key{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    std::array<wchar_t, 32768> value{};
    DWORD size = static_cast<DWORD>(value.size() * sizeof(wchar_t)), type{};
    auto status = RegQueryValueExW(key, nullptr, nullptr, &type, reinterpret_cast<BYTE*>(value.data()), &size);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_SZ || size < sizeof(wchar_t) || value[(size / sizeof(wchar_t)) - 1] != 0) return false;
    return _wcsicmp(value.data(), expected.c_str()) == 0;
}
}
std::optional<JsonObject> ReadNativeMessage(ByteReader const& read) {
    std::array<uint8_t, 4> header{};
    if (!ExactRead(read, header, true)) return {};
    uint32_t length = header[0] | (uint32_t(header[1]) << 8) | (uint32_t(header[2]) << 16) | (uint32_t(header[3]) << 24);
    if (!length || length >= MaximumIncomingFrameBytes) throw std::runtime_error("Invalid native message length");
    std::vector<uint8_t> bytes(length);
    ExactRead(read, bytes);
    auto message = detail::ParseObject(std::string_view(reinterpret_cast<char const*>(bytes.data()), bytes.size()), MaximumIncomingFrameBytes - 1);
    String(message, L"type");
    return message;
}
void WriteNativeMessage(JsonObject const& message, ByteWriter const& write) {
    auto body = detail::ToUtf8(message.Stringify());
    if (body.empty() || body.size() > MaximumOutgoingFrameBytes) throw std::runtime_error("Outgoing native message is too large");
    uint32_t length = static_cast<uint32_t>(body.size());
    std::array<uint8_t, 4> header{uint8_t(length), uint8_t(length >> 8), uint8_t(length >> 16), uint8_t(length >> 24)};
    ExactWrite(write, header);
    ExactWrite(write, std::span<uint8_t const>(reinterpret_cast<uint8_t const*>(body.data()), body.size()));
}
std::optional<JsonObject> HandleNativeMessage(State& state, JsonObject const& message) {
    auto type = String(message, L"type");
    if (type == L"getRobloxWatcherOwner") {
        auto result = Message(L"robloxWatcherOwnerResult");
        result.Insert(L"requestID", JsonValue::CreateStringValue(String(message, L"requestID")));
        auto browser = state.browser();
        bool hasPlayers = false;
        auto value = browser.TryLookup(L"robloxPlayerWatcherWhitelist");
        if (value && value.ValueType() == JsonValueType::Array) for (auto const& player : value.GetArray()) {
            if (player.ValueType() == JsonValueType::String && !Trim(player.GetString()).empty()) { hasPlayers = true; break; }
        }
        result.Insert(L"active", JsonValue::CreateBooleanValue(state.appOwnsRobloxWatcher() && browser.GetNamedBoolean(L"robloxPlayerWatcherEnabled", false) && hasPlayers));
        return result;
    }
    if (type == L"notification") {
        auto result = Message(L"notificationResult");
        result.Insert(L"requestID", JsonValue::CreateStringValue(String(message, L"requestID")));
        bool handled = false;
        if (state.appCanDeliverNotifications()) {
            try { state.enqueueNotification(message.GetNamedObject(L"notification")); handled = true; }
            catch (...) { /* Let the extension deliver its fallback notification. */ }
        }
        result.Insert(L"handled", JsonValue::CreateBooleanValue(handled));
        return result;
    }
    if (type != L"snapshot" && type != L"settingsApplied") return {};
    auto settingsValue = message.TryLookup(L"settings");
    if (!settingsValue || settingsValue.ValueType() != JsonValueType::Object) return {};
    try {
        std::optional<int64_t> baseRevision;
        auto base = message.TryLookup(L"baseRevision");
        if (base && base.ValueType() != JsonValueType::Null) {
            if (base.ValueType() != JsonValueType::Number || !std::isfinite(base.GetNumber()) || base.GetNumber() < 0 || base.GetNumber() >= 9007199254740990.0 || std::floor(base.GetNumber()) != base.GetNumber())
                throw std::runtime_error("Invalid browser base revision");
            baseRevision = static_cast<int64_t>(base.GetNumber());
        }
        auto acknowledgements = message.GetNamedObject(L"acknowledgements", JsonObject());
        auto root = state.receiveBrowserSnapshot(settingsValue.GetObject(), acknowledgements, baseRevision);
        state.touchExtension();
        auto ready = Message(L"ready"); ready.Insert(L"revision", root.Lookup(L"revision")); return ready;
    } catch (...) {
        auto error = Message(L"syncError");
        error.Insert(L"message", JsonValue::CreateStringValue(L"Could not save Graft settings. Retry the connection."));
        return error;
    }
}
int RunNativeHost(State& state, HANDLE input, HANDLE output) {
    if (!input || input == INVALID_HANDLE_VALUE || !output || output == INVALID_HANDLE_VALUE) return 1;
    std::mutex outputMutex;
    std::atomic_bool failed = false, synced = false;
    HANDLE readerThread{};
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &readerThread, THREAD_TERMINATE, FALSE, 0)) return 1;
    auto reader = [&](std::span<uint8_t> bytes) -> size_t {
        DWORD count{};
        if (!ReadFile(input, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr)) {
            auto error = GetLastError();
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF) return 0;
            throw std::system_error(static_cast<int>(error), std::system_category(), "Read native messaging pipe");
        }
        return count;
    };
    auto writer = [&](std::span<uint8_t const> bytes) -> size_t {
        DWORD count{};
        if (!WriteFile(output, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr))
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "Write native messaging pipe");
        return count;
    };
    auto send = [&](JsonObject const& message) { std::lock_guard lock(outputMutex); WriteNativeMessage(message, writer); };
    std::jthread poll([&](std::stop_token stop) {
        bool apartmentInitialized = false;
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            apartmentInitialized = true;
            auto nextHeartbeat = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            while (!stop.stop_requested()) {
                if (synced && std::chrono::steady_clock::now() >= nextHeartbeat) {
                    state.touchExtension();
                    nextHeartbeat = std::chrono::steady_clock::now() + std::chrono::seconds(4);
                }
                for (auto const& message : PendingMessages(state)) {
                    if (stop.stop_requested()) break;
                    send(message);
                }
                for (int i = 0; i < 10 && !stop.stop_requested(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        } catch (...) {
            if (!stop.stop_requested()) { failed = true; CancelSynchronousIo(readerThread); }
        }
        if (apartmentInitialized) winrt::uninit_apartment();
    });
    try {
        while (!failed) {
            auto message = ReadNativeMessage(reader);
            if (!message) break;
            if (auto response = HandleNativeMessage(state, *message)) {
                send(*response);
                if (String(*response, L"type") == L"ready") synced = true;
            }
        }
    } catch (...) { failed = true; }
    poll.request_stop();
    // A browser may close its input while leaving stdout unread. A synchronous
    // pipe write must be canceled before joining, or native host shutdown hangs.
    // Repeat cancellation to cover a write starting concurrently with shutdown.
    while (WaitForSingleObject(poll.native_handle(), 50) == WAIT_TIMEOUT)
        CancelSynchronousIo(poll.native_handle());
    poll.join();
    CloseHandle(readerThread);
    return failed ? 1 : 0;
}
int RunNativeHost() { State state; return RunNativeHost(state); }
bool IsValidExtensionId(std::wstring_view extensionId) {
    auto id = Trim(extensionId);
    return id.size() == 32 && std::all_of(id.begin(), id.end(), [](wchar_t c) { return c >= L'a' && c <= L'p'; });
}
JsonObject NativeHostManifest(std::wstring_view extensionId, std::filesystem::path const& hostExecutable) {
    if (!IsValidExtensionId(extensionId)) throw std::runtime_error("Enter the 32-character extension ID shown on chrome://extensions or edge://extensions.");
    if (!hostExecutable.is_absolute() || hostExecutable.extension() != L".exe" || !std::filesystem::is_regular_file(hostExecutable))
        throw std::runtime_error("GraftNativeHost.exe is missing. Keep it beside the Graft app.");
    JsonObject manifest;
    manifest.Insert(L"name", JsonValue::CreateStringValue(NativeHostName));
    manifest.Insert(L"description", JsonValue::CreateStringValue(L"Connects the Graft extension to the Graft Windows app."));
    manifest.Insert(L"path", JsonValue::CreateStringValue(hostExecutable.native()));
    manifest.Insert(L"type", JsonValue::CreateStringValue(L"stdio"));
    JsonArray origins; origins.Append(JsonValue::CreateStringValue(L"chrome-extension://" + Trim(extensionId) + L"/"));
    manifest.Insert(L"allowed_origins", origins);
    return manifest;
}
std::filesystem::path InstallNativeHost(std::wstring_view extensionId, std::filesystem::path const& hostExecutable, std::filesystem::path dataDirectory, bool includeEdge) {
    auto manifest = NativeHostManifest(extensionId, hostExecutable);
    if (dataDirectory.empty()) dataDirectory = State::defaultDirectory();
    auto file = std::filesystem::absolute(dataDirectory) / L"NativeMessagingHosts" / (std::wstring(NativeHostName) + L".json");
    bool existed = std::filesystem::exists(file);
    std::string previous;
    if (existed) previous = detail::ReadBoundedFile(file, 65536);
    Registration chrome, edge;
    try {
        detail::AtomicWrite(file, detail::ToUtf8(manifest.Stringify()));
        chrome.open(L"Google\\Chrome");
        if (includeEdge) edge.open(L"Microsoft\\Edge");
        chrome.write(file);
        if (includeEdge) edge.write(file);
    } catch (...) {
        bool chromeRestored = chrome.restore();
        bool edgeRestored = edge.restore();
        bool restored = chromeRestored && edgeRestored;
        try { if (existed) detail::AtomicWrite(file, previous); else DeleteFileW(file.c_str()); }
        catch (...) { restored = false; }
        if (!restored) throw std::runtime_error("Browser bridge setup failed and could not fully restore the prior registration. Retry setup from Graft.");
        throw;
    }
    return file;
}
bool IsNativeHostRegistered(std::filesystem::path dataDirectory, bool includeEdge) {
    try {
        if (dataDirectory.empty()) dataDirectory = State::defaultDirectory();
        auto file = std::filesystem::absolute(dataDirectory) / L"NativeMessagingHosts" / (std::wstring(NativeHostName) + L".json");
        if (!std::filesystem::is_regular_file(file)) return false;
        auto manifest = detail::ParseObject(detail::ReadBoundedFile(file, 65536), 65536);
        if (manifest.GetNamedString(L"name", L"") != NativeHostName || !std::filesystem::is_regular_file(std::filesystem::path(std::wstring(manifest.GetNamedString(L"path", L""))))) return false;
        return RegisteredFor(L"Google\\Chrome", file) && (!includeEdge || RegisteredFor(L"Microsoft\\Edge", file));
    } catch (...) { return false; }
}
}
