#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "Services.h"
#include "Caffeinate.h"
#include "State.h"
#include "ServiceLogic.h"
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <powrprof.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <mutex>
#include <atomic>
#include <set>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <winrt/Windows.Foundation.Collections.h>
#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"bcrypt.lib")
#pragma comment(lib,"ws2_32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"powrprof.lib")
using namespace winrt;
using namespace Windows::Data::Json;
namespace graft {
namespace {
using J=JsonObject; using A=JsonArray; using V=JsonValue;
double now(){return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();}
std::wstring str(J const&o,std::wstring_view k,std::wstring d=L""){try{return std::wstring(o.GetNamedString(hstring(k),hstring(d)));}catch(...){return d;}}
bool flag(J const&o,std::wstring_view k,bool d=false){try{return o.GetNamedBoolean(hstring(k),d);}catch(...){return d;}}
double num(J const&o,std::wstring_view k,double d=0){try{return o.GetNamedNumber(hstring(k),d);}catch(...){return d;}}
A array(J const&o,std::wstring_view k){try{return o.GetNamedArray(hstring(k),A{});}catch(...){return A{};}}
J clone(J const&o){return J::Parse(o.Stringify());} A clone(A const&o){return A::Parse(o.Stringify());}
void put(J const&o,std::wstring_view k,std::wstring_view v){o.Insert(hstring(k),V::CreateStringValue(hstring(v)));}
void put(J const&o,std::wstring_view k,bool v){o.Insert(hstring(k),V::CreateBooleanValue(v));}
void put(J const&o,std::wstring_view k,double v){o.Insert(hstring(k),V::CreateNumberValue(v));}
std::vector<std::wstring> strings(A const&a,size_t limit){std::vector<std::wstring> v;std::set<std::wstring> seen;for(auto const&x:a){if(v.size()>=limit)break;if(x.ValueType()!=JsonValueType::String)continue;auto s=logic::trim(std::wstring(x.GetString()));if(!s.empty()&&s.size()<=300&&seen.insert(logic::lower(s)).second)v.push_back(s);}return v;}
std::string read(std::filesystem::path const&p,size_t max=16*1024*1024){std::ifstream f(p,std::ios::binary);if(!f)return {};f.seekg(0,std::ios::end);auto length=f.tellg();if(length<0||length>static_cast<std::streamoff>(max))return {};std::string s(static_cast<size_t>(length),'\0');f.seekg(0);if(!f.read(s.data(),s.size()))return {};return s;}
void write(std::filesystem::path const&p,std::string const&s){std::filesystem::create_directories(p.parent_path());auto t=p;t+=L".tmp";{std::ofstream f(t,std::ios::binary|std::ios::trunc);if(!f||!f.write(s.data(),s.size()))throw std::runtime_error("Could not write local Graft data");}if(!MoveFileExW(t.c_str(),p.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Could not replace local Graft data");}
A loadArray(std::filesystem::path const&p){try{auto s=read(p);if(!s.empty()){auto input=A::Parse(to_hstring(s));A result;for(auto const&v:input)if(v.ValueType()==JsonValueType::Object)result.Append(v);return result;}}catch(...){}return A{};}
std::filesystem::path executable(){wchar_t b[32768]{};auto n=GetModuleFileNameW(nullptr,b,32768);return std::wstring(b,n);}
std::wstring errorText(){try{throw;}catch(hresult_error const&e){return std::wstring(e.message());}catch(std::exception const&e){return std::wstring(to_hstring(e.what()));}catch(...){return L"The operation failed.";}}
struct Internet {HINTERNET h{};~Internet(){if(h)WinHttpCloseHandle(h);}Internet(HINTERNET v):h(v){}operator HINTERNET()const{return h;}};
J request(std::wstring const&host,std::wstring const&path,J const*body=nullptr){
 if(host!=L"users.roblox.com"&&host!=L"presence.roblox.com"&&host!=L"games.roblox.com")throw std::runtime_error("Network destination is not allowed");
 Internet session(WinHttpOpen(L"Graft-Windows/1.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));if(!session.h)throw std::runtime_error("Cannot start network request");WinHttpSetTimeouts(session,4000,4000,5000,5000);
 Internet connect(WinHttpConnect(session,host.c_str(),INTERNET_DEFAULT_HTTPS_PORT,0));Internet req(WinHttpOpenRequest(connect,body?L"POST":L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));if(!req.h)throw std::runtime_error("Cannot create network request");
 DWORD disable=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;WinHttpSetOption(req,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable));DWORD redirect=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;WinHttpSetOption(req,WINHTTP_OPTION_REDIRECT_POLICY,&redirect,sizeof(redirect));
 std::string data=body?to_string(body->Stringify()):"";if(!WinHttpSendRequest(req,L"Content-Type: application/json\r\nAccept: application/json\r\n",static_cast<DWORD>(-1),data.empty()?WINHTTP_NO_REQUEST_DATA:data.data(),static_cast<DWORD>(data.size()),static_cast<DWORD>(data.size()),0)||!WinHttpReceiveResponse(req,nullptr))throw std::runtime_error("Could not reach Roblox; check your connection");
 DWORD status=0,n=sizeof(status);WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&n,WINHTTP_NO_HEADER_INDEX);if(status<200||status>=300)throw std::runtime_error(status==404?"Roblox account not found":status==429?"Roblox rate limit reached; Graft will retry":"Roblox request failed");
 std::string out;for(;;){DWORD available=0;if(!WinHttpQueryDataAvailable(req,&available))throw std::runtime_error("Incomplete Roblox response");if(!available)break;if(out.size()+available>1024*1024)throw std::runtime_error("Roblox response exceeded size limit");auto old=out.size();out.resize(old+available);DWORD got=0;if(!WinHttpReadData(req,out.data()+old,available,&got))throw std::runtime_error("Incomplete Roblox response");out.resize(old+got);}return J::Parse(to_hstring(out));
}
J resolve(std::wstring raw){auto entry=logic::normalizeRoblox(raw);if(entry.empty()||entry.size()>100)throw std::runtime_error("Enter a Roblox username, user ID, or profile link");J user;bool digits=entry.find_first_not_of(L"0123456789")==entry.npos;if(digits){if(entry.size()>18)throw std::runtime_error("Invalid Roblox user ID");user=request(L"users.roblox.com",L"/v1/users/"+entry);}else{if(entry.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=entry.npos)throw std::runtime_error("Invalid Roblox username");J b;A names;names.Append(V::CreateStringValue(entry));b.Insert(L"usernames",names);put(b,L"excludeBannedUsers",true);auto response=request(L"users.roblox.com",L"/v1/usernames/users",&b);auto data=array(response,L"data");if(!data.Size())throw std::runtime_error("Roblox account not found");user=data.GetObjectAt(0);}if(num(user,L"id")<=0||str(user,L"name").empty())throw std::runtime_error("Roblox account not found");J result;put(result,L"id",num(user,L"id"));put(result,L"username",str(user,L"name"));return result;}
double filetime(FILETIME const&f){ULARGE_INTEGER u;u.LowPart=f.dwLowDateTime;u.HighPart=f.dwHighDateTime;return static_cast<double>(u.QuadPart)/10000000.-11644473600.;}
double processCreated(DWORD pid){HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!h)return 0;FILETIME c,e,k,u;bool ok=GetProcessTimes(h,&c,&e,&k,&u)!=0;CloseHandle(h);return ok?filetime(c):0;}
bool spotifyRunning(){HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE)return false;PROCESSENTRY32W process{sizeof(process)};bool found=false;for(BOOL more=Process32FirstW(snapshot,&process);more;more=Process32NextW(snapshot,&process))if(_wcsicmp(process.szExeFile,L"Spotify.exe")==0){found=true;break;}CloseHandle(snapshot);return found;}
std::filesystem::path envpath(wchar_t const*name){wchar_t value[32768]{};auto n=GetEnvironmentVariableW(name,value,32768);return n&&n<32768?std::filesystem::path(value):std::filesystem::path{};}
std::filesystem::path spicetify(){std::vector<std::filesystem::path> paths={envpath(L"LOCALAPPDATA")/L"spicetify"/L"spicetify.exe",envpath(L"USERPROFILE")/L"AppData"/L"Local"/L"spicetify"/L"spicetify.exe",envpath(L"USERPROFILE")/L".spicetify"/L"spicetify.exe",envpath(L"APPDATA")/L"spicetify"/L"spicetify.exe"};for(auto const&p:paths)if(std::filesystem::is_regular_file(p))return p;wchar_t b[32768]{};if(SearchPathW(nullptr,L"spicetify.exe",nullptr,32768,b,nullptr))return b;return {};}
struct CommandResult {int exitCode;std::wstring output;};
CommandResult run(std::filesystem::path const&exe,std::wstring args,DWORD timeout=120000,size_t limit=8192,bool privateOutput=false){
 struct Handle{HANDLE value{};~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}};
 SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};Handle input,output;
 if(!CreatePipe(&input.value,&output.value,&security,0)||!SetHandleInformation(input.value,HANDLE_FLAG_INHERIT,0))throw std::runtime_error("Could not capture Spicetify diagnostics");
 Handle nullInput{CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
 std::wstring command=L"\""+exe.wstring()+L"\" "+args;STARTUPINFOEXW startupInfo{};
 auto& startup=startupInfo.StartupInfo;startup.cb=sizeof(startupInfo);
 SIZE_T size=0;InitializeProcThreadAttributeList(nullptr,1,0,&size);
 std::vector<unsigned char> attributes(size);
 startupInfo.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
 if(!InitializeProcThreadAttributeList(startupInfo.lpAttributeList,1,0,&size))throw std::runtime_error("Could not isolate command handles.");
 struct Cleanup{LPPROC_THREAD_ATTRIBUTE_LIST value;~Cleanup(){DeleteProcThreadAttributeList(value);}} cleanup{startupInfo.lpAttributeList};
 HANDLE handles[]={output.value,nullInput.value};
 if(!UpdateProcThreadAttribute(startupInfo.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),nullptr,nullptr))
  throw std::runtime_error("Could not route command output.");
 startup.dwFlags=STARTF_USESHOWWINDOW|STARTF_USESTDHANDLES;startup.wShowWindow=SW_HIDE;startup.hStdOutput=output.value;startup.hStdError=privateOutput?nullInput.value:output.value;startup.hStdInput=nullInput.value;
 PROCESS_INFORMATION process{};if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&startup,&process))throw std::runtime_error("Could not start Spicetify");
 Handle processHandle{process.hProcess},threadHandle{process.hThread};CloseHandle(output.value);output.value=nullptr;
 std::string bytes;auto deadline=GetTickCount64()+timeout;
 auto drain=[&]{for(int chunk=0;chunk<128;++chunk){DWORD available=0;if(!PeekNamedPipe(input.value,nullptr,0,nullptr,&available,nullptr)||!available)break;char buffer[4096];DWORD count=0;if(!ReadFile(input.value,buffer,std::min<DWORD>(available,sizeof(buffer)),&count,nullptr)||!count)break;if(bytes.size()<limit)bytes.append(buffer,std::min<size_t>(count,limit-bytes.size()));}};
 for(;;){drain();DWORD wait=WaitForSingleObject(processHandle.value,50);if(wait==WAIT_OBJECT_0)break;if(wait==WAIT_FAILED)throw std::runtime_error("Could not check Spicetify status");if(GetTickCount64()>=deadline){TerminateProcess(processHandle.value,1);throw std::runtime_error("Spicetify timed out; check Spotify before retrying");}}
 drain();DWORD exit=1;GetExitCodeProcess(processHandle.value,&exit);std::wstring diagnostics;try{diagnostics=logic::trim(std::wstring(to_hstring(bytes)));}catch(...){}
 return {static_cast<int>(exit),diagnostics};
}
std::wstring commandFailure(std::wstring summary,CommandResult const&result){return result.output.empty()?summary:summary+L"\n"+result.output;}
double isoDate(std::wstring const&s){SYSTEMTIME st{};unsigned y,m,d,h,mi,se;if(s.size()<20||s.back()!=L'Z'||swscanf_s(s.c_str(),L"%u-%u-%uT%u:%u:%u",&y,&m,&d,&h,&mi,&se)!=6||y<1970||y>9999)return 0;st.wYear=static_cast<WORD>(y);st.wMonth=static_cast<WORD>(m);st.wDay=static_cast<WORD>(d);st.wHour=static_cast<WORD>(h);st.wMinute=static_cast<WORD>(mi);st.wSecond=static_cast<WORD>(se);FILETIME ft{};if(!SystemTimeToFileTime(&st,&ft))return 0;return filetime(ft);}
std::filesystem::path spotifyConfigDirectory(){auto appdata=envpath(L"APPDATA");if(appdata.empty())throw std::runtime_error("The Windows roaming app data folder is unavailable");return appdata/L"spicetify";}
std::filesystem::path bridgeFile(){return spotifyConfigDirectory()/L"Extensions"/L"graft-spotify-bridge.js";}
bool bridgeConfigured(){std::istringstream input(read(spotifyConfigDirectory()/L"config-xpui.ini"));std::string line;while(std::getline(input,line)){line=logic::asciiTrim(line);if(line.empty()||line[0]=='#'||line[0]==';')continue;auto equal=line.find('=');if(equal==line.npos)continue;auto key=logic::asciiTrim(line.substr(0,equal));std::transform(key.begin(),key.end(),key.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});if(key!="extensions")continue;line=line.substr(equal+1);std::replace(line.begin(),line.end(),'|',' ');std::replace(line.begin(),line.end(),',',' ');std::istringstream values(line);std::string value;while(values>>value)if(value=="graft-spotify-bridge.js")return true;}return false;}
void replaceAll(std::string& value,std::string const& old,std::string const& replacement){for(size_t pos=0;(pos=value.find(old,pos))!=value.npos;pos+=replacement.size())value.replace(pos,old.size(),replacement);}
std::wstring startupValue(){HKEY key{};if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,KEY_QUERY_VALUE,&key)!=ERROR_SUCCESS)return {};wchar_t value[32768]{};DWORD type=0,size=sizeof(value);auto status=RegQueryValueExW(key,L"Graft",nullptr,&type,reinterpret_cast<BYTE*>(value),&size);RegCloseKey(key);return status==ERROR_SUCCESS&&type==REG_SZ?std::wstring(value):std::wstring{};}
DWORD readRegistryDword(wchar_t const*path,wchar_t const*name,DWORD fallback){DWORD value=0,size=sizeof(value);return RegGetValueW(HKEY_CURRENT_USER,path,name,RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS?value:fallback;}
void explorerChanged(){DWORD_PTR result{};SendMessageTimeoutW(HWND_BROADCAST,WM_SETTINGCHANGE,0,reinterpret_cast<LPARAM>(L"ShellState"),SMTO_ABORTIFHUNG,1000,&result);SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);}
}
struct Services::Impl {
 State& state;HWND hwnd;std::filesystem::path dir;std::recursive_mutex mutex;std::mutex pollMutex,spotifySetupMutex;std::atomic_bool running{false},forceRoblox{false},forceSpotify{false},owned{false},listening{false},serverDone{false};std::thread worker,server;HANDLE power=INVALID_HANDLE_VALUE;bool displayRequest=false;double lastPresence=0,lastRoblox=0,lastSpotify=0,lastRepair=0,startedAt=now();std::atomic_uint failures{0};bool seed=true,spotifySeed=true,notificationReady=false;std::wstring configSignature,spotifySignature;std::map<int64_t,logic::Presence> previous;std::map<int64_t,double> lastJoin;std::map<std::wstring,J> identities,latestFriends,activeFriends;std::map<int64_t,std::wstring> gameNames;A events,logs,history;J health;std::string token;SOCKET listener=INVALID_SOCKET;NOTIFYICONDATAW tray{};
 Impl(State&s,HWND w):state(s),hwnd(w),dir(s.directory()),events(loadArray(dir/L"activity.json")),logs(loadArray(dir/L"roblox-presence.json")),history(loadArray(dir/L"spotify-history.json")) {put(health,L"lastError",std::wstring{});token=read(dir/L"spotify-bridge-token",256);if(token.size()!=64||token.find_first_not_of("0123456789abcdef")!=std::string::npos)token.clear();for(auto const&v:loadArray(dir/L"spotify-known-friends.json"))if(v.ValueType()==JsonValueType::Object){auto o=v.GetObject();auto uri=str(o,L"userURI");if(uri.rfind(L"spotify:user:",0)==0)latestFriends[uri]=o;}auto date=now();for(auto const&v:history)if(v.ValueType()==JsonValueType::Object){auto o=v.GetObject();if(num(o,L"endedAt")==0){put(o,L"endedAt",num(o,L"lastObservedAt",num(o,L"startedAt",date)));put(o,L"durationSeconds",std::max(0.,num(o,L"endedAt")-num(o,L"startedAt")));}}}
 ~Impl(){stop();}
 void save(A const&a,wchar_t const*file){write(dir/file,to_string(a.Stringify()));}
 void error(std::wstring const&s){std::lock_guard lock(mutex);put(health,L"lastError",s);}
 void record(std::wstring const&category,std::wstring const&level,std::wstring const&title,std::wstring const&detail,std::wstring const&retry=L"") {std::lock_guard lock(mutex);J event;bool coalesce=false;if(events.Size()){auto old=events.GetObjectAt(0);if(str(old,L"category")==category&&str(old,L"title")==title&&str(old,L"detail")==detail&&str(old,L"level")==level){event=old;coalesce=true;}}if(!coalesce){put(event,L"id",std::to_wstring(static_cast<uint64_t>(now()*1000000)));put(event,L"category",category);put(event,L"level",level);put(event,L"title",title);put(event,L"detail",detail);put(event,L"retry",retry);put(event,L"count",0.);events.InsertAt(0,event);}put(event,L"date",now());put(event,L"count",num(event,L"count")+1);while(events.Size()>200)events.RemoveAtEnd();try{save(events,L"activity.json");}catch(...){error(errorText());}}
 bool ensureNotifications(){std::lock_guard lock(mutex);if(!hwnd||!IsWindow(hwnd))return false;if(!tray.cbSize){tray.cbSize=sizeof(tray);tray.hWnd=hwnd;tray.uID=0x4751;tray.uFlags=NIF_ICON|NIF_TIP;tray.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101));if(!tray.hIcon)tray.hIcon=LoadIconW(nullptr,MAKEINTRESOURCEW(32512));wcscpy_s(tray.szTip,L"Graft");if(!Shell_NotifyIconW(NIM_MODIFY,&tray)&&!Shell_NotifyIconW(NIM_ADD,&tray)){error(L"Windows notification area is not available.");tray.cbSize=0;notificationReady=false;return false;}}notificationReady=true;return true;}
 bool notify(std::wstring const&title,std::wstring const&detail,bool sound=true){std::lock_guard lock(mutex);if(!ensureNotifications())return false;tray.uFlags=NIF_INFO;tray.dwInfoFlags=NIIF_INFO|(sound?0:NIIF_NOSOUND);wcsncpy_s(tray.szInfoTitle,title.c_str(),_TRUNCATE);wcsncpy_s(tray.szInfo,detail.c_str(),_TRUNCATE);if(!Shell_NotifyIconW(NIM_MODIFY,&tray)){Shell_NotifyIconW(NIM_DELETE,&tray);tray.cbSize=0;notificationReady=false;error(L"Windows could not submit the notification.");return false;}put(health,L"lastNotificationSubmitted",now());return true;}
 void releasePower(){
  if(power!=INVALID_HANDLE_VALUE){
   if(displayRequest)PowerClearRequest(power,PowerRequestDisplayRequired);
   PowerClearRequest(power,PowerRequestSystemRequired);
   CloseHandle(power);power=INVALID_HANDLE_VALUE;displayRequest=false;
  }
  put(health,L"keepAwakeActive",false);
 }
 void powerTick(){
  std::lock_guard lock(mutex);
  auto local=state.local();
  auto mode=str(local,L"keepAwakeMode",L"untilTurnedOff");
  auto duration=awake::duration(mode,static_cast<int>(num(local,L"keepAwakeCustomMinutes",60)));
  auto deadline=num(local,L"keepAwakeDeadline");
  auto pid=static_cast<DWORD>(num(local,L"keepAwakeAppPID"));
  auto created=num(local,L"keepAwakeAppLaunchDate");
  bool enabled=flag(local,L"keepAwake");
  if(enabled && (duration<0 || (duration>0 && deadline<=now()) ||
     (mode==L"untilAppQuits" && (!pid || !created || std::abs(processCreated(pid)-created)>.01)))){
   enabled=false;
   releasePower();
   state.setLocal(L"keepAwake",V::CreateBooleanValue(false));
   record(L"system",L"success",L"Keep Awake ended",L"The timer ended or the selected application quit.");
  }
  if(!enabled){releasePower();put(health,L"keepAwakeDetail",std::wstring(L"Off"));return;}
  // Older active sessions requested both, new sessions default to system only.
  bool display=flag(local,L"keepAwakeDisplay",true);
  if(power==INVALID_HANDLE_VALUE || display!=displayRequest){
   releasePower();
   REASON_CONTEXT reason{};reason.Version=POWER_REQUEST_CONTEXT_VERSION;
   reason.Flags=POWER_REQUEST_CONTEXT_SIMPLE_STRING;
   reason.Reason.SimpleReasonString=const_cast<PWSTR>(L"Graft Caffeinate session");
   power=PowerCreateRequest(&reason);
   if(power==INVALID_HANDLE_VALUE || !PowerSetRequest(power,PowerRequestSystemRequired) ||
      (display && !PowerSetRequest(power,PowerRequestDisplayRequired))){
    releasePower();error(L"Windows did not grant a Keep Awake power request.");
    put(health,L"keepAwakeDetail",std::wstring(L"Unable to request Keep Awake"));
    state.setLocal(L"keepAwake",V::CreateBooleanValue(false));return;
   }
   displayRequest=display;
   record(L"system",L"success",L"Keep Awake started",display?L"Keeping Windows and the display awake.":L"Preventing idle sleep. The display can turn off.",L"keepAwake");
  }
  put(health,L"keepAwakeActive",true);
  auto left=static_cast<int>(std::ceil(std::max(0.,deadline-now())));
  auto detail=mode==L"untilAppQuits"?std::wstring(L"Until the selected app quits"):
    duration>0?std::to_wstring(left/60)+L" min "+std::to_wstring(left%60)+L" sec left":std::wstring(L"Until turned off");
  put(health,L"keepAwakeDetail",detail);
 }
 void pollRoblox(){std::unique_lock poll(pollMutex,std::try_to_lock);if(!poll.owns_lock())return;auto browser=state.browser();auto entries=strings(array(browser,L"robloxPlayerWatcherWhitelist"),50);bool eligible=flag(browser,L"robloxPlayerWatcherEnabled")&&!entries.empty()&&state.connectionStatus().connected&&hwnd&&IsWindow(hwnd);std::wstring signature=eligible?L"on":L"off";for(auto const&e:entries)signature+=L"|"+logic::lower(e);if(signature!=configSignature){configSignature=signature;previous.clear();lastJoin.clear();identities.clear();seed=true;}owned=eligible;if(!eligible){std::lock_guard lock(mutex);put(health,L"robloxStatus",std::wstring(flag(browser,L"robloxPlayerWatcherEnabled")?L"Connect the browser bridge and add a player":L"Off"));return;}try{
 std::map<int64_t,std::wstring> names;A ids;for(auto const&e:entries){try{auto key=logic::lower(e);auto it=identities.find(key);J id=it==identities.end()?resolve(e):it->second;identities[key]=id;auto number=static_cast<int64_t>(num(id,L"id"));if(!names.count(number)){names[number]=str(id,L"username");ids.Append(V::CreateNumberValue(static_cast<double>(number)));}}catch(...){}}
 if(!ids.Size())throw std::runtime_error("Could not resolve watched Roblox accounts");J body;body.Insert(L"userIds",ids);auto response=request(L"presence.roblox.com",L"/v1/presence/users",&body);auto rows=array(response,L"userPresences");std::map<int64_t,logic::Presence> next;for(auto const&value:rows){if(value.ValueType()!=JsonValueType::Object)continue;auto o=value.GetObject();logic::Presence s;s.id=static_cast<int64_t>(num(o,L"userId"));if(!names.count(s.id))continue;s.username=names[s.id];s.type=static_cast<int>(num(o,L"userPresenceType"));s.location=str(o,L"lastLocation");s.game=str(o,L"gameId");s.place=static_cast<int64_t>(num(o,L"placeId"));s.universe=static_cast<int64_t>(num(o,L"universeId"));next[s.id]=s;}
 if(next.empty())throw std::runtime_error("Roblox returned no presence data");if(flag(browser,L"robloxPlayerWatcherShowExactGame")){std::wstring missing;for(auto const&[id,s]:next)if(s.type==2&&s.universe&&!gameNames.count(s.universe)){if(!missing.empty())missing+=L",";missing+=std::to_wstring(s.universe);}if(!missing.empty())try{auto games=request(L"games.roblox.com",L"/v1/games?universeIds="+missing);for(auto const&g:array(games,L"data")){auto o=g.GetObject();gameNames[static_cast<int64_t>(num(o,L"id"))]=str(o,L"name");}}catch(...){}for(auto&[id,s]:next)if(s.type==2&&gameNames.count(s.universe))s.location=gameNames[s.universe];}
 if(state.browser().Stringify()!=browser.Stringify()||!state.connectionStatus().connected){seed=true;previous.clear();return;}
 for(auto const&[id,s]:next){auto it=previous.find(id);if(seed||it==previous.end())continue;for(auto const&kind:logic::changes(it->second,s)){J event;put(event,L"date",now());put(event,L"kind",kind);put(event,L"username",s.username);put(event,L"userID",static_cast<double>(id));put(event,L"location",s.location);{std::lock_guard lock(mutex);logs.InsertAt(0,event);while(logs.Size()>1000)logs.RemoveAtEnd();save(logs,L"roblox-presence.json");}bool on=flag(browser,kind==L"online"?L"robloxPlayerWatcherNotifyOnline":kind==L"offline"?L"robloxPlayerWatcherNotifyOffline":L"robloxPlayerWatcherNotifyJoinGame",true);if(!on)continue;if(kind==L"joinGame"&&!logic::allowJoin(now(),lastJoin[id],flag(browser,L"robloxPlayerWatcherAntiSpamEnabled",true)))continue;auto title=s.username+(kind==L"online"?L" is online":kind==L"offline"?L" went offline":s.location.empty()?L" joined a game":L" joined "+s.location);notify(title,kind==L"joinGame"?(s.location.empty()?L"Joined a Roblox experience.":s.location):kind==L"online"?s.location:L"No longer online on Roblox.",flag(state.local(),L"robloxWatcherNotificationSoundEnabled",true));if(kind==L"joinGame")lastJoin[id]=now();}}
 previous=std::move(next);seed=false;failures=0;{std::lock_guard lock(mutex);put(health,L"robloxStatus",L"Watching "+std::to_wstring(names.size())+L" player(s)");put(health,L"lastRobloxCheck",now());A players;for(auto const&[userId,player]:previous){J row;put(row,L"id",static_cast<double>(userId));put(row,L"username",player.username);put(row,L"presenceType",static_cast<double>(player.type));put(row,L"location",player.location);players.Append(row);}health.Insert(L"robloxPlayers",players);}record(L"watchers",names.size()==entries.size()?L"success":L"warning",L"Roblox watcher checked",L"Checked "+std::to_wstring(names.size())+L" of "+std::to_wstring(entries.size())+L" watched players.",names.size()==entries.size()?L"":L"checkRoblox");
 }catch(...){++failures;auto message=errorText();error(message);{std::lock_guard lock(mutex);put(health,L"robloxStatus",std::wstring(L"Retrying"));}record(L"watchers",L"failure",L"Roblox watcher check failed",message,L"checkRoblox");}}
 void closeSession(std::wstring const&uri,double date){for(auto const&v:history){auto o=v.GetObject();if(str(o,L"userURI")==uri&&num(o,L"endedAt")==0){put(o,L"endedAt",date);put(o,L"durationSeconds",std::max(0.,date-num(o,L"startedAt")));}}}
 void beginSession(J const&friend_,double date){auto event=clone(friend_);put(event,L"startedAt",date);put(event,L"lastObservedAt",date);put(event,L"endedAt",0.);put(event,L"durationSeconds",0.);history.InsertAt(0,event);while(history.Size()>5000)history.RemoveAtEnd();}
 void evaluateSpotify(){
  std::lock_guard lock(mutex);auto local=state.local();auto date=now();auto whitelist=strings(array(local,L"spotifyWatcherWhitelist"),100);std::wstring signature=flag(local,L"spotifyWatcherEnabled")?L"on":L"off";for(auto const&s:whitelist)signature+=L"|"+logic::lower(s);
  bool dirty=false;if(signature!=spotifySignature){for(auto const&[uri,o]:activeFriends)closeSession(uri,date);dirty=!activeFriends.empty();activeFriends.clear();spotifySeed=true;spotifySignature=signature;}
  bool fresh=lastSpotify>0&&date-lastSpotify<45;
  if(!fresh){for(auto const&[uri,o]:activeFriends)closeSession(uri,std::max(num(o,L"observedAt",lastSpotify),num(o,L"startedAt")));dirty|=!activeFriends.empty();activeFriends.clear();spotifySeed=true;if(dirty)save(history,L"spotify-history.json");return;}
  if(!flag(local,L"spotifyWatcherEnabled")||whitelist.empty()){if(dirty)save(history,L"spotify-history.json");return;}
  std::set<std::wstring> allowed;for(auto const&w:whitelist)try{allowed.insert(logic::lower(Services::normalizeSpotifyUser(w)));}catch(...){}std::map<std::wstring,J> next;for(auto const&[uri,o]:latestFriends)if(allowed.count(logic::lower(uri))&&logic::listeningFresh(isoDate(str(o,L"activityAt")),date))next[uri]=o;
  for(auto const&[uri,o]:next){auto old=activeFriends.find(uri);bool start=old==activeFriends.end(),changed=!start&&str(old->second,L"trackURI")!=str(o,L"trackURI");if(start||changed){dirty=true;if(changed)closeSession(uri,date);beginSession(o,date);if(!spotifySeed&&flag(local,start?L"spotifyWatcherNotifyStarted":L"spotifyWatcherNotifyTrackChanges",true))notify(str(o,L"displayName")+(start?L" started listening":L" changed tracks"),str(o,L"trackName")+L" by "+str(o,L"artistName"),flag(local,L"spotifyWatcherNotificationSoundEnabled",true));}}
  for(auto const&[uri,o]:activeFriends)if(!next.count(uri)){dirty=true;closeSession(uri,date);if(!spotifySeed&&flag(local,L"spotifyWatcherNotifyStopped",true))notify(str(o,L"displayName")+L" stopped listening",L"Last played "+str(o,L"trackName"),flag(local,L"spotifyWatcherNotificationSoundEnabled",true));}
  activeFriends=std::move(next);spotifySeed=false;
  for(auto const&v:history){auto o=v.GetObject();if(num(o,L"endedAt")==0)put(o,L"lastObservedAt",date);}
  while(history.Size()&&num(history.GetObjectAt(history.Size()-1),L"startedAt")<date-30*86400){history.RemoveAtEnd();dirty=true;}if(dirty)save(history,L"spotify-history.json");
 }
 void ingest(J const&payload){std::lock_guard lock(mutex);put(health,L"lastSpotifyBridgeContact",now());put(health,L"spotifyClientVersion",str(payload,L"spotifyVersion"));put(health,L"spotifyBridgeVersion",str(payload,L"bridgeVersion"));if(str(payload,L"capability")!=L"ready"){lastSpotify=0;put(health,L"spotifyUnsupported",true);put(health,L"spotifyDetail",str(payload,L"error",L"Spotify does not expose friend activity in this version."));evaluateSpotify();return;}lastSpotify=now();put(health,L"spotifyUnsupported",false);for(auto const&v:array(payload,L"friends")){auto o=clone(v.GetObject());put(o,L"observedAt",lastSpotify);latestFriends[str(o,L"userURI")]=o;}while(latestFriends.size()>200)latestFriends.erase(latestFriends.begin());A known;for(auto const&[uri,o]:latestFriends)known.Append(o);save(known,L"spotify-known-friends.json");put(health,L"spotifyDetail",std::wstring(L"Fresh friend activity received from Spotify."));evaluateSpotify();}
 bool validPayload(J const&p){auto friends=array(p,L"friends");if(friends.Size()>100||str(p,L"bridgeVersion").empty()||str(p,L"bridgeVersion").size()>32||(str(p,L"capability")!=L"ready"&&str(p,L"capability")!=L"unsupported"))return false;auto observed=isoDate(str(p,L"observedAt"));if(observed<=0||observed>now()+30||observed<now()-300)return false;std::set<std::wstring> seen;for(auto const&v:friends){if(v.ValueType()!=JsonValueType::Object)return false;auto o=v.GetObject();for(auto const*key:{L"userURI",L"displayName",L"trackURI",L"trackName",L"artistName",L"activityAt"})if(str(o,key).empty()||str(o,key).size()>2048)return false;auto uri=str(o,L"userURI");if(uri.rfind(L"spotify:user:",0)!=0||str(o,L"trackURI").rfind(L"spotify:track:",0)!=0||!seen.insert(uri).second||isoDate(str(o,L"activityAt"))<=0)return false;}return true;}
 void serve(){
  init_apartment(apartment_type::multi_threaded);WSADATA ws{};if(WSAStartup(MAKEWORD(2,2),&ws)){error(L"Windows networking is unavailable.");return;}
  listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);BOOL exclusive=TRUE;
  if(listener!=INVALID_SOCKET)setsockopt(listener,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<char*>(&exclusive),sizeof(exclusive));
  sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);addr.sin_port=htons(27492);
  if(listener==INVALID_SOCKET||bind(listener,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))||listen(listener,4)){
   error(L"Spotify bridge port 27492 is unavailable.");if(listener!=INVALID_SOCKET)closesocket(listener);listener=INVALID_SOCKET;WSACleanup();return;
  }
  listening=true;double rateWindow=now();unsigned count=0;
  while(running){
   fd_set fds;FD_ZERO(&fds);FD_SET(listener,&fds);timeval tv{0,200000};if(select(0,&fds,nullptr,nullptr,&tv)<=0)continue;
   SOCKET client=accept(listener,nullptr,nullptr);if(client==INVALID_SOCKET)continue;
   DWORD timeout=1500;setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),sizeof(timeout));setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<char*>(&timeout),sizeof(timeout));
   int code=400;std::string raw;char buffer[8192];double accepted=now();
   while(raw.size()<=256*1024&&now()-accepted<3&&running){
    int got=recv(client,buffer,sizeof(buffer),0);if(got<=0)break;raw.append(buffer,got);
    auto parsed=logic::parseHttp(raw);
    if(parsed){
     auto&r=*parsed;if(now()-rateWindow>=60){rateWindow=now();count=0;}
     if(++count>30)code=429;
     else if(r.path!="/v1/spotify/friends-snapshot")code=404;
     else if(r.headers["origin"]!="https://xpui.app.spotify.com"||r.headers["host"]!="127.0.0.1:27492")code=401;
     else if(r.method=="OPTIONS")code=204;
     else if(r.method!="POST")code=405;
     else{
      std::string expected;{std::lock_guard lock(mutex);expected=token;}
      if(expected.empty()||!logic::tokenEquals(r.headers["x-graft-bridge-token"],expected))code=401;
      else try{auto payload=J::Parse(to_hstring(r.body));if(validPayload(payload)){ingest(payload);code=200;}}catch(...){}
     }
     break;
    }
    if(auto total=logic::expectedHttpSize(raw);total&&raw.size()>=*total)break;
   }
   if(raw.size()>256*1024)code=413;
   std::string body=code==200?"{\"ok\":true}":"";
   std::string response="HTTP/1.1 "+std::to_string(code)+" "+(code==200?"OK":code==204?"No Content":"Error")+"\r\nContent-Type: application/json\r\nContent-Length: "+std::to_string(body.size())+"\r\nAccess-Control-Allow-Origin: https://xpui.app.spotify.com\r\nAccess-Control-Allow-Headers: Content-Type, X-Graft-Bridge-Token\r\nAccess-Control-Allow-Methods: POST, OPTIONS\r\nAccess-Control-Allow-Private-Network: true\r\nConnection: close\r\n\r\n"+body;
   for(size_t sent=0;sent<response.size();){int bytes=send(client,response.data()+sent,static_cast<int>(response.size()-sent),0);if(bytes<=0)break;sent+=bytes;}
   shutdown(client,SD_BOTH);closesocket(client);
  }
  listening=false;closesocket(listener);listener=INVALID_SOCKET;WSACleanup();
 }
 std::thread robloxWorker;std::atomic_bool pollBusy{false};
 double lastMaintenanceAttempt=0;
 std::thread repairWorker;std::atomic_bool repairBusy{false};
 bool setupSpotify(bool approved,bool restartSpotify=false,bool refreshBackup=false){
  if(!approved)return false;std::unique_lock setupLock(spotifySetupMutex,std::try_to_lock);if(!setupLock.owns_lock())throw std::runtime_error("Spotify setup is already running");
  record(L"Spotify",L"info",L"Spotify repair started",refreshBackup?L"Refreshing Spicetify's vanilla Spotify backup, then applying Graft's bridge while preserving configured customizations.":L"Applying Graft's bridge to the existing Spicetify installation.");
  try{
   auto tool=spicetify();if(tool.empty())throw std::runtime_error("Install Spicetify before setting up Spotify Friend Watcher");
   auto appDirectory=executable().parent_path();auto source=read(appDirectory/L"resources"/L"graft-spotify-bridge.js");if(source.empty())source=read(appDirectory/L"graft-spotify-bridge.js");
   if(source.empty()||source.find("__GRAFT_BRIDGE_TOKEN__")==source.npos||source.find("__GRAFT_BRIDGE_PORT__")==source.npos)throw std::runtime_error("Graft's Spotify bridge resource is missing or invalid");
   std::string bridgeToken;{std::lock_guard lock(mutex);bridgeToken=token;}
   if(bridgeToken.empty()){unsigned char bytes[32]{};if(BCryptGenRandom(nullptr,bytes,sizeof(bytes),BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0)throw std::runtime_error("Could not create a secure bridge key");constexpr char hex[]="0123456789abcdef";for(auto byte:bytes){bridgeToken+=hex[byte>>4];bridgeToken+=hex[byte&15];}write(dir/L"spotify-bridge-token",bridgeToken);{std::lock_guard lock(mutex);token=bridgeToken;}}
   replaceAll(source,"__GRAFT_BRIDGE_TOKEN__",bridgeToken);replaceAll(source,"__GRAFT_BRIDGE_PORT__","27492");write(bridgeFile(),source);
   if(!bridgeConfigured()){auto configured=run(tool,L"config extensions graft-spotify-bridge.js");if(configured.exitCode!=0)throw hresult_error(E_FAIL,commandFailure(L"Spicetify could not enable Graft's extension.",configured));}
   auto applyArguments=std::wstring(restartSpotify?L"":L"-n ")+(refreshBackup?L"backup apply":L"apply");auto applied=run(tool,applyArguments);if(applied.exitCode!=0)throw hresult_error(E_FAIL,commandFailure(L"Spicetify could not apply the bridge. Check its diagnostics below; a Spotify update may require running spicetify -n backup apply before retrying.",applied));
   state.setLocal(L"spotifySetupApproved",V::CreateBooleanValue(true));
   {std::lock_guard lock(mutex);put(health,L"spotifyDetail",restartSpotify?std::wstring(L"Bridge applied. Keep Spotify open; a fresh heartbeat will confirm connection."):std::wstring(L"Bridge applied without restarting Spotify. Restart Spotify when convenient to load the changes."));put(health,L"spotifyRestartRequested",restartSpotify);put(health,L"spotifyUnsupported",false);lastRepair=now();}
   record(L"Spotify",L"success",L"Spotify repair applied",restartSpotify?L"Waiting for a fresh Spotify heartbeat to confirm connection.":L"Applied without restarting Spotify. Changes load when Spotify next restarts.",L"checkSpotify");return true;
  }catch(...){auto message=errorText();error(message);record(L"Spotify",L"failure",L"Spotify repair failed",message,L"repairSpotify");return false;}
 }
 void tick(){
  init_apartment(apartment_type::multi_threaded);
  while(running){
   try{
    powerTick();auto local=state.local();
    {
     std::lock_guard lock(mutex);
     if(serverDone.exchange(false)&&server.joinable())server.join();
     if(flag(local,L"spotifyWatcherEnabled")&&!token.empty()&&!server.joinable())server=std::thread([this]{try{serve();}catch(...){error(errorText());}listening=false;serverDone=true;});
    }
    evaluateSpotify();
    unsigned backoff=30U*(1U<<std::min(3U,failures.load()));
    bool requested=forceRoblox.exchange(false);
    if((now()-lastRoblox>=backoff||requested)&&!pollBusy.exchange(true)){
     lastRoblox=now();if(robloxWorker.joinable())robloxWorker.join();
     robloxWorker=std::thread([this]{try{init_apartment(apartment_type::multi_threaded);pollRoblox();}catch(...){error(errorText());}pollBusy=false;});
    }
    if(now()-lastPresence>=2){
     bool ready=ensureNotifications();state.publishPresence(ready,owned.load()&&ready);lastPresence=now();
     if(ready)for(auto const&n:state.drainNotifications())notify(str(n,L"title"),str(n,L"message"));
    }
    bool fresh,autoRepair;
    {
     std::lock_guard lock(mutex);fresh=lastSpotify>0&&now()-lastSpotify<45;
     autoRepair=flag(local,L"spotifyAutoRepairEnabled")&&flag(local,L"spotifySetupApproved")&&flag(local,L"spotifyWatcherEnabled")&&!fresh&&now()-std::max(startedAt,lastSpotify)>90&&now()-lastRepair>300;
    }
    bool maintenance=flag(local,L"spotifyAutoUpdateEnabled")&&flag(local,L"spotifySetupApproved")&&
     flag(local,L"spotifyWatcherEnabled")&&now()>=num(local,L"spotifyNextUpdateCheck")&&now()-lastMaintenanceAttempt>=60;
    if((autoRepair||maintenance)&&!repairBusy.exchange(true)){
     if(repairWorker.joinable())repairWorker.join();
     if(maintenance)lastMaintenanceAttempt=now();
     if(autoRepair){std::lock_guard lock(mutex);lastRepair=now();}
     repairWorker=std::thread([this,maintenance,autoRepair]{
      try{
       init_apartment(apartment_type::multi_threaded);
       if(spotifyRunning()&&bridgeConfigured()){
        bool changed=false;
        if(maintenance){
         std::unique_lock setupLock(spotifySetupMutex);
         auto prefs=state.local();auto tool=spicetify();
         if(flag(prefs,L"spotifyAutoUpdateEnabled")&&flag(prefs,L"spotifySetupApproved")&&!tool.empty()){
          state.setLocal(L"spotifyNextUpdateCheck",V::CreateNumberValue(now()+6*3600));
          auto before=run(tool,L"-v");auto upgrade=run(tool,L"-n upgrade");
          if(upgrade.exitCode==0){
           auto after=run(tool,L"-v");
           changed=before.exitCode==0&&after.exitCode==0&&before.output!=after.output;
           state.setLocal(L"spotifyNextUpdateCheck",V::CreateNumberValue(now()+24*3600));
           record(L"Spotify",L"success",L"Spicetify maintenance",changed?L"Updated Spicetify.":L"Update check completed.");
          }else record(L"Spotify",L"warning",L"Spicetify update failed",L"Graft will retry in six hours.");
         }
        }
        auto prefs=state.local();
        if((changed||(autoRepair&&flag(prefs,L"spotifyAutoRepairEnabled")))&&flag(prefs,L"spotifySetupApproved")&&flag(prefs,L"spotifyWatcherEnabled"))setupSpotify(true);
       }
      }catch(...){error(errorText());}
      repairBusy=false;
     });
    }
    if(forceSpotify.exchange(false))record(L"Spotify",fresh?L"success":L"warning",L"Spotify watcher checked",fresh?L"Friend activity is current.":L"No fresh Spotify activity. Open Spotify or use Setup / Repair.",fresh?L"":L"checkSpotify");
   }catch(...){error(errorText());}
   for(int i=0;i<10&&running;++i)std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  std::lock_guard lock(mutex);releasePower();
 }
 void start(){if(running.exchange(true))return;worker=std::thread([this]{tick();});}
 void stop(){if(!running.exchange(false)){std::lock_guard lock(mutex);releasePower();return;}if(worker.joinable())worker.join();if(server.joinable())server.join();if(robloxWorker.joinable())robloxWorker.join();if(repairWorker.joinable())repairWorker.join();try{state.clearPresence();}catch(...){}std::lock_guard lock(mutex);for(auto const&[uri,o]:activeFriends)closeSession(uri,now());try{save(history,L"spotify-history.json");}catch(...){}if(tray.cbSize){Shell_NotifyIconW(NIM_DELETE,&tray);tray.cbSize=0;}}
};

Services::Services(State& state,HWND window):p(std::make_unique<Impl>(state,window)){}
Services::~Services()=default;
J Services::providerUsage(std::wstring const& provider){
 if(provider!=L"claude"&&provider!=L"cursor")throw std::runtime_error("Unknown AI provider");
 auto paths=envpath(L"PATH").wstring();wchar_t exe[32768]{};
 auto length=paths.empty()?0:SearchPathW(paths.c_str(),L"codexbar.exe",nullptr,32768,exe,nullptr);
 if(!length||length>=32768)
  throw std::runtime_error("Install CodexBar CLI on PATH and configure this provider.");
 auto reply=run(exe,L"usage --provider "+provider+L" --format json --json-only",25000,256001,true);
 if(reply.exitCode||reply.output.empty()||reply.output.size()>256000)throw std::runtime_error("Check your CodexBar provider settings.");
 return parseProviderUsage(provider,reply.output);
}
J Services::parseProviderUsage(std::wstring const& provider,std::wstring const& json){
 auto data=V::Parse(json);A entries;
 if(data.ValueType()==JsonValueType::Array)entries=data.GetArray();else entries.Append(data);
 J result;A windows;
 for(auto const& value:entries){
  if(value.ValueType()!=JsonValueType::Object||str(value.GetObject(),L"provider")!=provider)continue;
  auto usage=value.GetObject().GetNamedObject(L"usage",J{});
  for(auto key:{L"primary",L"secondary"}){
   if(provider!=L"claude"&&std::wstring_view(key)==L"secondary")continue;
   auto slot=usage.GetNamedObject(key,J{});
   auto used=num(slot,L"usedPercent",-1);auto reset=isoDate(str(slot,L"resetsAt"));
   if(used<0||!std::isfinite(used)||reset<=now())continue;
   J window;put(window,L"remainingPercent",100.-std::min(100.,used));put(window,L"resetsAt",reset);
   windows.Append(window);
  }
  break;
 }
 result.Insert(L"windows",windows);return result;
}
void Services::start(){p->start();}
void Services::stop(){p->stop();}
void Services::refresh(){if(p->running)p->powerTick();}
void Services::checkRoblox(){p->forceRoblox=true;}
void Services::checkSpotify(){p->forceSpotify=true;}
bool Services::sendTestNotification(){
 bool submitted=p->notify(L"Graft notification test",L"This is a test notification from Graft. Windows notification settings control whether it appears.",false);
 p->record(L"System",submitted?L"info":L"failure",L"Test notification",submitted?L"Submitted to Windows. Delivery has not yet been confirmed.":L"Windows did not accept the test notification.");
 return submitted;
}
void Services::notificationEvent(UINT event){
 std::lock_guard lock(p->mutex);
 if(event==NIN_BALLOONSHOW){put(p->health,L"lastNotificationShown",now());p->record(L"System",L"success",L"Windows displayed a notification",L"The Windows notification area reported that Graft's notification appeared.");}
 else if(event==NIN_BALLOONTIMEOUT||event==NIN_BALLOONUSERCLICK){put(p->health,L"lastNotificationDismissed",now());if(event==NIN_BALLOONUSERCLICK)put(p->health,L"lastNotificationClicked",now());}
}
void Services::record(std::wstring const&category,std::wstring const&severity,std::wstring const&title,std::wstring const&detail,std::wstring const&retry){p->record(category,severity,title,detail,retry);}
J Services::resolveRoblox(std::wstring const&entry){return resolve(entry);}
J Services::status(){
 std::lock_guard lock(p->mutex);auto result=clone(p->health);auto local=p->state.local();
 put(result,L"notificationsReady",p->notificationReady&&p->hwnd&&IsWindow(p->hwnd));
 put(result,L"showHiddenFinderFiles",readRegistryDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",L"Hidden",2)==1);
 put(result,L"hideDesktopIcons",readRegistryDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",L"HideIcons",0)!=0);
 put(result,L"startupEnabled",startupValue()==L"\""+executable().wstring()+L"\"");
 bool fresh=p->lastSpotify>0&&now()-p->lastSpotify<45;
 put(result,L"spotifyBridgeFresh",fresh);put(result,L"spotifyBridgeListening",p->listening.load());
 bool configured=bridgeConfigured()&&std::filesystem::is_regular_file(bridgeFile());
 put(result,L"spotifyBridgeConfigured",configured);put(result,L"spotifySetupApproved",flag(local,L"spotifySetupApproved"));
 std::wstring spotifyStatus;
 if(!flag(local,L"spotifyWatcherEnabled"))spotifyStatus=L"Off";
 else if(spicetify().empty())spotifyStatus=L"Spicetify required";
 else if(!configured||p->token.empty())spotifyStatus=L"Setup required";
 else if(flag(result,L"spotifyUnsupported"))spotifyStatus=L"Unsupported by this Spotify version";
 else if(str(result,L"spotifyBridgeVersion")!=L"3"&&!str(result,L"spotifyBridgeVersion").empty())spotifyStatus=L"Repair required";
 else if(fresh)spotifyStatus=L"Connected";
 else spotifyStatus=L"Waiting for Spotify";
 put(result,L"spotifyStatus",spotifyStatus);put(result,L"lastSpotifyHeartbeat",p->lastSpotify);
 if(!result.HasKey(L"robloxStatus"))put(result,L"robloxStatus",std::wstring(L"Off"));
 return result;
}
A Services::activity(std::wstring query,std::wstring category,bool problemsOnly){
 std::lock_guard lock(p->mutex);A result;query=logic::lower(logic::trim(query));category=logic::lower(category);
 for(auto const&v:p->events){auto o=v.GetObject();auto raw=logic::lower(str(o,L"category"));std::wstring mapped=raw;
  if(raw==L"watchers")mapped=logic::lower(str(o,L"title")).find(L"roblox")!=std::wstring::npos?L"roblox":L"spotify";
  else if(raw==L"system"&&logic::lower(str(o,L"title")).find(L"keep awake")!=std::wstring::npos)mapped=L"keep awake";
  if(!category.empty()&&mapped!=category)continue;
  auto level=str(o,L"level");if(problemsOnly&&level!=L"warning"&&level!=L"failure")continue;
  auto searchable=logic::lower(str(o,L"title")+L" "+str(o,L"detail")+L" "+mapped);if(!query.empty()&&searchable.find(query)==searchable.npos)continue;
  result.Append(clone(o));
 }
 return result;
}
A Services::robloxLogs(){
 std::lock_guard lock(p->mutex);A result;
 for(auto const&v:p->logs){auto o=clone(v.GetObject());auto kind=str(o,L"kind");auto name=str(o,L"username");auto location=str(o,L"location");
  put(o,L"title",name+(kind==L"online"?L" is online":kind==L"offline"?L" went offline":L" joined a game"));
  put(o,L"detail",location.empty()?L"Roblox presence changed.":location);result.Append(o);
 }return result;
}
A Services::spotifyHistory(){
 std::lock_guard lock(p->mutex);A result;auto date=now();
 for(auto const&v:p->history){auto o=clone(v.GetObject());auto start=num(o,L"startedAt");if(start<date-30*86400)continue;
  auto end=num(o,L"endedAt");auto duration=std::max(0.,(end?end:date)-start);put(o,L"date",start);put(o,L"durationSeconds",duration);
  put(o,L"title",str(o,L"displayName")+L" · "+str(o,L"trackName"));
  put(o,L"detail",str(o,L"artistName")+L" · "+std::to_wstring(static_cast<int>(duration/60))+L" min"+(end?L"":L" · Listening now"));result.Append(o);
 }return result;
}
A Services::spotifyFriends(){std::lock_guard lock(p->mutex);A result;for(auto const&[uri,o]:p->latestFriends)result.Append(clone(o));return result;}
void Services::clearRobloxLogs(){std::lock_guard lock(p->mutex);p->logs.Clear();p->save(p->logs,L"roblox-presence.json");}
void Services::clearSpotifyHistory(){std::lock_guard lock(p->mutex);p->history.Clear();p->activeFriends.clear();p->spotifySeed=true;p->save(p->history,L"spotify-history.json");}
std::wstring Services::normalizeSpotifyUser(std::wstring const&entry){
 auto value=logic::trim(entry);constexpr std::wstring_view url=L"https://open.spotify.com/user/",uri=L"spotify:user:";
 if(value.rfind(url,0)==0)value=value.substr(url.size());else if(value.rfind(uri,0)==0)value=value.substr(uri.size());
 if(auto end=value.find_first_of(L"?#");end!=value.npos)value.resize(end);
 while(!value.empty()&&value.back()==L'/')value.pop_back();
 if(value.empty()||value.size()>200||value.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")!=value.npos)throw std::runtime_error("Enter a Spotify user ID or a Spotify profile URL");
 return std::wstring(uri)+value;
}
A Services::runningApps(){
 struct Context{std::map<DWORD,std::wstring> rows;};Context context;
 EnumWindows([](HWND window,LPARAM data)->BOOL{
  if(!IsWindowVisible(window)||GetWindow(window,GW_OWNER))return TRUE;wchar_t title[1024]{};if(!GetWindowTextW(window,title,1024))return TRUE;
  DWORD pid=0;GetWindowThreadProcessId(window,&pid);if(pid&&pid!=GetCurrentProcessId())reinterpret_cast<Context*>(data)->rows.try_emplace(pid,title);return TRUE;
 },reinterpret_cast<LPARAM>(&context));
 A result;for(auto const&[pid,title]:context.rows){if(processCreated(pid)<=0)continue;J row;put(row,L"pid",static_cast<double>(pid));put(row,L"name",title);result.Append(row);}return result;
}
bool Services::beginKeepAwake(std::wstring const&mode,DWORD pid,int minutes){
 std::lock_guard lock(p->mutex);
 auto local=p->state.local();
 if(!minutes)minutes=static_cast<int>(num(local,L"keepAwakeCustomMinutes",60));
 auto length=awake::duration(mode,minutes);
 if(length<0)throw std::runtime_error("Choose a valid mode and 1 to 240 minutes.");
 double created=0;
 if(mode==L"untilAppQuits"){
  created=processCreated(pid);
  if(!pid||!created)throw std::runtime_error("Choose an application that is still running.");
 }
 J changes;put(changes,L"keepAwake",true);put(changes,L"keepAwakeMode",mode);
 put(changes,L"keepAwakeDisplay",flag(local,L"keepAwakeDisplay",flag(local,L"keepAwake")));
 if(mode==L"custom")put(changes,L"keepAwakeCustomMinutes",static_cast<double>(minutes));
 put(changes,L"keepAwakeDeadline",length?now()+length*60:0.);
 put(changes,L"keepAwakeAppPID",static_cast<double>(pid));put(changes,L"keepAwakeAppLaunchDate",created);
 p->state.updateLocal(changes);p->powerTick();
 return flag(p->health,L"keepAwakeActive");
}
bool Services::extendKeepAwake(int minutes){
 std::lock_guard lock(p->mutex);
 if(!awake::validMinutes(minutes)||!flag(p->health,L"keepAwakeActive"))return false;
 bool changed=false;
 p->state.mutate([&](J const&root){
  auto local=root.GetNamedObject(L"windowsSettings");auto deadline=num(local,L"keepAwakeDeadline");
  if(!flag(local,L"keepAwake")||deadline<=now())return;
  put(local,L"keepAwakeDeadline",deadline+minutes*60);changed=true;
 });
 if(changed){p->powerTick();p->record(L"system",L"success",L"Keep Awake extended",std::to_wstring(minutes)+L" minutes added.");}
 return changed;
}
void Services::endKeepAwake(){
 std::lock_guard lock(p->mutex);
 J changes;put(changes,L"keepAwake",false);put(changes,L"keepAwakeDeadline",0.);
 p->state.updateLocal(changes);p->powerTick();
 p->record(L"system",L"success",L"Keep Awake ended",L"Stopped by user.");
}
int Services::caffeinate(unsigned command,int minutes){
 using namespace awake;
 std::lock_guard lock(p->mutex);
 p->powerTick();
 if(command==awake::start){
  if(!validMinutes(minutes))return failed;
  if(flag(p->health,L"keepAwakeActive"))return alreadyOn;
  if(!beginKeepAwake(L"custom",0,minutes))return failed;
 }else if(command==extend){
  if(!extendKeepAwake(minutes))return noTimer;
 }else if(command==awake::end)endKeepAwake();
 else if(command!=awake::status)return failed;
 if(!flag(p->health,L"keepAwakeActive"))return off;
 auto local=p->state.local();
 if(str(local,L"keepAwakeMode")==L"untilAppQuits")return application;
 auto deadline=num(local,L"keepAwakeDeadline");
 return deadline>0?timerBase+static_cast<int>(std::ceil(std::max(0.,deadline-now())/60)):indefinite;
}
bool Services::setupSpotify(bool approved,bool restartSpotify,bool refreshBackup){return p->setupSpotify(approved,restartSpotify,refreshBackup);}
bool Services::removeSpotify(bool approved,bool restartSpotify){
 if(!approved)return false;std::unique_lock setupLock(p->spotifySetupMutex,std::try_to_lock);if(!setupLock.owns_lock())throw std::runtime_error("Spotify setup is already running");
 try{auto tool=spicetify();if(tool.empty())throw std::runtime_error("Spicetify was not found. Remove Graft's bridge after restoring the Spicetify installation.");
  auto removed=run(tool,L"config extensions graft-spotify-bridge.js-");if(removed.exitCode!=0)throw hresult_error(E_FAIL,commandFailure(L"Spicetify could not remove Graft's extension entry.",removed));
  std::error_code error;std::filesystem::remove(bridgeFile(),error);if(error)throw std::runtime_error("Could not remove Graft's bridge file");
  p->state.setLocal(L"spotifySetupApproved",V::CreateBooleanValue(false));
  p->state.setLocal(L"spotifyAutoUpdateEnabled",V::CreateBooleanValue(false));
  p->state.setLocal(L"spotifyAutoRepairEnabled",V::CreateBooleanValue(false));
  p->state.setLocal(L"spotifyWatcherEnabled",V::CreateBooleanValue(false));
  auto applied=run(tool,restartSpotify?L"apply":L"-n apply");if(applied.exitCode!=0)throw hresult_error(E_FAIL,commandFailure(L"The Graft bridge was removed, but Spicetify could not apply the change. Run spicetify -n apply to finish.",applied));
  p->record(L"Spotify",L"success",L"Spotify bridge removed",restartSpotify?L"Graft's extension was removed; other Spicetify extensions were preserved.":L"Graft's extension was removed without restarting Spotify. The removal takes effect when Spotify next restarts.");return true;
 }catch(...){auto message=errorText();p->error(message);p->record(L"Spotify",L"failure",L"Spotify bridge removal failed",message);return false;}
}
bool Services::setStartup(bool enabled,bool approved){
 if(!approved)return false;HKEY key{};if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)return false;
 auto command=L"\""+executable().wstring()+L"\"";auto existing=startupValue();LONG status=ERROR_SUCCESS;
 if(!existing.empty()&&existing!=command){RegCloseKey(key);p->error(L"A different application already owns the Graft startup entry.");return false;}
 if(enabled)status=RegSetValueExW(key,L"Graft",0,REG_SZ,reinterpret_cast<BYTE const*>(command.c_str()),static_cast<DWORD>((command.size()+1)*sizeof(wchar_t)));
 else status=RegDeleteValueW(key,L"Graft");RegCloseKey(key);
 bool ok=status==ERROR_SUCCESS||(!enabled&&status==ERROR_FILE_NOT_FOUND);if(ok){p->state.setLocal(L"openOnStartup",V::CreateBooleanValue(enabled));p->record(L"System",L"success",L"Startup behavior updated",enabled?L"Graft will start when you sign in.":L"Graft will no longer start automatically.");}return ok;
}
bool Services::setExplorerHidden(bool enabled,bool approved){
 if(!approved)return false;SHELLSTATE shell{};shell.fShowAllObjects=enabled;SHGetSetSettings(&shell,SSF_SHOWALLOBJECTS,TRUE);SHELLSTATE verified{};SHGetSetSettings(&verified,SSF_SHOWALLOBJECTS,FALSE);if(static_cast<bool>(verified.fShowAllObjects)!=enabled)return false;
 p->state.setLocal(L"showHiddenFinderFiles",V::CreateBooleanValue(enabled));explorerChanged();p->record(L"System",L"success",L"Hidden files setting updated",enabled?L"Explorer will show hidden files.":L"Explorer will hide hidden files.");return true;
}
bool Services::setDesktopIcons(bool visible,bool approved){
 if(!approved)return false;SHELLSTATE shell{};shell.fHideIcons=!visible;SHGetSetSettings(&shell,SSF_HIDEICONS,TRUE);SHELLSTATE verified{};SHGetSetSettings(&verified,SSF_HIDEICONS,FALSE);if(static_cast<bool>(verified.fHideIcons)==visible)return false;
 p->state.setLocal(L"hideDesktopIcons",V::CreateBooleanValue(!visible));explorerChanged();p->record(L"System",L"success",L"Desktop icons setting updated",visible?L"Desktop icons are visible.":L"Desktop icons are hidden.");return true;
}
void Services::retry(std::wstring const&action){if(action==L"checkRoblox")checkRoblox();else if(action==L"checkSpotify")checkSpotify();else if(action==L"keepAwake"){
 auto local=p->state.local();auto mode=str(local,L"keepAwakeMode",L"oneHour");auto pid=static_cast<DWORD>(num(local,L"keepAwakeAppPID"));
 if(mode==L"untilAppQuits"&&(!pid||!num(local,L"keepAwakeAppLaunchDate")||std::abs(processCreated(pid)-num(local,L"keepAwakeAppLaunchDate"))>.01))
  throw std::runtime_error("Choose an application that is still running.");
 if(!beginKeepAwake(mode,pid))throw std::runtime_error("Could not retry Caffeinate.");
}else if(action==L"repairSpotify")throw std::runtime_error("Use Install or Repair Bridge to approve applying Spotify changes.");}
}
