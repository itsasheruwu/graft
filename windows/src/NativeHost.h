#pragma once
#include "State.h"
#include <functional>
#include <span>

namespace graft {
inline constexpr wchar_t NativeHostName[] = L"com.itsasheruwu.graft";
inline constexpr uint32_t MaximumIncomingFrameBytes = 4'000'000;
inline constexpr uint32_t MaximumOutgoingFrameBytes = 1024 * 1024;

// Chrome native messaging has a uint32 little-endian byte count followed by UTF-8 JSON.
// Short pipe reads/writes are expected. These testable functions never touch a registry.
using ByteReader = std::function<size_t(std::span<uint8_t>)>;
using ByteWriter = std::function<size_t(std::span<uint8_t const>)>;
std::optional<JsonObject> ReadNativeMessage(ByteReader const& read);
void WriteNativeMessage(JsonObject const& message, ByteWriter const& write);
std::optional<JsonObject> HandleNativeMessage(State& state, JsonObject const& message);
int RunNativeHost(State& state, HANDLE input = GetStdHandle(STD_INPUT_HANDLE),
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE));
int RunNativeHost();
inline int runNativeHost(State& state) { return RunNativeHost(state); }

bool IsValidExtensionId(std::wstring_view extensionId);
JsonObject NativeHostManifest(std::wstring_view extensionId, std::filesystem::path const& hostExecutable);
// Explicit approved action only. Per-user Chrome registration, optionally Edge; never run on startup.
std::filesystem::path InstallNativeHost(std::wstring_view extensionId,
    std::filesystem::path const& hostExecutable, std::filesystem::path dataDirectory = {}, bool includeEdge = true);
bool IsNativeHostRegistered(std::filesystem::path dataDirectory = {}, bool includeEdge = true);
}
