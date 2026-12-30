#include "TaskbarMeters.h"
#include <winrt/base.h>
#include <iostream>
#include <stdexcept>
using namespace graft::taskbar;
int main(int argc, char **) {
    try {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        if (identify(L"Appid: OpenAI.Codex_123!App", L"ChatGPT") != 0 ||
            identify(L"Appid: Claude_123!Claude", L"") != 1 ||
            identify(L"Appid: C:\\Programs\\Cursor.exe", L"") != 2 ||
            identify(L"Appid: Chrome", L"ChatGPT - Google Chrome") != -1 ||
            identify(L"", L"Cursor settings") != -1)
            throw std::runtime_error("Taskbar identity failure");
        if (argc > 1) {
            struct RestoreCursor {
                POINT original{}, target{};
                ~RestoreCursor() {
                    POINT now{};
                    GetCursorPos(&now);
                    if (now.x == target.x && now.y == target.y)
                        SetCursorPos(original.x, original.y);
                }
            } cursor;
            GetCursorPos(&cursor.original);
            auto bar = FindWindowW(L"Shell_TrayWnd", nullptr);
            RECT bounds{};
            GetWindowRect(bar, &bounds);
            if (bounds.top >= GetSystemMetrics(SM_CYSCREEN) - 3) {
                cursor.target = {GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) - 1};
                SetCursorPos(cursor.target.x, cursor.target.y);
                Sleep(900);
            }
            auto tiles = discover();
            std::cout << "Virtual display " << GetSystemMetrics(SM_XVIRTUALSCREEN) << ","
                      << GetSystemMetrics(SM_YVIRTUALSCREEN) << " size " << GetSystemMetrics(SM_CXVIRTUALSCREEN)
                      << " x " << GetSystemMetrics(SM_CYVIRTUALSCREEN) << "\n";
            std::vector<HWND> before;
            for (auto const &tile : tiles) {
                auto r = tile.bounds;
                before.push_back(
                    GetAncestor(WindowFromPoint({(r.left + r.right) / 2, (r.top + r.bottom) / 2}), GA_ROOT));
            }
            std::cout << "Discovered " << tiles.size() << " buttons\n";
            Overlay overlay;
            overlay.refresh(tiles);
            std::array<Reading, 3> sample{{{53, L"2h 3m"}, {68, L"12m"}, {21, L"<1m"}}};
            overlay.draw(sample);
            Sleep(120);
            overlay.draw(sample);
            std::cout << "Displayed " << overlay.visible() << " overlays with simulated readings\n";
            if (tiles.empty() || !overlay.visible())
                throw std::runtime_error("No live buttons painted");
            size_t index = 0;
            for (auto const &tile : tiles) {
                auto r = tile.bounds;
                auto hit = GetAncestor(WindowFromPoint({(r.left + r.right) / 2, (r.top + r.bottom) / 2}), GA_ROOT);
                wchar_t name[100]{};
                GetClassNameW(hit, name, 100);
                std::wcout << "provider " << tile.provider << " at " << r.left << "," << r.top << ": " << name
                           << L", bar=" << tile.bar << L", hit=" << hit << L"\n";
                if (hit != before.at(index++) || !wcscmp(name, L"Graft.UsageMeter"))
                    throw std::runtime_error("Overlay blocked hit testing");
            }
            overlay.draw({});
            if (overlay.visible())
                throw std::runtime_error("Inactive meter still visible");
        }
        return 0;
    } catch (std::exception const &e) {
        std::cerr << e.what();
        return 1;
    } catch (winrt::hresult_error const &e) {
        std::cerr << winrt::to_string(e.message());
        return 1;
    }
}
