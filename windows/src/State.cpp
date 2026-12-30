#include "State.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <shlobj.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace graft {
namespace {
using winrt::Windows::Data::Json::JsonValueType;
class Handle {
public:
    explicit Handle(HANDLE h = INVALID_HANDLE_VALUE) : value(h) {}
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(Handle const&) = delete;
    HANDLE value;
};
[[noreturn]] void WinError(char const* operation) {
    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), operation);
}
class Lock {
    Handle mutex_;
public:
    explicit Lock(std::wstring const& name) : mutex_(CreateMutexW(nullptr, FALSE, name.c_str())) {
        if (!mutex_.value) WinError("Create state mutex");
        auto status = WaitForSingleObject(mutex_.value, 10000);
        if (status != WAIT_OBJECT_0 && status != WAIT_ABANDONED) {
            if (status == WAIT_TIMEOUT) throw std::runtime_error("Graft settings are busy. Try again.");
            WinError("Acquire state mutex");
        }
    }
    ~Lock() { ReleaseMutex(mutex_.value); }
};
JsonObject Object(JsonObject const& root, wchar_t const* key) {
    auto value = root.TryLookup(key);
    if (!value) return JsonObject();
    if (value.ValueType() != JsonValueType::Object) throw std::runtime_error("Invalid Graft settings object");
    return value.GetObject();
}
IJsonValue Value(JsonObject const& root, std::wstring_view key) {
    auto result = root.TryLookup(winrt::hstring(key));
    return result ? result : JsonValue::CreateNullValue();
}
int64_t Revision(JsonObject const& root) {
    auto n = root.GetNamedNumber(L"revision", 0);
    if (!std::isfinite(n) || n < 0 || n >= 9007199254740990.0 || std::floor(n) != n)
        throw std::runtime_error("Invalid Graft settings revision");
    return static_cast<int64_t>(n);
}
JsonObject Defaults() {
    JsonObject result;
    result.Insert(L"revision", JsonValue::CreateNumberValue(0));
    for (auto key : {L"browserSettings", L"pendingBrowserChanges", L"browserChangeTokens", L"browserSettingVersions", L"windowsSettings"})
        result.Insert(key, JsonObject());
    return result;
}
std::wstring MutexName(std::filesystem::path const& directory) {
    auto canonical = std::filesystem::weakly_canonical(std::filesystem::absolute(directory));
    uint64_t hash = 14695981039346656037ull;
    for (wchar_t ch : canonical.native()) {
        hash ^= static_cast<uint16_t>(std::towlower(ch));
        hash *= 1099511628211ull;
    }
    std::wostringstream value;
    value << L"Local\\Graft.State." << std::hex << hash;
    return value.str();
}
bool Fresh(JsonObject const& presence, int64_t timeout) {
    try {
        double updated = presence.GetNamedNumber(L"updatedAtEpochMilliseconds", 0);
        double age = static_cast<double>(detail::NowMilliseconds()) - updated;
        return std::isfinite(updated) && age >= 0 && age < static_cast<double>(timeout);
    } catch (...) { return false; }
}
void QueueBrowser(JsonObject const& root, JsonObject const& changes) {
    auto browser = Object(root, L"browserSettings");
    auto pending = Object(root, L"pendingBrowserChanges");
    auto tokens = Object(root, L"browserChangeTokens");
    auto versions = Object(root, L"browserSettingVersions");
    for (auto const& pair : changes) {
        browser.Insert(pair.Key(), pair.Value());
        pending.Insert(pair.Key(), pair.Value());
        tokens.Insert(pair.Key(), JsonValue::CreateStringValue(detail::NewToken()));
        versions.Insert(pair.Key(), JsonValue::CreateNumberValue(static_cast<double>(Revision(root) + 1)));
    }
    root.Insert(L"browserSettings", browser);
    root.Insert(L"pendingBrowserChanges", pending);
    root.Insert(L"browserChangeTokens", tokens);
    root.Insert(L"browserSettingVersions", versions);
}
}
namespace detail {
std::string ToUtf8(std::wstring_view value) {
    if (value.empty()) return {};
    if (value.size() > INT_MAX) throw std::runtime_error("JSON string is too large");
    auto n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (!n) WinError("Encode JSON UTF-8");
    std::string result(n, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), n, nullptr, nullptr)) WinError("Encode JSON UTF-8");
    return result;
}
std::wstring FromUtf8(std::string_view value) {
    if (value.empty()) return {};
    if (value.size() > INT_MAX) throw std::runtime_error("JSON string is too large");
    auto n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (!n) WinError("Decode JSON UTF-8");
    std::wstring result(n, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), n)) WinError("Decode JSON UTF-8");
    return result;
}
JsonObject ParseObject(std::string_view value, size_t maxBytes) {
    if (value.empty() || value.size() > maxBytes) throw std::runtime_error("Graft JSON size is invalid");
    // Bound nesting before entering the platform JSON parser. Quoted brackets do not count.
    size_t depth = 0;
    bool quoted = false, escaped = false;
    for (unsigned char ch : value) {
        if (quoted) {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') quoted = false;
        } else if (ch == '"') quoted = true;
        else if (ch == '{' || ch == '[') { if (++depth > 64) throw std::runtime_error("Graft JSON is too deeply nested"); }
        else if (ch == '}' || ch == ']') { if (!depth) throw std::runtime_error("Malformed Graft JSON"); --depth; }
    }
    if (quoted || depth) throw std::runtime_error("Incomplete Graft JSON");
    JsonObject result;
    if (!JsonObject::TryParse(FromUtf8(value), result)) throw std::runtime_error("Malformed Graft JSON object");
    return result;
}
std::string ReadBoundedFile(std::filesystem::path const& path, size_t maxBytes) {
    Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.value == INVALID_HANDLE_VALUE) WinError("Read Graft data");
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.value, &size)) WinError("Read Graft data size");
    if (size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) > maxBytes) throw std::runtime_error("Graft data file is too large");
    std::string result(static_cast<size_t>(size.QuadPart), '\0');
    size_t offset = 0;
    while (offset < result.size()) {
        DWORD n{};
        if (!ReadFile(file.value, result.data() + offset, static_cast<DWORD>(std::min<size_t>(result.size() - offset, 1024 * 1024)), &n, nullptr)) WinError("Read Graft data");
        if (!n) throw std::runtime_error("Graft data file was truncated while reading");
        offset += n;
    }
    return result;
}
void AtomicWrite(std::filesystem::path const& path, std::string_view bytes) {
    if (bytes.size() > MaximumStateBytes) throw std::runtime_error("Graft data is too large to save");
    std::filesystem::create_directories(path.parent_path());
    auto temporary = path;
    temporary += L"." + NewToken() + L".tmp";
    try {
        {
            Handle file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
            if (file.value == INVALID_HANDLE_VALUE) WinError("Create temporary Graft data");
            size_t offset = 0;
            while (offset < bytes.size()) {
                DWORD n{};
                if (!WriteFile(file.value, bytes.data() + offset, static_cast<DWORD>(std::min<size_t>(bytes.size() - offset, 1024 * 1024)), &n, nullptr)) WinError("Write Graft data");
                if (!n) throw std::runtime_error("Could not finish writing Graft data");
                offset += n;
            }
            if (!FlushFileBuffers(file.value)) WinError("Flush Graft data");
        }
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) WinError("Replace Graft data");
    } catch (...) { DeleteFileW(temporary.c_str()); throw; }
}
bool JsonEqual(IJsonValue const& left, IJsonValue const& right) {
    if (!left || !right) return !left && !right;
    if (left.ValueType() != right.ValueType()) return false;
    switch (left.ValueType()) {
    case JsonValueType::Null: return true;
    case JsonValueType::Boolean: return left.GetBoolean() == right.GetBoolean();
    case JsonValueType::Number: return left.GetNumber() == right.GetNumber();
    case JsonValueType::String: return left.GetString() == right.GetString();
    case JsonValueType::Array: {
        auto a = left.GetArray(), b = right.GetArray();
        if (a.Size() != b.Size()) return false;
        for (uint32_t i = 0; i < a.Size(); ++i) if (!JsonEqual(a.GetAt(i), b.GetAt(i))) return false;
        return true;
    }
    case JsonValueType::Object: {
        auto a = left.GetObject(), b = right.GetObject();
        if (a.Size() != b.Size()) return false;
        for (auto const& pair : a) if (!b.HasKey(pair.Key()) || !JsonEqual(pair.Value(), b.Lookup(pair.Key()))) return false;
        return true;
    }
    }
    return false;
}
int64_t NowMilliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
std::wstring IsoNow() {
    SYSTEMTIME now{}; GetSystemTime(&now);
    wchar_t buffer[32]{};
    swprintf_s(buffer, L"%04u-%02u-%02uT%02u:%02u:%02uZ", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    return buffer;
}
std::wstring NewToken() {
    GUID id{};
    winrt::check_hresult(CoCreateGuid(&id));
    wchar_t text[40]{};
    if (!StringFromGUID2(id, text, 40)) throw std::runtime_error("Could not generate a Graft change token");
    return std::wstring(text + 1, 36);
}
}

std::filesystem::path State::defaultDirectory() {
    PWSTR raw{};
    winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw));
    std::filesystem::path base(raw);
    CoTaskMemFree(raw);
    return base / L"Graft";
}
State::State(std::filesystem::path dataDirectory) : directory_(dataDirectory.empty() ? defaultDirectory() : std::filesystem::absolute(dataDirectory)), mutexName_(MutexName(directory_)) {}
JsonObject State::readUnlocked() const {
    auto file = directory_ / L"companion-state.json";
    if (!std::filesystem::exists(file)) return Defaults();
    auto root = detail::ParseObject(detail::ReadBoundedFile(file, detail::MaximumStateBytes));
    Revision(root);
    for (auto key : {L"browserSettings", L"pendingBrowserChanges", L"browserChangeTokens", L"browserSettingVersions", L"windowsSettings"}) {
        auto object = Object(root, key);
        root.Insert(key, object);
    }
    return root;
}
JsonObject State::snapshot() const { Lock lock(mutexName_); return readUnlocked(); }
JsonObject State::browser() const { return Object(snapshot(), L"browserSettings"); }
JsonObject State::local() const { return Object(snapshot(), L"windowsSettings"); }
IJsonValue State::getBrowser(std::wstring_view key) const { return Value(browser(), key); }
IJsonValue State::getLocal(std::wstring_view key) const { return Value(local(), key); }
JsonObject State::update(std::function<void(JsonObject const&)> const& mutation) {
    Lock lock(mutexName_);
    auto root = readUnlocked();
    auto before = JsonObject::Parse(root.Stringify());
    mutation(root);
    if (!detail::JsonEqual(root, before) || !std::filesystem::exists(directory_ / L"companion-state.json")) {
        root.Insert(L"revision", JsonValue::CreateNumberValue(static_cast<double>(Revision(before) + 1)));
        auto bytes = detail::ToUtf8(root.Stringify());
        detail::ParseObject(bytes); // Enforce the same bounds on app-generated data as reads.
        detail::AtomicWrite(directory_ / L"companion-state.json", bytes);
    }
    return root;
}
void State::mutate(std::function<void(JsonObject const&)> const& mutation) { update(mutation); }
void State::setBrowser(std::wstring_view key, IJsonValue const& value) { JsonObject changes; changes.Insert(winrt::hstring(key), value); updateBrowser(changes); }
void State::setLocal(std::wstring_view key, IJsonValue const& value) { JsonObject changes; changes.Insert(winrt::hstring(key), value); updateLocal(changes); }
void State::updateBrowser(JsonObject const& changes) { update([&](JsonObject const& root) { QueueBrowser(root, changes); }); }
void State::retryPending() {
    update([](JsonObject const& root) {
        auto pending = Object(root, L"pendingBrowserChanges");
        if (pending.Size()) QueueBrowser(root, JsonObject::Parse(pending.Stringify()));
    });
}
void State::updateLocal(JsonObject const& changes) {
    update([&](JsonObject const& root) {
        auto prefs = Object(root, L"windowsSettings");
        for (auto const& pair : changes) prefs.Insert(pair.Key(), pair.Value());
        root.Insert(L"windowsSettings", prefs);
    });
}
JsonObject State::receiveBrowserSnapshot(JsonObject const& settings, JsonObject const& acknowledgements, std::optional<int64_t> baseRevision) {
    return update([&](JsonObject const& root) {
        auto browser = Object(root, L"browserSettings");
        auto pending = Object(root, L"pendingBrowserChanges");
        auto tokens = Object(root, L"browserChangeTokens");
        auto versions = Object(root, L"browserSettingVersions");
        for (auto const& pair : settings) {
            auto key = pair.Key();
            if (pending.HasKey(key)) {
                auto token = tokens.TryLookup(key);
                bool acknowledged = !token || detail::JsonEqual(token, acknowledgements.TryLookup(key));
                if (acknowledged && detail::JsonEqual(pending.Lookup(key), pair.Value())) pending.Remove(key);
                continue;
            }
            if (baseRevision && static_cast<double>(*baseRevision) < versions.GetNamedNumber(key, 0)) continue;
            browser.Insert(key, pair.Value());
        }
        root.Insert(L"browserSettings", browser);
        root.Insert(L"pendingBrowserChanges", pending);
        root.Insert(L"extensionSeenAt", JsonValue::CreateStringValue(detail::IsoNow()));
    });
}
void State::touchExtension() const {
    Lock lock(mutexName_);
    JsonObject presence;
    presence.Insert(L"updatedAt", JsonValue::CreateStringValue(detail::IsoNow()));
    presence.Insert(L"updatedAtEpochMilliseconds", JsonValue::CreateNumberValue(static_cast<double>(detail::NowMilliseconds())));
    detail::AtomicWrite(directory_ / L"extension-presence.json", detail::ToUtf8(presence.Stringify()));
}
ConnectionStatus State::connectionStatus() const {
    Lock lock(mutexName_);
    try {
        auto presence = detail::ParseObject(detail::ReadBoundedFile(directory_ / L"extension-presence.json", 4096), 4096);
        return {Fresh(presence, 15000), std::wstring(presence.GetNamedString(L"updatedAt", L""))};
    } catch (...) { return {}; }
}
void State::publishPresence(bool canDeliverNotifications, bool ownsRobloxWatcher) const {
    Lock lock(mutexName_);
    JsonObject presence;
    presence.Insert(L"processIdentifier", JsonValue::CreateNumberValue(GetCurrentProcessId()));
    presence.Insert(L"updatedAt", JsonValue::CreateStringValue(detail::IsoNow()));
    presence.Insert(L"updatedAtEpochMilliseconds", JsonValue::CreateNumberValue(static_cast<double>(detail::NowMilliseconds())));
    presence.Insert(L"canDeliverNotifications", JsonValue::CreateBooleanValue(canDeliverNotifications));
    presence.Insert(L"ownsRobloxWatcher", JsonValue::CreateBooleanValue(ownsRobloxWatcher));
    detail::AtomicWrite(directory_ / L"app-presence.json", detail::ToUtf8(presence.Stringify()));
}
JsonObject State::appPresence() const {
    Lock lock(mutexName_);
    try { return detail::ParseObject(detail::ReadBoundedFile(directory_ / L"app-presence.json", 4096), 4096); }
    catch (...) { return JsonObject(); }
}
void State::clearPresence() const {
    Lock lock(mutexName_);
    try {
        auto presence = detail::ParseObject(detail::ReadBoundedFile(directory_ / L"app-presence.json", 4096), 4096);
        if (presence.GetNamedNumber(L"processIdentifier", 0) == GetCurrentProcessId()) {
            auto file = directory_ / L"app-presence.json";
            if (!DeleteFileW(file.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) WinError("Clear Graft presence");
        }
    } catch (std::system_error const& e) { if (e.code().value() != ERROR_FILE_NOT_FOUND && e.code().value() != ERROR_PATH_NOT_FOUND) throw; }
}
bool State::appCanDeliverNotifications() const {
    try { auto p = appPresence(); return Fresh(p, 8000) && p.GetNamedBoolean(L"canDeliverNotifications", false); }
    catch (...) { return false; }
}
bool State::appOwnsRobloxWatcher() const {
    try { auto p = appPresence(); return Fresh(p, 8000) && p.GetNamedBoolean(L"canDeliverNotifications", false) && p.GetNamedBoolean(L"ownsRobloxWatcher", false); }
    catch (...) { return false; }
}
void State::enqueueNotification(JsonObject const& notification) const {
    for (auto key : {L"id", L"title", L"message"}) {
        auto value = notification.TryLookup(key);
        if (!value || value.ValueType() != JsonValueType::String || value.GetString().size() > 8192)
            throw std::runtime_error("Invalid Graft notification");
    }
    Lock lock(mutexName_);
    auto queue = directory_ / L"notifications";
    std::filesystem::create_directories(queue);
    size_t count = 0;
    for (auto const& entry : std::filesystem::directory_iterator(queue)) if (entry.path().extension() == L".json" && ++count >= 256) throw std::runtime_error("Graft notification queue is full");
    detail::AtomicWrite(queue / (detail::NewToken() + L".json"), detail::ToUtf8(notification.Stringify()));
}
std::vector<JsonObject> State::drainNotifications() const {
    Lock lock(mutexName_);
    std::vector<JsonObject> result;
    auto queue = directory_ / L"notifications";
    if (!std::filesystem::exists(queue)) return result;
    for (auto const& entry : std::filesystem::directory_iterator(queue)) {
        if (entry.path().extension() != L".json" || result.size() >= 256) continue;
        auto notification = detail::ParseObject(detail::ReadBoundedFile(entry.path(), 65536), 65536);
        if (!DeleteFileW(entry.path().c_str())) WinError("Consume Graft notification");
        result.push_back(notification);
    }
    return result;
}
}
