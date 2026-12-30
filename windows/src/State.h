#pragma once
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace graft {
using JsonObject = winrt::Windows::Data::Json::JsonObject;
using JsonArray = winrt::Windows::Data::Json::JsonArray;
using JsonValue = winrt::Windows::Data::Json::JsonValue;
using IJsonValue = winrt::Windows::Data::Json::IJsonValue;

struct ConnectionStatus { bool connected{}; std::wstring lastSeen; };

// All reads return independent snapshots. All mutations read the latest disk state
// while holding a path-specific named mutex shared by the app and browser host.
class State {
public:
    explicit State(std::filesystem::path dataDirectory = {});
    std::filesystem::path directory() const { return directory_; }
    JsonObject snapshot() const;
    JsonObject browser() const;
    JsonObject local() const;
    IJsonValue getBrowser(std::wstring_view key) const;
    IJsonValue getLocal(std::wstring_view key) const;
    void setBrowser(std::wstring_view key, IJsonValue const& value);
    void setLocal(std::wstring_view key, IJsonValue const& value);
    void updateBrowser(JsonObject const& changes);
    // Reissues outstanding values with fresh acknowledgement tokens, retaining all
    // queued changes until the extension confirms the new tokens.
    void retryPending();
    void updateLocal(JsonObject const& changes);
    void mutate(std::function<void(JsonObject const&)> const& mutation);
    JsonObject receiveBrowserSnapshot(JsonObject const& settings,
        JsonObject const& acknowledgements = JsonObject(),
        std::optional<int64_t> baseRevision = {});

    ConnectionStatus connectionStatus() const;
    void touchExtension() const;
    void publishPresence(bool canDeliverNotifications, bool ownsRobloxWatcher = true) const;
    void clearPresence() const;
    bool appCanDeliverNotifications() const;
    bool appOwnsRobloxWatcher() const;
    void enqueueNotification(JsonObject const& notification) const;
    std::vector<JsonObject> drainNotifications() const;

    static std::filesystem::path defaultDirectory();
private:
    std::filesystem::path directory_;
    std::wstring mutexName_;
    JsonObject readUnlocked() const;
    JsonObject update(std::function<void(JsonObject const&)> const& mutation);
    JsonObject appPresence() const;
};

// Shared bounded JSON/atomic-file helpers, also used for host manifests.
namespace detail {
constexpr size_t MaximumStateBytes = 32 * 1024 * 1024;
std::string ToUtf8(std::wstring_view value);
std::wstring FromUtf8(std::string_view value);
JsonObject ParseObject(std::string_view value, size_t maxBytes = MaximumStateBytes);
std::string ReadBoundedFile(std::filesystem::path const& path, size_t maxBytes);
void AtomicWrite(std::filesystem::path const& path, std::string_view bytes);
bool JsonEqual(IJsonValue const& left, IJsonValue const& right);
int64_t NowMilliseconds();
std::wstring IsoNow();
std::wstring NewToken();
}
}
