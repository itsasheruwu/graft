#include "Services.h"
#include "Caffeinate.h"
#include "State.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <chrono>
#include <iostream>
#include <stdexcept>

using namespace graft;
namespace {
void Check(bool condition,char const* message){if(!condition)throw std::runtime_error(message);}
template<class Action> void Throws(Action action,char const* message){bool threw=false;try{action();}catch(...){threw=true;}Check(threw,message);}
struct Temporary {
 std::filesystem::path directory;
 Temporary(){wchar_t base[MAX_PATH+1]{};Check(GetTempPathW(MAX_PATH,base)!=0,"GetTempPath failed");directory=std::filesystem::path(base)/(L"Graft-ServicesTests-"+detail::NewToken());std::filesystem::create_directories(directory);}
 ~Temporary(){std::error_code error;std::filesystem::remove_all(directory,error);}
};
void Normalization(){
 using namespace graft::awake;
 Check(duration(L"oneHour",0)==60&&duration(L"fourHours",0)==240,"Preset lengths incorrect");
 Check(duration(L"custom",0)<0&&duration(L"custom",241)<0&&duration(L"custom",240)==240,"Invalid duration accepted");
 wchar_t const* good[]={L"extend",L"30"};wchar_t const* bad[]={L"start",L"5.5"};
 Check(parse(2,good)->minutes==30&&!parse(2,bad)&&!parse(1,good),"CLI validation failed");
 auto data=LR"([{"provider":"cursor","usage":{"primary":{"usedPercent":20,"resetsAt":"2099-03-04T12:30:00Z"},"secondary":{"usedPercent":99,"resetsAt":"2099-03-04T12:30:00Z"}}},{"provider":"claude","usage":{"primary":{"usedPercent":20,"resetsAt":"2001-01-01T01:00:00Z"},"secondary":{"usedPercent":78,"resetsAt":"2099-03-04T12:30:00.000Z"}}}])";
 auto cursor=Services::parseProviderUsage(L"cursor",data).GetNamedArray(L"windows");
 auto claude=Services::parseProviderUsage(L"claude",data).GetNamedArray(L"windows");
 Check(cursor.Size()==1&&cursor.GetObjectAt(0).GetNamedNumber(L"remainingPercent")==80,"Cursor mixed in secondary spend");
 Check(claude.Size()==1&&claude.GetObjectAt(0).GetNamedNumber(L"remainingPercent")==22,"Expired Claude quota included");
 Check(Services::normalizeSpotifyUser(L"  ash_123  ")==L"spotify:user:ash_123","User ID normalization failed");
 Check(Services::normalizeSpotifyUser(L"spotify:user:Ash.123")==L"spotify:user:Ash.123","URI normalization failed");
 Check(Services::normalizeSpotifyUser(L"https://open.spotify.com/user/ash123/?si=abc")==L"spotify:user:ash123","Profile URL normalization failed");
 for(auto entry:{L"",L"https://example.com/user/ash",L"spotify:track:abc",L"../secret",L"ash user",L"spotify:user:"})Throws([&]{Services::normalizeSpotifyUser(entry);},"Invalid Spotify input accepted");
}
void ServiceSnapshots(){
 Temporary temp;State state(temp.directory);
 detail::AtomicWrite(temp.directory/L"roblox-presence.json",R"([{"date":1700000000,"kind":"joinGame","username":"Ash","location":"A game"},7])");
 detail::AtomicWrite(temp.directory/L"spotify-known-friends.json",R"([{"userURI":"spotify:user:ash","displayName":"Ash","trackName":"Track","artistName":"Artist"}])");
 double date=std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
 JsonObject history;history.Insert(L"userURI",JsonValue::CreateStringValue(L"spotify:user:ash"));history.Insert(L"displayName",JsonValue::CreateStringValue(L"Ash"));history.Insert(L"trackName",JsonValue::CreateStringValue(L"Track"));history.Insert(L"artistName",JsonValue::CreateStringValue(L"Artist"));history.Insert(L"startedAt",JsonValue::CreateNumberValue(date-180));history.Insert(L"lastObservedAt",JsonValue::CreateNumberValue(date-60));history.Insert(L"endedAt",JsonValue::CreateNumberValue(0));
 JsonArray rows;rows.Append(history);auto old=JsonObject::Parse(history.Stringify());old.Insert(L"startedAt",JsonValue::CreateNumberValue(date-31*86400));rows.Append(old);detail::AtomicWrite(temp.directory/L"spotify-history.json",detail::ToUtf8(rows.Stringify().c_str()));
 Services services(state,nullptr);
 auto before=state.snapshot().Stringify();
 Check(!services.setupSpotify(false)&&!services.removeSpotify(false),"Unapproved Spotify action accepted");
 Check(!services.setupSpotify(false,true,true)&&!services.removeSpotify(false,true),"Spotify options bypassed approval");
 Check(!services.setStartup(true,false)&&!services.setExplorerHidden(true,false)&&!services.setDesktopIcons(false,false),"Unapproved system action accepted");
 Check(state.snapshot().Stringify()==before,"Unapproved actions mutated state");
 auto health=services.status();Check(health.GetNamedString(L"spotifyStatus")==L"Off","Disabled Spotify status incorrect");
 Check(!health.GetNamedBoolean(L"notificationsReady",true),"Notifications reported ready without a window");
 Check(!health.HasKey(L"lastNotificationShown"),"Notification delivery was claimed before Windows reported it");
 Check(health.HasKey(L"startupEnabled")&&health.HasKey(L"showHiddenFinderFiles")&&health.HasKey(L"hideDesktopIcons"),"System status keys missing");
 auto logs=services.robloxLogs();Check(logs.Size()==1,"Malformed log was not dropped");Check(logs.GetObjectAt(0).GetNamedString(L"title")==L"Ash joined a game","Roblox log title missing");
 Check(logs.GetObjectAt(0).GetNamedString(L"detail")==L"A game","Roblox log location missing");logs.Clear();Check(services.robloxLogs().Size()==1,"Log snapshot was not independent");
 auto known=services.spotifyFriends();Check(known.Size()==1,"Known Spotify friends did not persist");known.Clear();Check(services.spotifyFriends().Size()==1,"Friend snapshot was not independent");
 auto sessions=services.spotifyHistory();Check(sessions.Size()==1,"Thirty-day history retention failed");auto session=sessions.GetObjectAt(0);Check(session.GetNamedNumber(L"endedAt")>0,"Interrupted session was not closed");Check(session.GetNamedNumber(L"durationSeconds")==120,"Interrupted session duration incorrect");Check(std::wstring(session.GetNamedString(L"detail")).find(L"Artist")!=std::wstring::npos,"History artist missing");Check(session.GetNamedNumber(L"date")>0,"History display date missing");
 services.record(L"watchers",L"warning",L"Roblox failure",L"Connection retry",L"checkRoblox");services.record(L"watchers",L"warning",L"Roblox failure",L"Connection retry",L"checkRoblox");
 services.record(L"Spotify",L"success",L"Spotify connected",L"Fresh snapshot");services.record(L"system",L"success",L"Keep Awake started",L"Running");services.record(L"Settings",L"failure",L"Settings sync failed",L"Offline");
 Check(services.activity().Size()==4,"Consecutive activity was not coalesced");Check(services.activity(L"",L"Roblox",true).Size()==1,"Roblox/problem filtering failed");
 Check(services.activity(L"",L"Roblox",true).GetObjectAt(0).GetNamedNumber(L"count")==2,"Coalesced activity count incorrect");Check(services.activity(L"fresh",L"Spotify").Size()==1,"Activity search failed");Check(services.activity(L"",L"Keep Awake").Size()==1,"Keep Awake category mapping failed");Check(services.activity(L"",L"",true).Size()==2,"Problems filter failed");
 auto activity=services.activity();activity.Clear();Check(services.activity().Size()==4,"Activity snapshot was not independent");
 services.clearRobloxLogs();services.clearSpotifyHistory();Check(!services.robloxLogs().Size()&&!services.spotifyHistory().Size(),"History clear failed");
 Services reloaded(state,nullptr);Check(!reloaded.robloxLogs().Size()&&!reloaded.spotifyHistory().Size(),"History clear was not persisted");Check(reloaded.activity().Size()==4,"Activity did not persist");
}
}
int main(){try{winrt::init_apartment(winrt::apartment_type::multi_threaded);Normalization();ServiceSnapshots();std::cout<<"Service tests passed\n";return 0;}catch(winrt::hresult_error const&error){std::cerr<<winrt::to_string(error.message())<<"\n";return 1;}catch(std::exception const&error){std::cerr<<error.what()<<"\n";return 1;}}
