// Console helper for an already approved integration action. The calling tool
// must obtain any required action-time approval before supplying --approved.
// This executable never starts UI/runtime services, restarts Spotify, or prints
// authentication state, bridge keys, native message tokens, or bridge scripts.
#include "Services.h"
#include "State.h"
#include "NativeHost.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace graft;
using V = JsonValue;
enum class Command { None, Help, Status, SpotifyApply, SpotifyRefreshBackup, InstallNativeHost };
struct Options { Command command=Command::None;std::filesystem::path directory,hostExecutable;std::wstring extensionId;bool approved=false,enableWatcher=false; };

std::wstring Sanitized(std::wstring_view text,size_t limit=8192) {
 std::wstring result;result.reserve(std::min(text.size(),limit));
 for(size_t i=0;i<text.size()&&result.size()<limit;++i){
  wchar_t c=text[i];
  if(c==0x1b){
   if(i+1<text.size()&&text[i+1]==L'['){i+=2;while(i<text.size()&&(text[i]<0x40||text[i]>0x7e))++i;}
   else if(i+1<text.size()&&text[i+1]==L']'){i+=2;while(i<text.size()&&text[i]!=7){if(text[i]==0x1b&&i+1<text.size()&&text[i+1]==L'\\'){++i;break;}++i;}}
   continue;
  }
  if((c<0x20&&c!=L'\n'&&c!=L'\t')||c==0x7f)continue;
  result+=c;
 }
 return result;
}
void Put(JsonObject const& object,wchar_t const* key,std::wstring_view value){object.Insert(key,V::CreateStringValue(Sanitized(value)));}
void Put(JsonObject const& object,wchar_t const* key,bool value){object.Insert(key,V::CreateBooleanValue(value));}
void Emit(JsonObject const& result){std::cout<<winrt::to_string(result.Stringify())<<'\n';}
std::wstring Name(Command command){switch(command){case Command::Help:return L"help";case Command::Status:return L"status";case Command::SpotifyApply:return L"spotify-apply";case Command::SpotifyRefreshBackup:return L"spotify-refresh-backup";case Command::InstallNativeHost:return L"install-native-host";default:return L"invalid";}}
Options Parse(int count,wchar_t** arguments){
 Options result;
 for(int i=1;i<count;++i){std::wstring_view argument=arguments[i];Command selected=Command::None;
  if(argument==L"--help")selected=Command::Help;
  else if(argument==L"--status")selected=Command::Status;
  else if(argument==L"--spotify-apply")selected=Command::SpotifyApply;
  else if(argument==L"--spotify-refresh-backup")selected=Command::SpotifyRefreshBackup;
  else if(argument==L"--install-native-host")selected=Command::InstallNativeHost;
  else if(argument==L"--approved"){if(result.approved)throw std::invalid_argument("Duplicate --approved flag");result.approved=true;continue;}
  else if(argument==L"--enable-watcher"){if(result.enableWatcher)throw std::invalid_argument("Duplicate --enable-watcher flag");result.enableWatcher=true;continue;}
  else if(argument==L"--extension-id"){
   if(!result.extensionId.empty()||i+1>=count)throw std::invalid_argument("--extension-id requires one 32-character extension ID");result.extensionId=arguments[++i];continue;
  }
  else if(argument==L"--host-executable"){
   if(!result.hostExecutable.empty()||i+1>=count)throw std::invalid_argument("--host-executable requires one absolute .exe path");result.hostExecutable=arguments[++i];continue;
  }
  else if(argument==L"--data-directory"){
   if(!result.directory.empty()||i+1>=count)throw std::invalid_argument("--data-directory requires one absolute directory path");
   result.directory=arguments[++i];if(!result.directory.is_absolute())throw std::invalid_argument("--data-directory must be absolute");continue;
  }else throw std::invalid_argument("Unknown argument. Use --help for supported commands");
  if(result.command!=Command::None)throw std::invalid_argument("Choose exactly one command");result.command=selected;
 }
 if(result.command==Command::None)throw std::invalid_argument("A command is required. Use --help");
 bool spotify=result.command==Command::SpotifyApply||result.command==Command::SpotifyRefreshBackup;
 bool mutation=spotify||result.command==Command::InstallNativeHost;
 if(mutation&&!result.approved)throw std::invalid_argument("This operation requires --approved after tool action-time approval");
 if(!mutation&&result.approved)throw std::invalid_argument("--approved is only valid for a mutation command");
 if(!spotify&&result.enableWatcher)throw std::invalid_argument("--enable-watcher is only valid with an approved Spotify apply command");
 if(result.command==Command::InstallNativeHost){
  if(result.extensionId.size()!=32||!IsValidExtensionId(result.extensionId))throw std::invalid_argument("--extension-id must contain exactly 32 lowercase letters a-p");
  if(!result.hostExecutable.is_absolute()||result.hostExecutable.extension()!=L".exe")throw std::invalid_argument("--host-executable must be an absolute .exe path");
 }else if(!result.extensionId.empty()||!result.hostExecutable.empty())throw std::invalid_argument("Extension ID and host executable options are only valid for native-host installation");
 return result;
}
JsonObject SavedHealth(State const& state){
 JsonObject result;Put(result,L"available",false);
 auto path=state.directory()/L"service-health.json";if(!std::filesystem::is_regular_file(path))return result;
 try{
  auto saved=detail::ParseObject(detail::ReadBoundedFile(path,256*1024),256*1024);
  double captured=saved.GetNamedNumber(L"capturedAtUnix",0);
  if(!std::isfinite(captured)||captured<=0)throw std::runtime_error("Snapshot has no valid capture timestamp");
  auto raw=saved.GetNamedObject(L"health");JsonObject health;
  for(auto key:{L"notificationsReady",L"keepAwakeActive",L"spotifyBridgeFresh",L"spotifyBridgeListening",L"spotifyBridgeConfigured",L"spotifySetupApproved",L"spotifyUnsupported",L"spotifyRestartRequested"})try{health.Insert(key,V::CreateBooleanValue(raw.GetNamedBoolean(key)));}catch(...){}
  for(auto key:{L"lastRobloxCheck",L"lastSpotifyBridgeContact",L"lastSpotifyHeartbeat",L"lastNotificationSubmitted",L"lastNotificationShown",L"lastNotificationDismissed",L"lastNotificationClicked"})try{double value=raw.GetNamedNumber(key);if(std::isfinite(value))health.Insert(key,V::CreateNumberValue(value));}catch(...){}
  for(auto key:{L"keepAwakeDetail",L"spotifyStatus",L"spotifyDetail",L"spotifyBridgeVersion",L"spotifyClientVersion",L"robloxStatus",L"lastError"})try{Put(health,key,raw.GetNamedString(key));}catch(...){}
  JsonArray players;
  try{for(auto const& entry:raw.GetNamedArray(L"robloxPlayers")){
   if(players.Size()>=50)break;auto player=entry.GetObject();JsonObject row;
   for(auto key:{L"username",L"location"})try{Put(row,key,player.GetNamedString(key));}catch(...){}
   for(auto key:{L"id",L"presenceType"})try{double value=player.GetNamedNumber(key);if(std::isfinite(value))row.Insert(key,V::CreateNumberValue(value));}catch(...){}
   players.Append(row);
  }}catch(...){}
  health.Insert(L"robloxPlayers",players);
  double now=std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();double age=now-captured;
  Put(result,L"available",true);result.Insert(L"capturedAtUnix",V::CreateNumberValue(captured));result.Insert(L"ageSeconds",V::CreateNumberValue(std::max(0.,age)));Put(result,L"stale",age>10||age< -30);
  Put(result,L"source",std::wstring_view(L"Saved app snapshot; this helper does not collect runtime health."));result.Insert(L"health",health);
 }catch(...){Put(result,L"error",std::wstring_view(L"Saved health snapshot is unreadable or has an unsupported format."));}
 return result;
}
JsonObject Status(State& state,Services& services){
 auto service=services.status();JsonObject result;
 Put(result,L"runtimeServicesStarted",false);
 Put(result,L"runtimeStatus",std::wstring_view(L"This helper does not run watchers or the Spotify listener. Runtime heartbeat and delivery must be verified by the running app."));
 auto connection=state.connectionStatus();Put(result,L"browserConnected",connection.connected);Put(result,L"browserLastSeen",connection.lastSeen);
 auto local=state.local();auto browser=state.browser();
 Put(result,L"nativeHostRegistered",IsNativeHostRegistered(state.directory(),false));
 result.Insert(L"browserExtensionInstalled",V::CreateNullValue());
 Put(result,L"browserInstallationVerification",std::wstring_view(L"Not checked by this helper. Native-host registration does not prove that the extension is installed or connected."));
 try{auto id=local.GetNamedString(L"extensionID");if(IsValidExtensionId(id))Put(result,L"configuredExtensionId",id);}catch(...){}
 auto boolean=[](JsonObject const& object,wchar_t const* key){try{return object.GetNamedBoolean(key,false);}catch(...){return false;}};
 Put(result,L"spotifyWatcherEnabled",boolean(local,L"spotifyWatcherEnabled"));
 Put(result,L"robloxWatcherEnabled",boolean(browser,L"robloxPlayerWatcherEnabled"));
 // Explicit allowlist: never emit arbitrary settings, activity, or status keys.
 for(auto key:{L"spotifyBridgeConfigured",L"spotifySetupApproved"})Put(result,key,boolean(service,key));
 JsonArray friends;for(auto const& entry:services.spotifyFriends()){
  if(entry.ValueType()!=winrt::Windows::Data::Json::JsonValueType::Object)continue;
  auto friend_=entry.GetObject();JsonObject profile;
  try{Put(profile,L"userURI",friend_.GetNamedString(L"userURI"));Put(profile,L"displayName",friend_.GetNamedString(L"displayName"));friends.Append(profile);}catch(...){}
 }
 result.Insert(L"knownSpotifyProfiles",friends);
 result.Insert(L"savedRuntimeHealth",SavedHealth(state));
 return result;
}
}

int wmain(int count,wchar_t** arguments){
 JsonObject result{nullptr};Options options;
 try{
  winrt::init_apartment(winrt::apartment_type::multi_threaded);result=JsonObject();
  options=Parse(count,arguments);Put(result,L"command",Name(options.command));
  if(options.command==Command::Help){
   Put(result,L"ok",true);Put(result,L"usage",std::wstring_view(L"GraftIntegrationCli --status | --spotify-apply --approved [--enable-watcher] | --spotify-refresh-backup --approved [--enable-watcher] | --install-native-host --extension-id <32 letters a-p> --host-executable <absolute .exe> --approved; optional --data-directory <absolute-path>"));
   Put(result,L"restartSpotify",false);Emit(result);return 0;
  }
  State state(options.directory);Services services(state,nullptr);
  Put(result,L"dataDirectory",state.directory().wstring());
  bool success=true;
  if(options.command==Command::InstallNativeHost){
   auto manifest=InstallNativeHost(options.extensionId,options.hostExecutable,state.directory(),false);
   Put(result,L"nativeHostRegistrationWritten",true);Put(result,L"manifestPath",manifest.wstring());Put(result,L"extensionId",options.extensionId);
   if(!IsNativeHostRegistered(state.directory(),false))throw std::runtime_error("Native-host registration was written but did not pass the readback check");
   state.setLocal(L"extensionID",V::CreateStringValue(options.extensionId));
   Put(result,L"nativeHostRegistered",true);Put(result,L"browserConnectionVerifiedForExtensionId",false);result.Insert(L"browserExtensionInstalled",V::CreateNullValue());
   Put(result,L"message",std::wstring_view(L"Registered the supplied extension ID for Chrome only. Browser extension installation and connection have not been verified."));
  }
  else if(options.command!=Command::Status){
   bool refresh=options.command==Command::SpotifyRefreshBackup;
   // Never call Services::start(), ShellExecute, restart, or foreground APIs.
   success=services.setupSpotify(true,false,refresh);
   Put(result,L"spotifyApplied",success);Put(result,L"watcherEnableRequested",options.enableWatcher);
   if(success&&options.enableWatcher)state.setLocal(L"spotifyWatcherEnabled",V::CreateBooleanValue(true));
   Put(result,L"restartSpotify",false);Put(result,L"refreshBackup",refresh);
   if(success)Put(result,L"message",std::wstring_view(L"Applied without restarting Spotify. The bridge loads when Spotify next restarts; live connectivity is not verified by this helper."));
   else{
    auto status=services.status();Put(result,L"error",status.GetNamedString(L"lastError",L"Spotify setup failed. See local Graft activity for diagnostics."));
   }
  }
  Put(result,L"ok",success);result.Insert(L"status",Status(state,services));Emit(result);return success?0:1;
 }catch(std::invalid_argument const& error){
  if(!result)result=JsonObject();Put(result,L"ok",false);Put(result,L"command",Name(options.command));Put(result,L"error",std::wstring(winrt::to_hstring(error.what())));Emit(result);return 2;
 }catch(winrt::hresult_error const& error){
  if(!result)result=JsonObject();Put(result,L"ok",false);Put(result,L"command",Name(options.command));Put(result,L"error",error.message());Emit(result);return 1;
 }catch(std::exception const& error){
  if(!result)result=JsonObject();Put(result,L"ok",false);Put(result,L"command",Name(options.command));Put(result,L"error",std::wstring(winrt::to_hstring(error.what())));Emit(result);return 1;
 }catch(...){
  if(!result)result=JsonObject();Put(result,L"ok",false);Put(result,L"command",Name(options.command));Put(result,L"error",std::wstring_view(L"Integration helper failed."));Emit(result);return 1;
 }
}
