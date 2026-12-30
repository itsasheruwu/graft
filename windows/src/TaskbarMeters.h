#pragma once
#include <windows.h>
#include <array>
#include <string>
#include <vector>

namespace graft::taskbar {
struct Tile {
    HWND bar;
    RECT bounds;
    int provider;
    RECT origin;
};
struct Reading {
    int percent = -1;
    std::wstring countdown;
};
int identify(std::wstring id, std::wstring name);
std::vector<Tile> discover();
class Overlay {
  public:
    Overlay() = default;
    Overlay(Overlay const &) = delete;
    Overlay &operator=(Overlay const &) = delete;
    ~Overlay();
    void refresh(std::vector<Tile> found);
    void draw(std::array<Reading, 3> const &readings);
    void clear();
    size_t visible() const;

  private:
    struct Panel {
        Tile tile;
        HWND window{};
        int percent = -1;
        std::wstring label;
    };
    std::vector<Panel> panels;
    ULONG_PTR drawing{};
};
} // namespace graft::taskbar
