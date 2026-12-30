#include "AppWindow.h"
#include "State.h"
#include "NativeHost.h"
#include "ExtensionIdentity.h"
#include "Services.h"
#include "AgentPresence.h"
#include <ctime>
#include "Caffeinate.h"
#include "TaskbarMeters.h"
#include "Updates.h"
#include <map>
#include <set>
#include "CodexIntegration.h"
#include "LidEffects.h"
#include <windows.h>
#undef GetCurrentTime
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <microsoft.ui.xaml.window.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#undef GetClassName
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <tuple>
#include <cwctype>
#include <filesystem>
#include <stdexcept>
#include <cmath>
#include <atomic>
using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Windows::Data::Json;
namespace {
struct Control { std::wstring key, label; int kind=0; bool initial=false; };
struct Tweak { std::wstring name, category, detail, glyph; std::vector<Control> controls; };
const std::vector<Tweak> catalog = {
 {L"Force Dark Mode",L"Appearance",L"Apply balanced dark styling to unsupported sites",L"\uE708",{{L"forceDarkModeEnabled",L"Enable Force Dark Mode"}}},
 {L"Theme Syncer",L"Appearance",L"Match page themes to your Windows appearance",L"\uE790",{{L"themeSyncerEnabled",L"Enable Theme Syncer",0,true},{L"themeSyncerYoutubeEnabled",L"Sync YouTube",0,true}}},
 {L"Asset Finder",L"Media",L"Browse visible media assets on the current page",L"\uEB9F",{{L"assetFinderEnabled",L"Enable Asset Finder",0,true},{L"assetFinderHideBlankAssets",L"Hide blank assets"}}},
 {L"Sound Booster",L"Media",L"Boost regular HTML5 audio and video volume",L"\uE767",{{L"soundBoosterEnabled",L"Enable Sound Booster"},{L"soundBoosterGain",L"Boost",1}}},
 {L"Element Selector",L"Page Tools",L"Hide and inspect page elements with hover actions",L"\uE8B0",{{L"elementSelectorEnabled",L"Enable selector mode"}}},
 {L"Scroll to Top",L"Page Tools",L"Add a floating shortcut on long pages",L"\uE74A",{{L"scrollToTopEnabled",L"Enable Scroll to Top"}}},
 {L"Roblox Player Watcher",L"Roblox",L"Get alerts when watched players change status",L"\uE716",{{L"robloxPlayerWatcherEnabled",L"Enable Player Watcher"},{L"robloxPlayerWatcherNotifyOnline",L"Notify when online",0,true},{L"robloxPlayerWatcherNotifyOffline",L"Notify when offline",0,true},{L"robloxPlayerWatcherNotifyJoinGame",L"Notify when joining a game",0,true},{L"robloxPlayerWatcherAntiSpamEnabled",L"Reduce notification spam",0,true},{L"robloxPlayerWatcherShowExactGame",L"Show exact game"}}},
 {L"Wikipedia Enhancements",L"Wikipedia",L"Tune article layout and navigation",L"\uE82D",{{L"wikipediaEnhancementsEnabled",L"Enable Wikipedia Enhancements"},{L"wikipediaReadingWidthEnabled",L"Comfortable reading width"},{L"wikipediaNavigationCleanupEnabled",L"Clean up navigation"},{L"wikipediaCollapseReferencesEnabled",L"Collapse references"},{L"wikipediaFloatingTocEnabled",L"Floating table of contents"},{L"wikipediaSearchHighlightEnabled",L"Highlight search terms"},{L"wikipediaHideDonationBannersEnabled",L"Hide fundraising banners"}}},
 {L"X Quiet Feed",L"X",L"Hide promotions and recommendation clutter",L"\uE8BD",{{L"xQuietFeedEnabled",L"Enable X Quiet Feed"}}},
 {L"YouTube Auto Translation",L"YouTube",L"Translate titles and descriptions",L"\uE8F2",{{L"youtubeAutoTranslateEnabled",L"Enable Auto Translation",0,true},{L"youtubeAutoTranslateTitlesEnabled",L"Translate titles",0,true},{L"youtubeAutoTranslateDescriptionsEnabled",L"Translate descriptions",0,true},{L"youtubeAutoTranslateTargetMode",L"Target language",2}}}
};
#include "SettingsStyle.inl"
std::wstring lower(std::wstring s){std::transform(s.begin(),s.end(),s.begin(),[](wchar_t c){return static_cast<wchar_t>(towlower(c));});return s;}
std::wstring js(JsonObject const& o,std::wstring_view key,std::wstring fallback=L""){try{return std::wstring(o.GetNamedString(key));}catch(...){return fallback;}}
bool jb(JsonObject const& o,std::wstring_view key,bool fallback=false){try{return o.GetNamedBoolean(key);}catch(...){return fallback;}}
double jn(JsonObject const& o,std::wstring_view key,double fallback=0){try{return o.GetNamedNumber(key);}catch(...){return fallback;}}
JsonArray ja(JsonObject const& o,std::wstring_view key){try{return o.GetNamedArray(key);}catch(...){return JsonArray();}}
std::wstring errorText(){try{throw;}catch(hresult_error const& e){return std::wstring(e.message());}catch(std::exception const& e){return std::wstring(to_hstring(e.what()));}catch(...){return L"The operation failed.";}}
class UI : public std::enable_shared_from_this<UI> {
 Window window; HWND hwnd{}; Grid root; ListView nav; InfoBar notice; TextBlock connection; TextBlock awakeStatus{nullptr},spotifyStatus{nullptr},robloxStatus{nullptr},lidStatus{nullptr},notificationStatus{nullptr},diagnosticStatus{nullptr};std::unique_ptr<graft::LidEffects> lidEffects;JsonObject codexUsage;UINT taskbarMessage=RegisterWindowMessageW(L"TaskbarCreated");ToggleSwitch awakeToggle{nullptr};std::function<void()> refreshVisible; ScrollViewer scroll; StackPanel page; TextBox search; std::shared_ptr<graft::State> state; std::shared_ptr<graft::Services> services; DispatcherTimer timer; std::wstring destination=L"Web Extension"; std::wstring query; bool building=false, operationBusy=false, dialogBusy=false, closed=false; NOTIFYICONDATAW tray{};
public:
 explicit UI(Window const& w):window(w) {window.as<IWindowNative>()->get_WindowHandle(&hwnd);state=std::make_shared<graft::State>();services=std::make_shared<graft::Services>(*state,hwnd);}
#include "SettingsShell.inl"
 void start(){
  startDiscord();
  startOverlays();
  startupUpdates();
  makeShell();installTray();services->start();
  timer.Interval(std::chrono::seconds(2));timer.Tick([this](auto&&,auto&&){try{updateTick();usageTick();auto status=state->connectionStatus();connectionState(status.connected);applyWindowSettings();auto health=services->status();JsonObject diagnostic;diagnostic.Insert(L"capturedAtUnix",JsonValue::CreateNumberValue(static_cast<double>(graft::detail::NowMilliseconds())/1000.));diagnostic.Insert(L"health",health);graft::detail::AtomicWrite(state->directory()/L"service-health.json",graft::detail::ToUtf8(diagnostic.Stringify()));if(awakeStatus)awakeStatus.Text(jb(health,L"keepAwakeActive")?js(health,L"keepAwakeDetail"):L"Keep Windows awake for a session or while an app runs");if(spotifyStatus)spotifyStatus.Text(js(health,L"spotifyStatus",L"Off")+L" — "+js(health,L"spotifyDetail"));if(robloxStatus)robloxStatus.Text(js(health,L"robloxStatus",L"Off"));updateDiagnostics(health);if(awakeToggle&&awakeToggle.IsOn()!=localBool(L"keepAwake")&&!dialogBusy)render();if(refreshVisible&&!dialogBusy&&!operationBusy)refreshVisible();
   if(!dialogBusy&&!operationBusy&&destination==L"Web Extension"&&lastBrowser!=state->browser().Stringify())render();}catch(...){show(errorText(),true);}});timer.Start();
  window.Closed([this](auto&&,auto&&){closed=true;monitoring=false;timer.Stop();presenceView.reset();discord.reset();stopOverlays();if(lidEffects)lidEffects->stop();Shell_NotifyIconW(NIM_DELETE,&tray);RemovePropW(hwnd,L"Graft.Caffeinate.v1");RemoveWindowSubclass(hwnd,windowProcedure,1);services->stop();finishUpdates();});
 }
private:
 static LRESULT CALLBACK windowProcedure(HWND handle,UINT message,WPARAM wParam,LPARAM lParam,UINT_PTR,DWORD_PTR data){
  auto self=reinterpret_cast<UI*>(data);
  if(message==graft::awake::message){
   try{
    auto answer=self->services->caffeinate(static_cast<unsigned>(wParam),static_cast<int>(lParam));
    if(wParam!=graft::awake::status&&self->destination==L"Windows Tweaks"&&!self->dialogBusy)self->render();
    return answer;
   }catch(...){return graft::awake::failed;}
  }
  if(message==WM_CLOSE&&!self->quitting&&self->trayAvailable){
   try{if(self->localBool(L"keepRunning",true)){
    ShowWindow(handle,SW_HIDE);return 0;
   }}catch(...){}
  }
  if(message==WM_APP+74){self->openWindow();return 0;}
  if(message==WM_GETMINMAXINFO){auto info=reinterpret_cast<MINMAXINFO*>(lParam);auto dpi=GetDpiForWindow(handle);info->ptMinTrackSize={MulDiv(720,dpi,96),MulDiv(520,dpi,96)};return 0;}
  if(message==self->taskbarMessage){self->installTray();self->taskbar.clear();self->nextDiscovery=0;return 0;}
  if(message==WM_POWERBROADCAST&&wParam==PBT_APMRESUMEAUTOMATIC){for(auto& m:self->meters)m.next=0;}
  if(message==WM_APP+73){self->services->notificationEvent(static_cast<UINT>(lParam));
   if(lParam==WM_LBUTTONUP){self->openWindow();return 0;}
   if(lParam==WM_RBUTTONUP||lParam==WM_CONTEXTMENU){self->trayMenu();return 0;}
  }
  return DefSubclassProc(handle,message,wParam,lParam);
 }
 bool quitting=false,trayAvailable=false;
 void openWindow(){if(!IsWindowVisible(hwnd)||IsIconic(hwnd))render();window.Activate();ShowWindow(hwnd,SW_RESTORE);SetForegroundWindow(hwnd);}
 void installTray(){
  SetPropW(hwnd,L"Graft.Caffeinate.v1",reinterpret_cast<HANDLE>(1));SetWindowSubclass(hwnd,windowProcedure,1,reinterpret_cast<DWORD_PTR>(this));tray.cbSize=sizeof(tray);tray.hWnd=hwnd;tray.uID=0x4751;tray.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;tray.uCallbackMessage=WM_APP+73;tray.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101));if(!tray.hIcon)tray.hIcon=LoadIconW(nullptr,IDI_APPLICATION);wcscpy_s(tray.szTip,L"Graft — quick toggles");trayAvailable=Shell_NotifyIconW(NIM_MODIFY,&tray)||Shell_NotifyIconW(NIM_ADD,&tray);
 }
 void trayMenu(){
  auto menu=CreatePopupMenu();AppendMenuW(menu,MF_STRING,1,L"Open Graft");AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING|(localBool(L"keepAwake")?MF_CHECKED:0),2,L"Keep Windows awake");
  AppendMenuW(menu,MF_STRING,4,L"Activity");
  AppendMenuW(menu,MF_STRING,8,L"Check for Updates");
  AppendMenuW(menu,MF_STRING|(localBool(L"dockAIUsageEnabled")?MF_CHECKED:0),6,L"AI usage meters");
  AppendMenuW(menu,MF_STRING|(localBool(L"codexAutoUseResetsEnabled")?MF_CHECKED:0),7,L"Auto-use Codex resets");
  if(localBool(L"keepAwake")&&jn(state->local(),L"keepAwakeDeadline")>0)
   AppendMenuW(menu,MF_STRING,5,L"Add 30 min");
  AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
  auto browser=state->browser();for(size_t i=0;i<catalog.size();++i){auto const& t=catalog[i];AppendMenuW(menu,MF_STRING|(jb(browser,t.controls[0].key,t.controls[0].initial)?MF_CHECKED:0),static_cast<UINT_PTR>(100+i),t.name.c_str());}
  AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,3,L"Quit Graft");POINT location{};GetCursorPos(&location);SetForegroundWindow(hwnd);auto chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,location.x,location.y,0,hwnd,nullptr);DestroyMenu(menu);PostMessageW(hwnd,WM_NULL,0,0);
  if(chosen==6){save([&]{state->setLocal(L"dockAIUsageEnabled",JsonValue::CreateBooleanValue(!localBool(L"dockAIUsageEnabled")));});render();}
  else if(chosen==7){openWindow();navigate(L"Windows Tweaks");save([&]{setAutomatic(!localBool(L"codexAutoUseResetsEnabled"));});}
  else if(chosen==8){openWindow();navigate(L"Windows Tweaks");scroll.ChangeView(nullptr,box_value(0.).as<winrt::Windows::Foundation::IReference<double>>(),nullptr);checkUpdates();}
  else if(chosen==4){navigate(L"Activity");openWindow();}
  else if(chosen==5){save([&]{services->extendKeepAwake(30);});}
  else if(chosen==1){openWindow();}else if(chosen==3){quitting=true;window.Close();}else if(chosen==2){save([&]{if(localBool(L"keepAwake"))services->endKeepAwake();else services->retry(L"keepAwake");});render();}else if(chosen>=100&&chosen<100+catalog.size()){auto const& t=catalog[chosen-100];save([&]{state->setBrowser(t.controls[0].key,JsonValue::CreateBooleanValue(!jb(state->browser(),t.controls[0].key,t.controls[0].initial)));});render();}
 }
 void show(std::wstring_view message,bool failure=false){notice.Title(failure?L"Needs attention":L"Graft");notice.Message(message);notice.Severity(failure?InfoBarSeverity::Error:InfoBarSeverity::Success);notice.IsOpen(true);}
 void save(std::function<void()> const& action){try{action();if(destination==L"Web Extension")lastBrowser=state->browser().Stringify();services->refresh();applyWindowSettings();configureLid();}catch(...){show(errorText(),true);}}
 fire_and_forget async(std::function<void()> action,std::wstring success=L"Done.",std::function<void(bool)> finished={}){if(operationBusy){show(L"An operation is already in progress.");co_return;}operationBusy=true;auto self=shared_from_this();auto queue=root.DispatcherQueue();co_await resume_background();std::wstring err;try{action();}catch(...){err=errorText();}queue.TryEnqueue([self,err,success,finished]{self->operationBusy=false;if(self->closed)return;if(!err.empty())self->show(err,true);else self->show(success);if(finished)finished(err.empty());else self->render();});}
 fire_and_forget confirm(std::wstring title,std::wstring detail,std::function<void()> action){if(dialogBusy||operationBusy){render();show(L"Finish the current operation first.");co_return;}dialogBusy=true;auto self=shared_from_this();try{ContentDialog d;d.XamlRoot(root.XamlRoot());d.Title(box_value(title));d.Content(box_value(detail));d.PrimaryButtonText(L"Continue");d.CloseButtonText(L"Cancel");d.DefaultButton(ContentDialogButton::Close);auto result=co_await d.ShowAsync();dialogBusy=false;render();if(result==ContentDialogResult::Primary)action();}catch(...){dialogBusy=false;show(errorText(),true);}}
 void navigate(std::wstring_view title){for(auto const& value:nav.Items()){auto item=value.as<ListViewItem>();if(unbox_value<hstring>(item.Tag())==title){nav.SelectedItem(item);return;}}}
 bool localBool(std::wstring_view key,bool initial=false){return jb(state->local(),key,initial);}
 ToggleSwitch rawToggle(std::wstring_view label,bool current){ToggleSwitch t;t.OnContent(nullptr);t.OffContent(nullptr);t.MinWidth(40);t.Width(40);t.IsOn(current);name(t,label);return t;}
 ToggleSwitch toggle(std::wstring label,std::wstring key,bool browser,bool initial=false){auto t=rawToggle(label,browser?jb(state->browser(),key,initial):localBool(key,initial));t.Toggled([this,t,key,browser](auto&&,auto&&){if(building)return;save([&]{if(browser)state->setBrowser(key,JsonValue::CreateBooleanValue(t.IsOn()));else state->setLocal(key,JsonValue::CreateBooleanValue(t.IsOn()));});});return t;}
 void applyWindowSettings(){bool wanted=localBool(L"floatGraftWindow");bool actual=(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;if(wanted!=actual)SetWindowPos(hwnd,wanted?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);}
 void applyTitleBarTheme(){
  BOOL dark=root.ActualTheme()==ElementTheme::Dark;
  DwmSetWindowAttribute(hwnd,20,&dark,sizeof(dark));
  auto title=window.AppWindow().TitleBar();
  auto ink=dark?Tint{255,242,244,248}:Tint{255,30,34,39};
  title.ButtonForegroundColor(ink);
  title.ButtonInactiveForegroundColor(dark?Tint{255,166,170,176}:Tint{255,105,110,117});
  title.ButtonHoverForegroundColor(ink);
  title.ButtonHoverBackgroundColor(dark?Tint{25,255,255,255}:Tint{20,0,0,0});
 }
 void applyTheme(){auto setting=js(state->local(),L"appearance",L"system");root.RequestedTheme(setting==L"dark"?ElementTheme::Dark:setting==L"light"?ElementTheme::Light:ElementTheme::Default);applyTitleBarTheme();}
 StackPanel group(std::wstring_view title,std::wstring_view footer=L""){return sectionRows(page,title,footer);}
 StackPanel nested(std::wstring_view title){auto s=stack(9);s.Padding({54,8,14,14});if(!title.empty()){auto titleText=text(title,12,true);titleText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());s.Children().Append(titleText);}return s;}
 void render(){presenceView.reset();if(destination!=L"Windows Tweaks"){previewMode=presencePrefs.enabled?2:0;syncDiscord();}building=true;updateStatus=nullptr;updatePanel=nullptr;checkButton=nullptr;installButton=nullptr;for(auto& m:meters){m.bar=nullptr;m.label=nullptr;}autoStatus=nullptr;refreshVisible={};awakeStatus=nullptr;spotifyStatus=nullptr;robloxStatus=nullptr;lidStatus=nullptr;notificationStatus=nullptr;diagnosticStatus=nullptr;awakeToggle=nullptr;preparePage();if(destination==L"Web Extension")web();else if(destination==L"Windows Tweaks")windowsPage();else if(destination==L"Connection")connectionPage();else if(destination==L"Activity")activityPage();else if(destination==L"Roblox Logs")logsPage(false);else if(destination==L"Listening History")logsPage(true);building=false;}

 void subControl(StackPanel const& s,Control const& c){
  auto g=Grid();g.ColumnSpacing(12);column(g,1,GridUnitType::Star);column(g,1,GridUnitType::Auto);auto label=text(c.label,13);label.VerticalAlignment(VerticalAlignment::Center);g.Children().Append(label);
  if(c.kind==0){auto t=toggle(c.label,c.key,true,c.initial);Grid::SetColumn(t,1);g.Children().Append(t);}
  else if(c.kind==1){auto panel=stack(5);panel.Orientation(Orientation::Horizontal);Slider slider;slider.Width(160);slider.Minimum(1);slider.Maximum(5);slider.StepFrequency(.25);slider.Value(jn(state->browser(),c.key,1.5));name(slider,c.label);auto value=text(std::to_wstring(slider.Value()).substr(0,4)+L"x",12,true);slider.ValueChanged([this,slider,value,key=c.key](auto&&,auto&&){value.Text(std::to_wstring(slider.Value()).substr(0,4)+L"x");if(!building)save([&]{state->setBrowser(key,JsonValue::CreateNumberValue(slider.Value()));});});panel.Children().Append(slider);panel.Children().Append(value);Grid::SetColumn(panel,1);g.Children().Append(panel);}
  else{ComboBox combo;combo.Items().Append(box_value(L"Browser language"));combo.Items().Append(box_value(L"English"));combo.SelectedIndex(js(state->browser(),c.key,L"auto")==L"manual"?1:0);name(combo,c.label);combo.SelectionChanged([this,combo,key=c.key](auto&&,auto&&){if(!building)save([&]{state->setBrowser(key,JsonValue::CreateStringValue(combo.SelectedIndex()==1?L"manual":L"auto"));});});Grid::SetColumn(combo,1);g.Children().Append(combo);}s.Children().Append(g);
 }
 std::wstring lastBrowser;
 std::set<std::wstring> expandedWeb;
 void web(){
  lastBrowser=state->browser().Stringify();
  search=TextBox();search.Text(query);toolbarSearch(search,L"Search tweaks");
  auto results=stack(18);page.Children().Append(results);
  auto rebuild=[this,results]{
   results.Children().Clear();std::wstring category;StackPanel rows{nullptr};int count=0;
   for(auto const& tweak:catalog){
    std::wstring hay=tweak.name+L" "+tweak.detail+L" "+tweak.category;for(auto const& c:tweak.controls)hay+=L" "+c.label;if(!query.empty()&&lower(hay).find(lower(query))==std::wstring::npos)continue;
    if(category!=tweak.category){category=tweak.category;rows=sectionRows(results,category);}
    count++;auto container=stack();auto controls=stack(8);controls.Orientation(Orientation::Horizontal);auto primary=toggle(tweak.name,tweak.controls[0].key,true,tweak.controls[0].initial);bool expandable=tweak.controls.size()>1;auto sub=nested(L"");sub.Children().Append(rule());sub.Visibility(!query.empty()||expandedWeb.contains(tweak.name)?Visibility::Visible:Visibility::Collapsed);
    controls.Children().Append(primary);
    auto line=row(tweak.name,tweak.detail,controls,tweak.glyph);
    if(expandable)disclosure(line,controls,sub,L"Expand "+tweak.name,[this,title=tweak.name](bool open){
        if(open)expandedWeb.insert(title);else expandedWeb.erase(title);
    },!query.empty());
    container.Children().Append(line);
    if(expandable){
     for(size_t i=1;i<tweak.controls.size();++i)subControl(sub,tweak.controls[i]);
     if(tweak.name==L"Roblox Player Watcher"){robloxStatus=text(js(services->status(),L"robloxStatus",L"Off"),12,true);sub.Children().Append(robloxStatus);sub.Children().Append(button(L"Logs",[this]{destination=L"Roblox Logs";render();}));sub.Children().Append(text(L"Notifications follow Windows notification and Do Not Disturb settings.",12,true));sub.Children().Append(option(L"Play notification sounds",toggle(L"Roblox notification sound",L"robloxWatcherNotificationSoundEnabled",false,true)));whitelist(sub,true);}
     ContentControl subHost;subHost.HorizontalContentAlignment(HorizontalAlignment::Stretch);subHost.Content(sub);subHost.IsEnabled(primary.IsOn());subHost.Opacity(primary.IsOn()?1.:.57);
     primary.Toggled([subHost](auto const& sender,auto&&){bool on=sender.template as<ToggleSwitch>().IsOn();subHost.IsEnabled(on);subHost.Opacity(on?1.:.57);});container.Children().Append(subHost);
    }
    addrow(rows,container);
   }
   if(!count)results.Children().Append(emptyState(L"\uE721",L"No matching tweaks",L"Try another name, category or setting."));
  };
  rebuild();search.TextChanged([this,rebuild](auto&&,auto&&){query=search.Text();scroll.ChangeView(nullptr,box_value(0.).as<winrt::Windows::Foundation::IReference<double>>(),nullptr,true);bool old=building;building=true;rebuild();building=old;});
  auto connect=button(L"Connect browser extension",[this]{navigate(L"Connection");});
  page.Children().Append(connect);
  refreshVisible=[this,connect]{connect.Visibility(state->connectionStatus().connected?Visibility::Collapsed:Visibility::Visible);};
  refreshVisible();
  page.Children().Append(text(L"Browser features run in the Graft extension. Changes remain queued until it connects.",12,true));
 }
 void whitelist(StackPanel const& s,bool roblox){
  auto key=std::wstring(roblox?L"robloxPlayerWatcherWhitelist":L"spotifyWatcherWhitelist");s.Children().Append(rule());s.Children().Append(heading(roblox?L"Watched players":L"Watched friends"));s.Children().Append(text(roblox?L"Add a username, user ID, or Roblox profile URL.":L"Add a Spotify user ID or profile URL. Only selected friends generate alerts.",12,true));
  auto input=TextBox();input.PlaceholderText(roblox?L"Username or user ID":L"Spotify user ID or profile URL");name(input,roblox?L"Add Roblox player":L"Add Spotify friend");input.CornerRadius({7,7,7,7});Grid entryRow;column(entryRow,1,GridUnitType::Star);column(entryRow,1,GridUnitType::Auto);entryRow.ColumnSpacing(9);entryRow.Children().Append(input);s.Children().Append(entryRow);auto list=stack(4);
  auto reload=[this,list,key,roblox]{list.Children().Clear();auto values=ja(roblox?state->browser():state->local(),key);for(auto const& v:values){if(v.ValueType()!=JsonValueType::String)continue;std::wstring entry(v.GetString());auto remove=button(L"Remove",[this,key,entry,roblox]{save([&]{auto previous=ja(roblox?state->browser():state->local(),key);JsonArray updated;for(auto const& item:previous)if(item.ValueType()!=JsonValueType::String||item.GetString()!=entry)updated.Append(item);if(roblox)state->setBrowser(key,updated);else state->setLocal(key,updated);});render();});list.Children().Append(row(entry,L"",remove,L"\uE77B"));}};
  auto add=button(L"Add",[this,input,key,roblox,reload]{
   std::wstring entry(input.Text());if(entry.empty())return;if(operationBusy){show(L"An operation is already in progress.");return;}input.IsEnabled(false);
   async([this,entry,key,roblox]{std::wstring value=roblox?entry:graft::Services::normalizeSpotifyUser(entry);if(roblox){auto resolved=services->resolveRoblox(entry);value=js(resolved,L"id",js(resolved,L"userId",entry));if(value==entry){auto n=jn(resolved,L"id",jn(resolved,L"userId",0));if(n)value=std::to_wstring(static_cast<uint64_t>(n));}}auto values=ja(roblox?state->browser():state->local(),key);for(auto const& v:values)if(v.ValueType()==JsonValueType::String&&v.GetString()==value)return;values.Append(JsonValue::CreateStringValue(value));if(roblox)state->setBrowser(key,values);else state->setLocal(key,values);},L"Added.",[input,reload](bool ok){input.IsEnabled(true);if(ok){input.Text(L"");reload();}});
  });Grid::SetColumn(add,1);entryRow.Children().Append(add);
  if(!roblox){auto friends=services->spotifyFriends();if(friends.Size()){ComboBox known;known.PlaceholderText(L"Choose a detected friend");name(known,L"Detected Spotify friend");for(auto const& value:friends){auto friendInfo=value.GetObject();auto uri=js(friendInfo,L"userURI");ComboBoxItem item;item.Content(box_value(js(friendInfo,L"displayName",uri)));item.Tag(box_value(uri));known.Items().Append(item);}s.Children().Append(known);s.Children().Append(button(L"Add selected friend",[this,known,key,reload]{if(!known.SelectedItem())return;save([&]{auto value=unbox_value<hstring>(known.SelectedItem().as<ComboBoxItem>().Tag());auto values=ja(state->local(),key);for(auto const& old:values)if(old.ValueType()==JsonValueType::String&&old.GetString()==value)return;values.Append(JsonValue::CreateStringValue(value));state->setLocal(key,values);});reload();}));}}
  reload();s.Children().Append(list);
 }
 void localRow(StackPanel const& rows,std::wstring title,std::wstring detail,std::wstring key,bool initial=false,std::wstring glyph=L"\uE713"){addrow(rows,row(title,detail,toggle(title,key,false,initial),glyph));}
#include "UsageMeters.inl"
 std::set<std::wstring> expandedWindows;
 StackPanel optionRow(StackPanel const& rows,std::wstring title,std::wstring_view description,
                      std::wstring_view glyph,ToggleSwitch const& control,std::wstring_view action){
  auto options=stack(6);options.Orientation(Orientation::Horizontal);options.Children().Append(control);
  auto line=row(title,description,options,glyph);
  auto section=stack();
  auto details=nested(L"");details.Children().Append(rule());
  details.Visibility(expandedWindows.contains(title)?Visibility::Visible:Visibility::Collapsed);
  disclosure(line,options,details,action,[this,title](bool open){
   if(open)expandedWindows.insert(title);else expandedWindows.erase(title);
  });
  section.Children().Append(line);section.Children().Append(details);addrow(rows,section);
  return details;
 }
 bool awakeExpanded=false;
 void caffeinateRow(StackPanel const& system){
  auto settings=state->local();auto active=jb(settings,L"keepAwake");
  auto session=nested(L"");session.Children().Append(rule());session.Children().Append(heading(L"Session"));
  session.Visibility(awakeExpanded?Visibility::Visible:Visibility::Collapsed);
  auto controls=stack(6);controls.Orientation(Orientation::Horizontal);
  awakeToggle=rawToggle(L"Caffeinate",active);controls.Children().Append(awakeToggle);
  auto header=row(L"Caffeinate",L"",controls,L"\uE708");
  disclosure(header,controls,session,L"Caffeinate settings",[this](bool open){awakeExpanded=open;});
  auto labels=header.Children().GetAt(1).as<StackPanel>();
  awakeStatus=text(active?js(services->status(),L"keepAwakeDetail"):L"Keep Windows awake for a session or while an app runs",12,true);
  labels.Children().Append(awakeStatus);addrow(system,header);
  ComboBox mode;name(mode,L"Keep awake for");
  for(auto label:{L"30 minutes",L"1 hour",L"2 hours",L"4 hours",L"Custom",L"Until turned off",L"Until an app quits"})
   mode.Items().Append(box_value(label));
  std::vector<std::wstring> modes={L"thirtyMinutes",L"oneHour",L"twoHours",L"fourHours",L"custom",L"untilTurnedOff",L"untilAppQuits"};
  auto current=js(settings,L"keepAwakeMode",active?L"untilTurnedOff":L"oneHour");
  auto found=std::find(modes.begin(),modes.end(),current);
  mode.SelectedIndex(found==modes.end()?1:static_cast<int>(found-modes.begin()));mode.IsEnabled(!active);
  session.Children().Append(row(L"Keep awake for",L"",mode,L"\uE823"));
  NumberBox minutes;minutes.Minimum(1);minutes.Maximum(240);minutes.Value(jn(settings,L"keepAwakeCustomMinutes",60));
  minutes.SpinButtonPlacementMode(NumberBoxSpinButtonPlacementMode::Inline);minutes.IsEnabled(!active);name(minutes,L"Minutes");
  auto custom=row(L"Minutes",L"Choose 1 to 240 minutes",minutes,L"\uE823");session.Children().Append(custom);
  minutes.ValueChanged([this](NumberBox const& box,auto&&){auto value=box.Value();if(!building&&value>=1&&value<=240&&std::floor(value)==value)save([&]{state->setLocal(L"keepAwakeCustomMinutes",JsonValue::CreateNumberValue(value));});});
  auto appBox=stack(6);ComboBox apps;name(apps,L"Keep Awake application");apps.PlaceholderText(L"Choose a running application");apps.IsEnabled(!active);
  auto load=[this,apps]{
   apps.Items().Clear();
   for(auto const& value:services->runningApps()){
    auto obj=value.GetObject();ComboBoxItem item;item.Content(box_value(js(obj,L"name",js(obj,L"title",L"Application"))));
    item.Tag(box_value(jn(obj,L"pid")));apps.Items().Append(item);
   }
  };
  appBox.Children().Append(apps);appBox.Children().Append(button(L"Refresh applications",load));session.Children().Append(appBox);
  auto update=[mode,custom,appBox,load]{
   custom.Visibility(mode.SelectedIndex()==4?Visibility::Visible:Visibility::Collapsed);
   appBox.Visibility(mode.SelectedIndex()==6?Visibility::Visible:Visibility::Collapsed);
   if(mode.SelectedIndex()==6)load();
  };update();
  mode.SelectionChanged([this,modes,update](auto const& sender,auto&&){
   auto index=sender.template as<ComboBox>().SelectedIndex();if(building||index<0)return;
   save([&]{state->setLocal(L"keepAwakeMode",JsonValue::CreateStringValue(modes[index]));update();});
  });
  auto screen=toggle(L"Keep the screen on",L"keepAwakeDisplay",false,active);
  session.Children().Append(option(L"Keep the screen on",screen,L"Prevent the display from going idle during this session"));
  if(active&&jn(settings,L"keepAwakeDeadline")>0)session.Children().Append(button(L"Add 30 min",[this]{save([&]{
   if(!services->extendKeepAwake(30))throw std::runtime_error("Only an active timer can be extended.");
  });}));
  awakeToggle.Toggled([this,mode,modes,minutes,apps](auto&&,auto&&){
   if(building)return;
   save([&]{
    if(!awakeToggle.IsOn()){services->endKeepAwake();return;}
    auto index=mode.SelectedIndex();DWORD pid=0;
    if(index==6){
     if(!apps.SelectedItem()){awakeExpanded=true;throw std::runtime_error("Choose a running app first.");}
     pid=static_cast<DWORD>(unbox_value<double>(apps.SelectedItem().as<ComboBoxItem>().Tag()));
    }
    double value=minutes.Value();
    if(index==4&&(!(value>=1&&value<=240)||value!=std::floor(value)))throw std::runtime_error("Enter 1 to 240 whole minutes.");
    if(!services->beginKeepAwake(modes.at(index),pid,index==4?static_cast<int>(value):0))throw std::runtime_error("Windows could not start Caffeinate.");
   });
   render();
  });
  system.Children().Append(session);
 }
#include "UpdateControls.inl"
#include "DiscordControls.inl"
 void windowsPage(){
  auto system=group(L"System");
  auto startup=rawToggle(L"Open on startup",jb(services->status(),L"startupEnabled"));startup.Toggled([this,startup](auto&&,auto&&){if(building)return;bool desired=startup.IsOn();confirm(L"Change startup behavior?",L"Graft will add or remove its own per-user startup entry. No other startup apps are changed.",[this,desired]{async([this,desired]{if(!services->setStartup(desired,true))throw std::runtime_error("Could not change startup registration.");},L"Startup registration updated.");});});addrow(system,row(L"Open on startup",L"Start Graft when you sign in to Windows",startup,L"\uE7E8"));
  localRow(system,L"Keep running in the tray",L"Keep sessions and watchers active when the window closes",L"keepRunning",true,L"\uE73F");
  caffeinateRow(system);
  localRow(system,L"Keep Graft above other windows",L"Pin Graft above other apps while you adjust settings",L"floatGraftWindow",false,L"\uE8A7");
  discordSection();
  auto appearance=group(L"Appearance");ComboBox theme;for(auto s:{L"System",L"Light",L"Dark"})theme.Items().Append(box_value(s));auto selected=js(state->local(),L"appearance",L"system");theme.SelectedIndex(selected==L"light"?1:selected==L"dark"?2:0);name(theme,L"Graft appearance");theme.SelectionChanged([this,theme](auto&&,auto&&){if(building)return;save([&]{state->setLocal(L"appearance",JsonValue::CreateStringValue(theme.SelectedIndex()==1?L"light":theme.SelectedIndex()==2?L"dark":L"system"));applyTheme();});});addrow(appearance,row(L"Graft appearance",L"Follow Windows or choose a light or dark window",theme,L"\uE790"));
  auto explorer=group(L"File Explorer",L"These reversible controls do not move or delete files. Windows may need to refresh Explorer views.");
  for(auto [title,key,hidden]:std::vector<std::tuple<std::wstring,std::wstring,bool>>{{L"Show hidden files",L"showHiddenFinderFiles",true},{L"Hide desktop icons",L"hideDesktopIcons",false}}){
   auto control=rawToggle(title,jb(services->status(),key,localBool(key)));control.Toggled([this,control,title,hidden](auto&&,auto&&){if(building)return;bool desired=control.IsOn();confirm(L"Apply "+title+L"?",L"This changes the corresponding per-user Windows Explorer setting. No files will be deleted or moved.",[this,desired,hidden]{async([this,desired,hidden]{bool ok=hidden?services->setExplorerHidden(desired,true):services->setDesktopIcons(!desired,true);if(!ok)throw std::runtime_error("Windows did not accept the Explorer setting.");},L"Explorer setting updated.");});});addrow(explorer,row(title,hidden?L"Include hidden items in File Explorer":L"Keep the desktop clear without moving files",control,hidden?L"\uE890":L"\uE7F4"));
  }
  auto applications=group(L"Applications");
  codexPage(applications);
  usagePage(applications);
  auto st=toggle(L"Spotify Friend Watcher",L"spotifyWatcherEnabled",false);
  auto settings=optionRow(applications,L"Spotify Friend Watcher",L"Notifications and private history for selected friends",L"\uE8D6",st,L"Spotify watcher settings");
  settings.Children().Append(heading(L"Spotify connection"));
  spotifyStatus=text(js(services->status(),L"spotifyStatus",L"Off")+L" — "+js(services->status(),L"spotifyDetail"),13,true);settings.Children().Append(spotifyStatus);settings.Children().Append(text(L"Requires Spotify desktop and an existing Spicetify installation. Friend activity and history stay on this PC.",12,true));
  settings.Children().Append(button(L"Install or Repair Bridge",[this]{confirm(L"Set up Spotify Friend Watcher?",L"Graft will add its local bridge to your existing Spicetify extensions and apply the customization. Spotify will not be restarted. Load the bridge with your next convenient Spotify restart. No Spotify password or cookie is read. Future automatic repairs require a separate opt-in.",[this]{async([this]{if(!services->setupSpotify(true))throw std::runtime_error("Spotify setup could not finish. Check Activity for details.");},L"Spotify bridge applied without restarting it. A heartbeat after your next Spotify restart will confirm connection.");});}));
  settings.Children().Append(button(L"Refresh Spotify backup and apply bridge",[this]{confirm(L"Refresh Spotify's outdated Spicetify backup?",L"Use this after a Spotify update makes the existing backup incompatible. Graft will run Spicetify backup apply without restarting Spotify. Themes and other customization entries stay in place.",[this]{async([this]{if(!services->setupSpotify(true,false,true))throw std::runtime_error("Spicetify backup refresh could not finish. Check Activity for the exact error.");},L"Backup refreshed and bridge applied without restarting Spotify.");});}));
  settings.Children().Append(button(L"Remove Graft Bridge",[this]{confirm(L"Remove the Spotify bridge?",L"Only Graft's bridge and Spicetify entry will be removed. Other customizations stay intact. Spotify will not be restarted; the change takes effect after your next restart.",[this]{async([this]{if(!services->removeSpotify(true))throw std::runtime_error("Could not remove the Spotify bridge. Check Activity.");},L"Graft's Spotify bridge removed.");});}));
  settings.Children().Append(option(L"Automatically repair connection",toggle(L"Automatically repair Spotify",L"spotifyAutoRepairEnabled",false),L"Reapply the bridge if Spotify stops responding after setup."));settings.Children().Append(option(L"Update Spicetify automatically",toggle(L"Update Spicetify automatically",L"spotifyAutoUpdateEnabled",false),L"Check daily while Spotify runs and refresh the bridge without restarting."));settings.Children().Append(button(L"Listening History",[this]{destination=L"Listening History";render();}));
  settings.Children().Append(rule());settings.Children().Append(heading(L"Notifications"));
  for(auto [label,key]:std::vector<std::pair<std::wstring,std::wstring>>{{L"Started listening",L"spotifyWatcherNotifyStarted"},{L"Changed tracks",L"spotifyWatcherNotifyTrackChanges"},{L"Stopped listening",L"spotifyWatcherNotifyStopped"},{L"Play notification sounds",L"spotifyWatcherNotificationSoundEnabled"}})settings.Children().Append(option(label,toggle(label,key,false,true)));
  whitelist(settings,false);
  lidPage();
  updatesGroup();
 }

 void configureLid(){
  if(!lidEffects)return;auto local=state->local();graft::LidAnimationOptions options;options.enabled=jb(local,L"lidAnimationsEnabled");options.animateOpening=jb(local,L"lidAnimateOpening",true);options.animateClosing=jb(local,L"lidAnimateClosing",true);options.style=js(local,L"lidAnimationStyle",L"fold");options.startAngle=jn(local,L"lidAnimationStartAngle",90);lidEffects->configure(options);
 }
 void updateDiagnostics(JsonObject const& health){
  if(notificationStatus){auto submitted=jn(health,L"lastNotificationSubmitted"),shown=jn(health,L"lastNotificationShown");notificationStatus.Text(submitted>0?(shown>=submitted?L"Windows confirmed that the latest notification appeared.":L"Submitted to Windows; display has not been confirmed. Notification settings may suppress it."):(jb(health,L"notificationsReady")?L"Ready to test Windows notifications.":L"Windows notification area is unavailable."));}
  if(diagnosticStatus){auto message=L"Roblox: "+js(health,L"robloxStatus",L"Off")+L"\nSpotify: "+js(health,L"spotifyStatus",L"Off")+L"\n"+js(health,L"spotifyDetail");auto players=ja(health,L"robloxPlayers");for(auto const& value:players){auto player=value.GetObject();message+=L"\n"+js(player,L"username")+L" — presence "+std::to_wstring(static_cast<int>(jn(player,L"presenceType")))+L" "+js(player,L"location");}message+=L"\nSpotify bridge: "+std::wstring(jb(health,L"spotifyBridgeFresh")?L"fresh activity":jn(health,L"lastSpotifyBridgeContact")>0?L"contact received; no verified fresh activity":L"no contact yet");diagnosticStatus.Text(message);}
  if(lidStatus&&lidEffects){auto status=lidEffects->status();auto message=status.mode+L" — "+status.detail+L"\nPhysical lid transitions: "+std::to_wstring(status.lidTransitions)+L"; angle transitions: "+std::to_wstring(status.angleTransitions)+L"; previews: "+std::to_wstring(status.previewCount)+L"; completed animations: "+std::to_wstring(status.completedAnimations);if(!status.lastEvent.empty())message+=L"\n"+status.lastEvent;if(!status.lastError.empty())message+=L"\n"+status.lastError;lidStatus.Text(message);}
 }
 void lidPage(){
  auto rows=group(L"Lid animations",L"Effects apply to the Graft window. Automatic animations require a lid switch or hinge sensor.");
  auto settings=optionRow(rows,L"Animate with the lid",L"Animate Graft when your laptop opens or closes",L"\uE770",toggle(L"Animate with the lid",L"lidAnimationsEnabled",false),L"Lid animation settings");
  lidStatus=text(L"",12,true);settings.Children().Append(lidStatus);
  ComboBox style;std::vector<std::wstring> styles={L"fold",L"crease",L"fade",L"aperture",L"shutter"};for(auto label:{L"Fold",L"Crease",L"Fade",L"Aperture",L"Shutter"})style.Items().Append(box_value(label));auto current=js(state->local(),L"lidAnimationStyle",L"fold");auto found=std::find(styles.begin(),styles.end(),current);style.SelectedIndex(found==styles.end()?0:static_cast<int>(found-styles.begin()));name(style,L"Lid animation style");style.SelectionChanged([this,style,styles](auto&&,auto&&){if(!building&&style.SelectedIndex()>=0)save([&]{state->setLocal(L"lidAnimationStyle",JsonValue::CreateStringValue(styles[style.SelectedIndex()]));});});settings.Children().Append(option(L"Animation style",style));
  settings.Children().Append(option(L"Animate opening",toggle(L"Animate lid opening",L"lidAnimateOpening",false,true)));settings.Children().Append(option(L"Animate closing",toggle(L"Animate lid closing",L"lidAnimateClosing",false,true)));NumberBox angle;angle.Minimum(20);angle.Maximum(120);angle.Value(jn(state->local(),L"lidAnimationStartAngle",90));angle.Header(box_value(L"Hinge threshold (degrees, when a sensor exists)"));name(angle,L"Lid hinge threshold");angle.ValueChanged([this,angle](auto&&,auto&&){if(!building&&std::isfinite(angle.Value()))save([&]{state->setLocal(L"lidAnimationStartAngle",JsonValue::CreateNumberValue(angle.Value()));});});settings.Children().Append(angle);
  settings.Children().Append(button(L"Preview lid animation",[this]{lidEffects->preview();updateDiagnostics(services->status());}));updateDiagnostics(services->status());
 }
 void refreshCodex(){auto value=std::make_shared<JsonObject>();async([value]{*value=graft::CodexIntegration::readUsage();},L"Codex usage refreshed.",[this,value](bool ok){if(ok)codexUsage=*value;render();});}
 void clearCodexPending(){JsonObject change;change.Insert(L"codexResetPendingAttempt",JsonValue::CreateStringValue(L""));change.Insert(L"codexResetPendingBinding",JsonValue::CreateStringValue(L""));state->updateLocal(change);}
 void useCodexReset(bool reconcile){
  if(localBool(L"codexAutoUseResetsEnabled")||meters[0].checkingReset){show(L"Wait for the automatic check to finish.",true);return;}
  auto previous=js(state->local(),L"codexResetPendingAttempt");auto binding=reconcile?js(state->local(),L"codexResetPendingBinding"):js(codexUsage,L"accountBinding");if(binding.empty()){show(L"Refresh Codex usage. A known account identity is required for safe reset attempts.",true);return;}if(reconcile&&previous.empty()){show(L"No pending reset needs resolving.");return;}if(!reconcile&&!previous.empty()){show(L"Resolve the existing reset attempt before starting another.",true);return;}
  confirm(reconcile?L"Resolve the pending Codex reset?":L"Use one banked Codex reset?",reconcile?L"Graft will resend the same idempotent attempt to learn its outcome. It will not start a different reset attempt.":L"This spends one earned banked reset if your current Codex usage is eligible. The official local Codex CLI keeps ownership of authentication. This is a single manual request.",[this,reconcile,previous,binding]{
   auto attempt=reconcile?previous:graft::detail::NewToken();JsonObject pending;pending.Insert(L"codexResetPendingAttempt",JsonValue::CreateStringValue(attempt));pending.Insert(L"codexResetPendingBinding",JsonValue::CreateStringValue(binding));state->updateLocal(pending);auto result=std::make_shared<JsonObject>();
   async([this,reconcile,attempt,result,binding]{
    try{*result=graft::CodexIntegration::consumeReset(attempt,binding,true,reconcile);}catch(graft::CodexResetUncertain const&){throw;}catch(...){if(!reconcile)clearCodexPending();throw;}
    if(jb(*result,L"terminal"))clearCodexPending();services->record(L"System",L"info",L"Codex reset response",js(*result,L"outcome"));
   },L"Codex responded.",[this,result](bool ok){if(ok){if(result->HasKey(L"usage"))codexUsage=result->GetNamedObject(L"usage");show(L"Codex reset result: "+js(*result,L"outcome"));}render();});
  });
 }
 void codexPage(StackPanel const& rows){
  auto automatic=localBool(L"codexAutoUseResetsEnabled");
  auto control=rawToggle(L"Auto-use Codex resets",automatic);
  control.Toggled([this](auto const& sender,auto&&){if(!building)save([&]{setAutomatic(sender.template as<ToggleSwitch>().IsOn());});});
  auto details=optionRow(rows,L"Auto-use Codex resets",L"Use eligible credits about five minutes before they expire",L"\uE823",control,L"Codex reset settings");
  details.Children().Append(text(L"Codex handles sign-in. Manual resets always require confirmation.",12,true));
  if(automatic){autoStatus=text(autoMessage.empty()?L"Checking expiration dates...":autoMessage,13,true);details.Children().Append(autoStatus);}
  details.Children().Append(text(js(codexUsage,L"status",graft::CodexIntegration::installed()?L"Ready to check Codex":L"Install the official Codex CLI first"),13));details.Children().Append(text(js(codexUsage,L"detail",L"Refresh usage to read current limits and available earned resets."),12,true));
  for(auto const& value:ja(codexUsage,L"windows")){auto limit=value.GetObject();details.Children().Append(text(js(limit,L"label")+L": "+std::to_wstring(static_cast<int>(jn(limit,L"remainingPercent")))+L"% remaining",13));}if(codexUsage.HasKey(L"availableResetCount"))details.Children().Append(text(L"Banked resets: "+std::to_wstring(static_cast<int>(jn(codexUsage,L"availableResetCount"))),13));
  for(auto const& expiry:ja(codexUsage,L"expiries")){
   JsonObject date;date.Insert(L"date",expiry);
   details.Children().Append(text(L"Credit expires "+eventDate(date),12,true));
  }
  auto last=jn(state->local(),L"codexLastAutomaticReset");
  if(last>0){JsonObject date;date.Insert(L"date",JsonValue::CreateNumberValue(last));details.Children().Append(text(L"Last automatic reset "+eventDate(date),12,true));}
  auto manual=stack(8);manual.Orientation(Orientation::Horizontal);details.Children().Append(manual);manual.Children().Append(button(L"Refresh Codex usage",[this]{refreshCodex();}));auto pending=js(state->local(),L"codexResetPendingAttempt");auto reset=button(pending.empty()?L"Use one banked reset":L"Resolve pending reset",[this,pending]{useCodexReset(!pending.empty());});reset.IsEnabled(!automatic&&(!pending.empty()||jb(codexUsage,L"canReset")));if(automatic)details.Children().Append(text(L"Turn off automatic use before spending a reset manually.",12,true));manual.Children().Append(reset);if(!pending.empty())details.Children().Append(text(L"A previous reset outcome is pending. Its saved attempt ID will be reused.",12,true));
 }
 void installBridge(std::wstring id,bool bundled){
  if(!graft::IsValidExtensionId(id)){show(L"Enter a valid 32-character extension ID using letters a-p.",true);return;}
  confirm(L"Install the extension bridge?",bundled?
   L"Allow the bundled Graft extension to sync settings with this Windows account in Chrome and Edge. Load the Extension folder in your browser to finish.":
   L"Allow the specified extension ID to sync Graft settings in Chrome and Edge. This replaces the previous bridge registration.",
   [this,id,bundled]{async([this,id,bundled]{
    auto rootPath=graft::updates::folder();
    if(bundled){
     auto manifest=graft::detail::ParseObject(graft::detail::ReadBoundedFile(rootPath/L"Extension"/L"manifest.json",65536));
     if(js(manifest,L"key")!=graft::BundledExtensionKey||ja(manifest,L"content_scripts").Size()==0)
        throw std::runtime_error("Extract the complete Graft ZIP including the Extension folder.");
    }
    graft::InstallNativeHost(id,rootPath/L"GraftNativeHost.exe",state->directory());
    state->setLocal(L"extensionID",JsonValue::CreateStringValue(id));
   },bundled?L"Bridge installed. Load the Extension folder or reload Graft in your browser.":L"Bridge installed. Reload the extension to connect.");});
 }
 void extensionSetup(){
  auto path=graft::updates::folder()/L"Extension";
  auto bundled=js(state->local(),L"extensionID")==graft::BundledExtensionId && graft::IsNativeHostRegistered(state->directory(),false);
  auto rows=group(L"Browser extension");
  addrow(rows,row(L"1. Connect the bundled extension",bundled?L"Bridge registered for this Windows account.":L"Use the included Chrome and Edge extension without copying an ID.",
   button(bundled?L"Repair bridge":L"Set up bridge",[this]{installBridge(graft::BundledExtensionId,true);}),L"\uE774"));
  addrow(rows,row(L"2. Load the Extension folder",L"At chrome://extensions or edge://extensions, enable Developer mode and select Load unpacked. Choose the folder below.",
   button(L"Show folder",[this,path]{save([&]{
    if(!std::filesystem::is_regular_file(path/L"manifest.json"))throw std::runtime_error("The bundled Extension folder is missing. Extract the complete Windows ZIP.");
    ShellExecuteW(nullptr,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
   });}),L"\uE8B7"));
  auto note=nested(L"");
  auto location=text(path.wstring(),12,true);location.IsTextSelectionEnabled(true);
  note.Children().Append(location);
  note.Children().Append(text(L"Graft can read and change web pages and access tabs. Reload open sites after the first installation.",12,true));
  rows.Children().Append(note);
  auto manual=group(L"Manual setup",L"Only needed for a separate copy of the extension with a different ID.");
  auto fields=stack(10);fields.Padding({15,14,15,14});
  auto id=TextBox();id.PlaceholderText(L"32-character extension ID");id.Text(js(state->local(),L"extensionID"));
  name(id,L"Extension ID");id.CornerRadius({7,7,7,7});
  Grid input;column(input,1,GridUnitType::Star);column(input,1,GridUnitType::Auto);input.ColumnSpacing(10);
  input.Children().Append(id);auto install=button(L"Install Extension Bridge",[this,id]{installBridge(std::wstring(id.Text()),false);});
  Grid::SetColumn(install,1);input.Children().Append(install);fields.Children().Append(input);
  auto links=stack(9);links.Orientation(Orientation::Horizontal);fields.Children().Append(links);

  links.Children().Append(button(L"Download Graft extension",[]{ShellExecuteW(nullptr,L"open",L"https://github.com/itsasheruwu/graft/releases/latest/download/Graft-Chrome.zip",nullptr,nullptr,SW_SHOWNORMAL);}));
  links.Children().Append(button(L"Open extension source",[]{ShellExecuteW(nullptr,L"open",L"https://github.com/itsasheruwu/graft#install",nullptr,nullptr,SW_SHOWNORMAL);}));manual.Children().Append(fields);
 }
 void connectionPage(){
  auto rows=group(L"Status");
  auto labels=stack(1);
  auto title=heading(L"",14);
  auto detail=text(L"",12,true);
  labels.Children().Append(title);
  labels.Children().Append(detail);
  auto line=labeledRow(labels,button(L"Refresh",[this]{render();}),L"\uE968");
  refreshVisible=[this,title,detail]{
   auto online=state->connectionStatus().connected;
   auto pending=state->snapshot().GetNamedObject(L"pendingBrowserChanges").Size();
   title.Text(online?L"Extension connected":L"Extension offline");
   if(pending)detail.Text(std::to_wstring(pending)+(pending==1?L" change waiting to sync":L" changes waiting to sync"));
   else detail.Text(online?L"Browser settings are synced with this PC.":L"Set up the bridge and load or reload the extension.");
  };
  refreshVisible();addrow(rows,line);
  addrow(rows,row(L"Windows notifications",L"Manage watcher alerts and Do Not Disturb",button(L"Open Settings",[]{ShellExecuteW(nullptr,L"open",L"ms-settings:notifications",nullptr,nullptr,SW_SHOWNORMAL);}),L"\uEA8F"));
  extensionSetup();
  auto diagnostics=group(L"Live diagnostics");auto diagnosticPanel=stack(9);diagnosticPanel.Padding({15,14,15,14});notificationStatus=text(L"",12,true);diagnosticPanel.Children().Append(notificationStatus);diagnosticPanel.Children().Append(button(L"Send test notification",[this]{save([&]{if(!services->sendTestNotification())throw std::runtime_error("Windows did not accept the test notification.");show(L"Test submitted. The delivery status below updates when Windows confirms it was shown.");});}));diagnosticStatus=text(L"",12,true);diagnosticPanel.Children().Append(diagnosticStatus);diagnosticPanel.Children().Append(button(L"Check Roblox API",[this]{async([this]{auto account=services->resolveRoblox(L"Roblox");if(jn(account,L"id")!=1)throw std::runtime_error("Unexpected Roblox API response.");services->record(L"Roblox",L"success",L"Roblox API reachable",L"Resolved the public Roblox reference account through the native HTTPS client. This does not verify watched-player transitions.");},L"Roblox API resolved its public reference account. Watcher transitions still require a selected player.");}));diagnostics.Children().Append(diagnosticPanel);updateDiagnostics(services->status());
  auto data=group(L"Local data");addrow(data,row(L"App data stays on this PC",L"Settings, watcher history, and troubleshooting events live in your local Graft data folder.",button(L"Open folder",[this]{auto p=state->directory().wstring();ShellExecuteW(nullptr,L"open",p.c_str(),nullptr,nullptr,SW_SHOWNORMAL);}),L"\uE8B7"));
 }
 std::wstring eventDate(JsonObject const& event){auto value=js(event,L"date",js(event,L"timestamp"));if(!value.empty())return value;auto unixTime=jn(event,L"date",jn(event,L"timestamp"));if(unixTime<=0)return L"";time_t date=static_cast<time_t>(unixTime);tm local{};localtime_s(&local,&date);wchar_t out[80]{};wcsftime(out,80,L"%b %d, %Y  %I:%M %p",&local);return out;}
 void activityPage(){
  auto actions=group(L"Troubleshooting");
  addrow(actions,row(L"Browser settings",L"Queued changes retry when the extension reconnects",button(L"Retry Sync",[this]{async([this]{state->retryPending();},L"Sync retry queued.");}),L"\uE895"));
  auto rb=button(L"Check Now",[this]{services->checkRoblox();show(L"Roblox check queued. Refresh Activity for the result.");});rb.IsEnabled(jb(state->browser(),L"robloxPlayerWatcherEnabled"));addrow(actions,row(L"Roblox Player Watcher",L"Checks do not enable a disabled watcher",rb,L"\uE716"));
  addrow(actions,row(L"Spotify Friend Watcher",L"Check bridge connection and selected friends",button(L"Check Now",[this]{services->checkSpotify();show(L"Spotify check queued. Refresh Activity for the result.");}),L"\uE8D6"));
  auto history=group(L"History");auto filters=stack(16);filters.Padding({15,12,15,12});filters.Orientation(Orientation::Horizontal);TextBox find;toolbarSearch(find,L"Search activity");ComboBox category;for(auto s:{L"All",L"Settings",L"Roblox",L"Spotify",L"Keep Awake",L"System"})category.Items().Append(box_value(s));category.SelectedIndex(0);category.Width(142);category.CornerRadius({7,7,7,7});name(category,L"Activity category");filters.Children().Append(category);CheckBox problems;problems.Content(box_value(L"Only problems"));filters.Children().Append(problems);history.Children().Append(filters);history.Children().Append(rule());auto entries=stack();history.Children().Append(entries);
  auto refresh=[this,find,category,problems,entries]{
   entries.Children().Clear();auto cat=unbox_value<hstring>(category.SelectedItem());auto values=services->activity(std::wstring(find.Text()),cat==L"All"?L"":std::wstring(cat),(problems.IsChecked()&&problems.IsChecked().Value()));
   if(values.Size()==0)entries.Children().Append(emptyState(L"\uE81C",L"No matching activity",L"Checks and repairs will appear here."));
   for(auto const& value:values){auto e=value.GetObject();auto action=js(e,L"retry");UIElement retry{nullptr};if(!action.empty())retry=button(L"Retry",[this,action]{if(action==L"repairSpotify"){confirm(L"Repair Spotify?",L"Graft will apply its Spicetify bridge without restarting Spotify. The change loads on your next Spotify restart.",[this]{async([this]{if(!services->setupSpotify(true))throw std::runtime_error("Spotify repair failed. Check Activity.");},L"Spotify repair applied without a restart. Restart Spotify when convenient to load it.");});}else async([this,action]{if(action==L"settingsSync")state->retryPending();else services->retry(action);},L"Retry queued.");});addrow(entries,row(js(e,L"title",L"Activity"),js(e,L"detail")+L"\n"+js(e,L"category")+L"  "+eventDate(e)+(jn(e,L"count")>1?L"  \u00D7"+std::to_wstring(static_cast<int>(jn(e,L"count"))):L""),retry,L"\uE81C"));}
  };
  filters.Children().Append(button(L"Refresh history",refresh));find.TextChanged([refresh](auto&&,auto&&){refresh();});category.SelectionChanged([refresh](auto&&,auto&&){refresh();});problems.Checked([refresh](auto&&,auto&&){refresh();});problems.Unchecked([refresh](auto&&,auto&&){refresh();});refresh();refreshVisible=refresh;
 }
 void logsPage(bool spotify){
  page.Children().Append(button(L"Back",[this,spotify]{navigate(spotify?L"Windows Tweaks":L"Web Extension");destination=spotify?L"Windows Tweaks":L"Web Extension";render();}));
  auto rows=group(L"");auto filters=stack(12);filters.Padding({15,12,15,12});filters.Orientation(Orientation::Horizontal);TextBox find;toolbarSearch(find,L"Search history");
  ComboBox kind;for(auto label:spotify?std::vector<std::wstring>{L"All sessions",L"Active sessions",L"Ended sessions"}:std::vector<std::wstring>{L"All activity",L"Online",L"Offline",L"Joined a game"})kind.Items().Append(box_value(label));kind.SelectedIndex(0);name(kind,L"History filter");filters.Children().Append(kind);
  ComboBox person;name(person,spotify?L"Filter by friend":L"Filter by player");
  person.Items().Append(box_value(spotify?L"All friends":L"All players"));
  std::map<std::wstring,std::wstring> identities;
  for(auto const& item:spotify?services->spotifyHistory():services->robloxLogs()){
   auto event=item.GetObject();
   auto label=js(event,spotify?L"displayName":L"username");
   auto id=spotify?js(event,L"userURI",label):label;
   if(!id.empty())identities[id]=label.empty()?id:label;
  }
  std::vector<std::wstring> ids{L""};
  for(auto const& [id,label]:identities){person.Items().Append(box_value(label));ids.push_back(id);}
  person.MaxWidth(190);person.SelectedIndex(0);filters.Children().Append(person);
  auto summary=text(L"",12,true);summary.Margin({16,0,16,12});rows.Children().Append(filters);rows.Children().Append(summary);rows.Children().Append(rule());auto entries=stack();rows.Children().Append(entries);
  auto refresh=[this,spotify,find,kind,summary,entries,person,ids]{
   unsigned online=0,offline=0,joined=0,listening=0;
   std::set<std::wstring> friends;
   entries.Children().Clear();auto data=spotify?services->spotifyHistory():services->robloxLogs();auto queryText=lower(std::wstring(find.Text()));unsigned matches=0;
   for(auto const& v:data){auto e=v.GetObject();auto eventKind=js(e,L"kind");
    auto identity=spotify?js(e,L"userURI",js(e,L"displayName")):js(e,L"username");
    if(person.SelectedIndex()>0&&ids.at(person.SelectedIndex())!=identity)continue;
    if(!queryText.empty()&&lower(std::wstring(e.Stringify())).find(queryText)==std::wstring::npos)continue;
    auto selected=kind.SelectedIndex();if(spotify){bool active=jn(e,L"endedAt")<=0;if(selected==1&&!active)continue;if(selected==2&&active)continue;}else if(selected>0&&eventKind!=(selected==1?L"online":selected==2?L"offline":L"joinGame"))continue;
    if(spotify){friends.insert(identity);if(jn(e,L"endedAt")<=0)++listening;}
    else if(eventKind==L"online")++online;else if(eventKind==L"offline")++offline;else ++joined;
    auto title=js(e,L"title",spotify?js(e,L"trackName",L"Track"):js(e,L"username",L"Player"));auto detail=js(e,L"detail");if(detail.empty())detail=spotify?js(e,L"artistName")+L" — "+js(e,L"displayName",js(e,L"userURI")):eventKind+L" — "+js(e,L"location");
    if(spotify&&jn(e,L"endedAt")>0){JsonObject end;end.Insert(L"date",e.Lookup(L"endedAt"));detail+=L"\nEnded "+eventDate(end);}
    addrow(entries,row(title,detail+L"\n"+eventDate(e),nullptr,spotify?L"\uE8D6":L"\uE716"));++matches;
   }
   auto counts=spotify?std::to_wstring(listening)+L" listening · "+std::to_wstring(friends.size())+L" friends":
     std::to_wstring(online)+L" online · "+std::to_wstring(offline)+L" offline · "+std::to_wstring(joined)+L" joined";
   summary.Text(std::to_wstring(matches)+L" of "+std::to_wstring(data.Size())+(spotify?L" sessions · ":L" events · ")+counts);
   if(!matches)entries.Children().Append(emptyState(spotify?L"\uE8D6":L"\uE716",L"No matching history",L"Check your filters or enable the watcher to record activity."));
  };
  person.SelectionChanged([refresh](auto&&,auto&&){refresh();});find.TextChanged([refresh](auto&&,auto&&){refresh();});kind.SelectionChanged([refresh](auto&&,auto&&){refresh();});
  filters.Children().Append(button(L"Clear history",[this,spotify]{confirm(L"Clear this history?",L"This permanently removes the recorded history from this PC.",[this,spotify]{save([&]{if(spotify)services->clearSpotifyHistory();else services->clearRobloxLogs();});render();});}));refresh();refreshVisible=refresh;
 }

};
std::shared_ptr<UI> appUI;
}
void BuildGraftWindow(Window const& window){appUI=std::make_shared<UI>(window);appUI->start();}
