#include <windows.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <WindowsAppSDK-VersionInfo.h>
#include <MddBootstrap.h>
#include <string>
#include <string_view>
#include <filesystem>
#include <shellapi.h>
#include "Caffeinate.h"
#if __has_include("AppWindow.h")
#include "AppWindow.h"
#define GRAFT_HAS_APP_WINDOW 1
#endif

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;

namespace {
std::optional<int> handleCommand() {
    using namespace graft::awake;
    int count{};
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) return {};
    if (count < 2 || (std::wstring_view(args[1]) != L"--caffeinate" && std::wstring_view(args[1]) != L"--stay-awake")) {
        LocalFree(args); return {};
    }
    auto request = parse(count - 2, args + 2);
    LocalFree(args);
    auto report = [](int code, std::string text) {
        text += "\r\n";
        auto output = GetStdHandle(code ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
        if (!output || output == INVALID_HANDLE_VALUE) {
            AttachConsole(ATTACH_PARENT_PROCESS);
            output = GetStdHandle(code ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
        }
        DWORD written{};
        WriteFile(output, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        return code;
    };
    if (!request) return report(2, "Usage: Graft --caffeinate {start 1-240 | extend 1-240 | status | end}");
    auto window = FindWindowW(nullptr, L"Graft");
    DWORD_PTR reply{};
    if (!window || !GetPropW(window, L"Graft.Caffeinate.v1") ||
        !SendMessageTimeoutW(window, message, request->command, request->minutes, SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &reply))
        return report(1, "Open Graft and try again.");
    switch (static_cast<int>(reply)) {
    case off: return report(0, "Caffeinate: Off");
    case alreadyOn: return report(1, "Caffeinate is already on. Use extend or end.");
    case noTimer: return report(1, "Only a running Caffeinate timer can be extended.");
    case indefinite: return report(0, "Caffeinate: Until turned off");
    case application: return report(0, "Caffeinate: Until the selected app quits");
    default:
        if (static_cast<int>(reply) >= timerBase) return report(0, "Caffeinate: " + std::to_string(reply-timerBase) + " min left");
        return report(1, "Caffeinate could not complete the request.");
    }
}
bool BackgroundRequested() {
    int count{};
    auto arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments) return false;
    bool background = false;
    for (int index = 1; index < count; ++index)
        if (std::wstring_view(arguments[index]) == L"--background") background = true;
    LocalFree(arguments);
    return background;
}
void StartupLog(std::wstring const& message) {
    OutputDebugStringW((message + L"\n").c_str());
}
struct GraftApp : ApplicationT<GraftApp, Markup::IXamlMetadataProvider> {
    XamlTypeInfo::XamlControlsXamlMetaDataProvider metadataProvider;
    Markup::IXamlType GetXamlType(winrt::Windows::UI::Xaml::Interop::TypeName const& type) { return metadataProvider.GetXamlType(type); }
    Markup::IXamlType GetXamlType(hstring const& name) { return metadataProvider.GetXamlType(name); }
    com_array<Markup::XmlnsDefinition> GetXmlnsDefinitions() { return metadataProvider.GetXmlnsDefinitions(); }
    Window window{ nullptr };

    GraftApp() {
        StartupLog(L"App constructor");
        UnhandledException([](winrt::Windows::Foundation::IInspectable const&, UnhandledExceptionEventArgs const& args) {
            StartupLog(L"Unhandled: " + std::wstring(args.Message()));
        });
    }

    void OnLaunched(LaunchActivatedEventArgs const&) {
        StartupLog(L"OnLaunched: resources");
        Resources().MergedDictionaries().Append(Controls::XamlControlsResources());
        StartupLog(L"OnLaunched: Window");
        window = Window();
        window.Title(L"Graft");
        try { window.SystemBackdrop(Media::MicaBackdrop()); } catch (hresult_error const&) {}
        wchar_t executable[32768]{};
        GetModuleFileNameW(nullptr, executable, 32768);
        auto icon = std::filesystem::path(executable).parent_path() / L"resources" / L"graft.ico";
        if (std::filesystem::exists(icon)) window.AppWindow().SetIcon(icon.wstring());
#ifdef GRAFT_HAS_APP_WINDOW
        BuildGraftWindow(window);
#else
        Controls::StackPanel panel;
        panel.Padding({32, 32, 32, 32});
        panel.Spacing(16);
        Controls::TextBlock heading;
        heading.Text(L"Graft");
        heading.FontSize(36);
        panel.Children().Append(heading);
        Controls::TextBlock description;
        description.Text(L"Native C++ / WinUI 3 workspace");
        panel.Children().Append(description);
        Controls::Button button;
        button.Content(box_value(L"Verify native controls"));
        button.Click([button](auto const&, auto const&) { button.Content(box_value(L"WinUI is responding")); });
        panel.Children().Append(button);
        window.Content(panel);
#endif
        // Background mode creates the services/tray window without showing or
        // activating it. Opening the tray later is an explicit user action.
        if (!BackgroundRequested()) {
            StartupLog(L"OnLaunched: Activate");
            window.Activate();
        }
        StartupLog(L"OnLaunched: complete");
    }
};
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    if (auto result = handleCommand()) return *result;
    HANDLE instance = CreateMutexW(nullptr, FALSE, L"Local\\Graft.Windows.SingleInstance.v1");
    if (!instance) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (auto existing = FindWindowW(nullptr, L"Graft"); existing && !BackgroundRequested()) {
            DWORD owner{};
            GetWindowThreadProcessId(existing, &owner);
            AllowSetForegroundWindow(owner);
            PostMessageW(existing, WM_APP + 74, 0, 0);
        }
        CloseHandle(instance);
        return 0;
    }
    // Unpackaged startup: establish the official Windows App Runtime package graph
    // before initializing WinRT or creating any WinUI object.
    PACKAGE_VERSION minimum{};
    minimum.Version = WINDOWSAPPSDK_RUNTIME_VERSION_UINT64;
    auto result = MddBootstrapInitialize2(WINDOWSAPPSDK_RELEASE_MAJORMINOR,
        WINDOWSAPPSDK_RELEASE_VERSION_TAG_W, minimum, MddBootstrapInitializeOptions_None);
    if (FAILED(result)) {
        std::wstring message = L"Graft requires the Windows App Runtime 1.8 (x64). Install it from Microsoft, then try again.\n\nHRESULT: "
            + std::to_wstring(static_cast<unsigned long>(result));
        if (BackgroundRequested()) StartupLog(message);
        else MessageBoxW(nullptr, message.c_str(), L"Graft startup", MB_OK | MB_ICONERROR);
        CloseHandle(instance);
        return static_cast<int>(result);
    }
    int exitCode = 0;
    try {
        init_apartment(apartment_type::single_threaded);
        StartupLog(L"Application::Start");
        Application::Start([](auto const&) { StartupLog(L"make GraftApp"); make<GraftApp>(); });
        uninit_apartment();
    } catch (hresult_error const& error) {
        if (BackgroundRequested()) StartupLog(error.message().c_str());
        else MessageBoxW(nullptr, error.message().c_str(), L"Graft startup error", MB_OK | MB_ICONERROR);
        exitCode = static_cast<int>(error.code());
    } catch (std::exception const& error) {
        if (BackgroundRequested()) OutputDebugStringA(error.what());
        else MessageBoxA(nullptr, error.what(), "Graft startup error", MB_OK | MB_ICONERROR);
        exitCode = 1;
    }
    MddBootstrapShutdown();
    CloseHandle(instance);
    return exitCode;
}
