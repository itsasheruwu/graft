#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <memory>
#include <string>
namespace graft {
class State;
class Services {
public:
 Services(State&, HWND); ~Services();
 Services(Services const&)=delete; Services& operator=(Services const&)=delete;
 void start(); void stop(); void refresh();
 void checkRoblox(); void checkSpotify();
 bool sendTestNotification(); void notificationEvent(UINT shellEvent);
 winrt::Windows::Data::Json::JsonObject status();
 winrt::Windows::Data::Json::JsonArray activity(std::wstring query=L"", std::wstring category=L"", bool problemsOnly=false);
 winrt::Windows::Data::Json::JsonArray robloxLogs();
 winrt::Windows::Data::Json::JsonArray spotifyHistory();
 winrt::Windows::Data::Json::JsonArray spotifyFriends();
 void clearRobloxLogs(); void clearSpotifyHistory();
 static winrt::Windows::Data::Json::JsonObject providerUsage(std::wstring const& provider);
 static winrt::Windows::Data::Json::JsonObject parseProviderUsage(std::wstring const& provider,std::wstring const& json);
 static std::wstring normalizeSpotifyUser(std::wstring const& entry);
 winrt::Windows::Data::Json::JsonObject resolveRoblox(std::wstring const& entry);
 winrt::Windows::Data::Json::JsonArray runningApps();
 bool beginKeepAwake(std::wstring const& mode, DWORD pid=0, int minutes=0);
 bool extendKeepAwake(int minutes); void endKeepAwake();
 int caffeinate(unsigned command, int minutes);
 // Applying files does not disturb Spotify playback by default. Restarting is
 // explicit because Spicetify's restart can bring Spotify to the foreground.
 bool setupSpotify(bool approved,bool restartSpotify=false,bool refreshBackup=false); bool removeSpotify(bool approved,bool restartSpotify=false);
 bool setStartup(bool enabled,bool approved); bool setExplorerHidden(bool enabled,bool approved); bool setDesktopIcons(bool visible,bool approved);
 void retry(std::wstring const& action);
 void record(std::wstring const& category,std::wstring const& severity,std::wstring const& title,std::wstring const& detail,std::wstring const& retry=L"");
private: struct Impl; std::unique_ptr<Impl> p;
};
}
