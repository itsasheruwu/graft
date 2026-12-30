#include "TaskbarMeters.h"
#include <objbase.h>
#include <oleauto.h>
#include <UIAutomation.h>
#include <gdiplus.h>
#include <winrt/base.h>
#include <cwctype>
#include <algorithm>
#include <cmath>

namespace graft::taskbar {
namespace {
using namespace Gdiplus;
using winrt::com_ptr;
void normalize(std::wstring &text) {
    for (auto &c : text)
        c = static_cast<wchar_t>(std::towlower(c));
}
std::wstring property(IUIAutomationElement *element, PROPERTYID id) {
    VARIANT v{};
    std::wstring value;
    if (SUCCEEDED(element->GetCachedPropertyValue(id, &v)) && v.vt == VT_BSTR && v.bstrVal)
        value = v.bstrVal;
    VariantClear(&v);
    return value;
}
BOOL CALLBACK collect(HWND window, LPARAM data) {
    wchar_t name[80]{};
    GetClassNameW(window, name, 80);
    if (IsWindowVisible(window) && (!wcscmp(name, L"Shell_TrayWnd") || !wcscmp(name, L"Shell_SecondaryTrayWnd")))
        reinterpret_cast<std::vector<HWND> *>(data)->push_back(window);
    return TRUE;
}
void scan(IUIAutomation *automation, HWND bar, HWND root, std::vector<Tile> &result) {
    RECT origin{};
    if (!GetWindowRect(bar, &origin))
        return;
    com_ptr<IUIAutomationElement> tree;
    if (FAILED(automation->ElementFromHandle(root, tree.put())))
        return;
    com_ptr<IUIAutomationCacheRequest> cache;
    com_ptr<IUIAutomationCondition> condition;
    if (FAILED(automation->CreateCacheRequest(cache.put())) ||
        FAILED(automation->CreateTrueCondition(condition.put())))
        return;
    for (auto id : {UIA_ClassNamePropertyId, UIA_AutomationIdPropertyId, UIA_NamePropertyId,
                    UIA_BoundingRectanglePropertyId, UIA_IsOffscreenPropertyId, UIA_ControlTypePropertyId})
        if (FAILED(cache->AddProperty(id)))
            return;
    com_ptr<IUIAutomationElementArray> list;
    if (FAILED(tree->FindAllBuildCache(TreeScope_Descendants, condition.get(), cache.get(), list.put())))
        return;
    int count{};
    list->get_Length(&count);
    for (int i = 0; i < std::min(512, count); ++i) {
        com_ptr<IUIAutomationElement> item;
        if (FAILED(list->GetElement(i, item.put())))
            continue;
        auto cls = property(item.get(), UIA_ClassNamePropertyId);
        CONTROLTYPEID type{};
        item->get_CachedControlType(&type);
        if (cls != L"Taskbar.TaskListButtonAutomationPeer" && type != UIA_ButtonControlTypeId &&
            type != UIA_ListItemControlTypeId)
            continue;
        BOOL offscreen{};
        RECT bounds{};
        if (FAILED(item->get_CachedBoundingRectangle(&bounds)) ||
            FAILED(item->get_CachedIsOffscreen(&offscreen)) || offscreen || bounds.right - bounds.left < 16 ||
            bounds.bottom - bounds.top < 16)
            continue;
        auto provider =
            identify(property(item.get(), UIA_AutomationIdPropertyId), property(item.get(), UIA_NamePropertyId));
        if (provider >= 0)
            result.push_back({bar, bounds, provider, origin});
    }
}
LRESULT CALLBACK panelProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCHITTEST)
        return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}
HWND makePanel() {
    auto module = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = module;
    cls.lpszClassName = L"Graft.UsageMeter";
    cls.lpfnWndProc = panelProc;
    RegisterClassW(&cls);
    return CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST,
                           cls.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, module, nullptr);
}
void rounded(GraphicsPath &path, float x, float y, float width, float height, float radius) {
    float d = radius * 2;
    path.AddArc(x, y, d, d, 180.f, 90.f);
    path.AddArc(x + width - d, y, d, d, 270.f, 90.f);
    path.AddArc(x + width - d, y + height - d, d, d, 0.f, 90.f);
    path.AddArc(x, y + height - d, d, d, 90.f, 90.f);
    path.CloseFigure();
}
bool paint(HWND window, RECT icon, int provider, int percent, std::wstring const &hover) {
    int w = icon.right - icon.left, h = icon.bottom - icon.top;
    if (w < 16 || h < 16 || w > 512 || h > 512)
        return false;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    void *bits{};
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP surface = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!surface || !dc) {
        DeleteObject(surface);
        DeleteDC(dc);
        return false;
    }
    auto old = SelectObject(dc, surface);
    {
        Bitmap image(w, h, 4 * w, PixelFormat32bppPARGB, static_cast<BYTE *>(bits));
        Graphics g(&image);
        g.Clear(Color(0, 0, 0, 0));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        float side = std::min(w, h) * .84f, x = (w - side) * .5f, y = (h - side) * .5f;
        GraphicsPath clip;
        rounded(clip, x, y, side, side, side * .23f);
        g.SetClip(&clip);
        if (percent > 0) {
            Color tint = provider == 0   ? Color(36, 166, 217)
                         : provider == 1 ? Color(247, 107, 48)
                                         : Color(135, 110, 232);
            auto shade = [&](BYTE alpha) { return Color(alpha, tint.GetR(), tint.GetG(), tint.GetB()); };
            float fill = percent * .01f, top = y + side * (1 - fill),
                  a = side * std::min({.035f, fill / 2, (1 - fill) / 2});
            GraphicsPath wave;
            wave.AddBezier(x, top, x + side * .32f, top - 2 * a, x + side * .68f, top + 2 * a, x + side, top);
            Pen line(shade(230), 1.f);
            g.DrawPath(&line, &wave);
            wave.AddLine(x + side, y + side, x, y + side);
            wave.CloseFigure();
            LinearGradientBrush brush(PointF(x, y), PointF(x, y + side), shade(125), shade(192));
            g.FillPath(&brush, &wave);
        }
        g.ResetClip();
        auto badge = [&](std::wstring const &text, float pos, float size) {
            Font font(L"Segoe UI", size, FontStyleBold, UnitPixel);
            StringFormat style;
            style.SetAlignment(StringAlignmentCenter);
            style.SetLineAlignment(StringAlignmentCenter);
            style.SetFormatFlags(StringFormatFlagsNoWrap);
            RectF box(0.f, pos, static_cast<float>(w), std::ceil(size * 1.4f));
            SolidBrush base(Color(210, 14, 17, 22)), ink(Color(255, 255, 255, 255));
            float width = std::min(w * 1.f, size * (.66f * static_cast<float>(text.size()) + .55f));
            GraphicsPath bg;
            rounded(bg, (w - width) / 2, pos, width, box.Height, box.Height * .24f);
            g.FillPath(&base, &bg);
            g.DrawString(text.c_str(), -1, &font, box, &style, &ink);
        };
        auto size = std::max(7.f, side * .28f);
        badge(std::to_wstring(percent) + L"%", y + side - std::ceil(size * 1.4f), size);
        if (!hover.empty())
            badge(hover, y, std::max(6.f, side * .23f));
        g.Flush(FlushIntentionSync);
    }
    POINT dest{icon.left, icon.top}, src{};
    SIZE size{w, h};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    bool ok = UpdateLayeredWindow(window, nullptr, &dest, &size, dc, &src, 0, &blend, ULW_ALPHA) != FALSE;
    SelectObject(dc, old);
    DeleteObject(surface);
    DeleteDC(dc);
    return ok;
}
} // namespace
int identify(std::wstring id, std::wstring name) {
    normalize(id);
    normalize(name);
    if (id.starts_with(L"appid: "))
        id.erase(0, 7);
    if (id.starts_with(L"openai.codex_") || id.starts_with(L"openai.chatgpt_") || id == L"com.openai.chatgpt" ||
        id.ends_with(L"\\chatgpt.exe") || id.ends_with(L"\\codex.exe"))
        return 0;
    if (id.starts_with(L"claude_") || id == L"com.anthropic.claudefordesktop" || id.ends_with(L"\\claude.exe"))
        return 1;
    if (id == L"todesktop.230313mzl4w4u92" || id == L"com.todesktop.230313mzl4w4u92" ||
        id.ends_with(L"\\cursor.exe") || id == L"cursor")
        return 2;
    if (id.find(L"chrome") != id.npos || id.find(L"msedge") != id.npos)
        return -1;
    auto match = [&](std::wstring const &title) {
        return name == title || name.starts_with(title + L" - ") || name.starts_with(title + L", ");
    };
    if (match(L"codex") || match(L"chatgpt"))
        return 0;
    if (match(L"claude"))
        return 1;
    return match(L"cursor") ? 2 : -1;
}
std::vector<Tile> discover() {
    auto automation = winrt::create_instance<IUIAutomation>(__uuidof(CUIAutomation8));
    if (auto options = automation.try_as<IUIAutomation2>()) {
        options->put_ConnectionTimeout(500);
        options->put_TransactionTimeout(500);
    }
    std::vector<HWND> bars;
    std::vector<Tile> tiles;
    EnumWindows(collect, reinterpret_cast<LPARAM>(&bars));
    for (auto bar : bars) {
        auto before = tiles.size();
        auto bridge = FindWindowExW(bar, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
        if (bridge)
            scan(automation.get(), bar, bridge, tiles);
        if (before == tiles.size())
            scan(automation.get(), bar, bar, tiles);
    }
    return tiles;
}
Overlay::~Overlay() {
    clear();
    if (drawing)
        GdiplusShutdown(drawing);
}
void Overlay::clear() {
    for (auto &p : panels)
        if (p.window)
            DestroyWindow(p.window);
    panels.clear();
}
void Overlay::refresh(std::vector<Tile> found) {
    if (found.size() == panels.size() &&
        std::equal(found.begin(), found.end(), panels.begin(), [](auto &t, auto &p) {
            return t.bar == p.tile.bar && t.provider == p.tile.provider && EqualRect(&t.bounds, &p.tile.bounds) &&
                   EqualRect(&t.origin, &p.tile.origin);
        }))
        return;
    clear();
    for (auto &tile : found)
        panels.push_back({tile});
}
size_t Overlay::visible() const {
    return std::count_if(panels.begin(), panels.end(),
                         [](auto const &p) { return p.window && IsWindowVisible(p.window); });
}
void Overlay::draw(std::array<Reading, 3> const &readings) {
    POINT cursor{};
    GetCursorPos(&cursor);
    for (auto &panel : panels) {
        auto &t = panel.tile;
        auto &reading = readings.at(t.provider);
        auto rect = t.bounds;
        RECT bar{};
        GetWindowRect(t.bar, &bar);
        OffsetRect(&rect, bar.left - t.origin.left, bar.top - t.origin.top);
        POINT center{(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
        if (reading.percent < 0 || !IsWindowVisible(t.bar) || !MonitorFromPoint(center, MONITOR_DEFAULTTONULL) ||
            !PtInRect(&bar, center) || GetAncestor(WindowFromPoint(center), GA_ROOT) != t.bar) {
            if (panel.window && IsWindowVisible(panel.window))
                ShowWindow(panel.window, SW_HIDE);
            continue;
        }
        if (!drawing) {
            GdiplusStartupInput input;
            if (GdiplusStartup(&drawing, &input, nullptr) != Ok)
                return;
        }
        if (!panel.window)
            panel.window = makePanel();
        if (!panel.window)
            continue;
        auto label = PtInRect(&rect, cursor) ? reading.countdown : std::wstring{};
        RECT current{};
        GetWindowRect(panel.window, &current);
        if (panel.percent == reading.percent && panel.label == label && IsWindowVisible(panel.window) &&
            current.left == rect.left && current.top == rect.top)
            continue;
        if (rect.right - rect.left > 2 * (rect.bottom - rect.top))
            rect.right = rect.left + (rect.bottom - rect.top);
        if (paint(panel.window, rect, t.provider, reading.percent, label)) {
            panel.percent = reading.percent;
            panel.label = label;
            SetWindowPos(panel.window, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        }
    }
}
} // namespace graft::taskbar
