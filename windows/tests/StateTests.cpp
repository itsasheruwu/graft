#include "State.h"
#include "NativeHost.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

using namespace graft;
namespace {
void Check(bool condition, char const* message) { if (!condition) throw std::runtime_error(message); }
template<class F> void Throws(F&& action, char const* message) {
    bool threw = false; try { action(); } catch (...) { threw = true; }
    Check(threw, message);
}
JsonObject Object(wchar_t const* json) { return JsonObject::Parse(json); }
struct Temporary {
    std::filesystem::path directory;
    Temporary() {
        wchar_t base[MAX_PATH + 1]{};
        Check(GetTempPathW(MAX_PATH, base) != 0, "GetTempPath failed");
        directory = std::filesystem::path(base) / (L"Graft-StateTests-" + detail::NewToken());
        std::filesystem::create_directories(directory);
    }
    ~Temporary() { std::error_code error; std::filesystem::remove_all(directory, error); }
};
std::filesystem::path Executable() {
    std::wstring path(32768, L'\0');
    auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    Check(n && n < path.size(), "GetModuleFileName failed"); path.resize(n); return path;
}
void Increment(State& state) {
    state.mutate([](JsonObject const& root) {
        auto local = root.GetNamedObject(L"windowsSettings");
        local.Insert(L"counter", JsonValue::CreateNumberValue(local.GetNamedNumber(L"counter", 0) + 1));
    });
}
std::vector<uint8_t> Framed(JsonObject const& message) {
    std::vector<uint8_t> bytes;
    WriteNativeMessage(message, [&](std::span<uint8_t const> part) -> size_t {
        auto n = std::min<size_t>(part.size(), 2); bytes.insert(bytes.end(), part.begin(), part.begin() + n); return n;
    });
    return bytes;
}
ByteReader Reader(std::vector<uint8_t> const& bytes, size_t& offset, size_t fragment = 1) {
    return [&bytes, &offset, fragment](std::span<uint8_t> target) -> size_t {
        auto n = std::min({fragment, target.size(), bytes.size() - offset});
        std::copy_n(bytes.begin() + offset, n, target.begin()); offset += n; return n;
    };
}
void StateTests() {
    Temporary temp;
    State state(temp.directory);
    Check(state.browser().Size() == 0 && state.local().Size() == 0, "New state not empty");
    state.receiveBrowserSnapshot(Object(LR"({"futureSetting":{"nested":[true,3,"hello"]},"flag":false})"));
    state.setLocal(L"keepAwake", JsonValue::CreateBooleanValue(true));
    Check(state.browser().HasKey(L"futureSetting"), "Unknown browser setting lost");
    state.setBrowser(L"flag", JsonValue::CreateBooleanValue(true));
    auto first = state.snapshot();
    auto oldToken = first.GetNamedObject(L"browserChangeTokens").GetNamedString(L"flag");
    state.setBrowser(L"flag", JsonValue::CreateBooleanValue(false));
    state.setBrowser(L"flag", JsonValue::CreateBooleanValue(true));
    auto latest = state.snapshot();
    auto token = latest.GetNamedObject(L"browserChangeTokens").GetNamedString(L"flag");
    auto version = latest.GetNamedObject(L"browserSettingVersions").GetNamedNumber(L"flag");
    Check(token != oldToken, "Per-write token was reused");
    JsonObject staleAck; staleAck.Insert(L"flag", JsonValue::CreateStringValue(oldToken));
    state.receiveBrowserSnapshot(Object(LR"({"flag":true})"), staleAck);
    Check(state.snapshot().GetNamedObject(L"pendingBrowserChanges").HasKey(L"flag"), "Stale ABA acknowledgement cleared pending change");
    state.receiveBrowserSnapshot(Object(LR"({"flag":true})"));
    Check(state.snapshot().GetNamedObject(L"pendingBrowserChanges").HasKey(L"flag"), "Equal value without token cleared pending change");
    state.receiveBrowserSnapshot(Object(LR"({"flag":false})"), {}, 0);
    Check(state.browser().GetNamedBoolean(L"flag"), "Browser snapshot overwrote pending UI value");
    JsonObject ack; ack.Insert(L"flag", JsonValue::CreateStringValue(token));
    state.receiveBrowserSnapshot(Object(LR"({"flag":true})"), ack, static_cast<int64_t>(version));
    Check(!state.snapshot().GetNamedObject(L"pendingBrowserChanges").HasKey(L"flag"), "Exact acknowledgement did not clear pending change");
    state.receiveBrowserSnapshot(Object(LR"({"flag":false})"), {}, static_cast<int64_t>(version - 1));
    Check(state.browser().GetNamedBoolean(L"flag"), "Stale browser base revision reverted an acknowledged UI write");
    state.setBrowser(L"retryFlag", JsonValue::CreateBooleanValue(true));
    auto retryBefore = state.snapshot();
    state.retryPending();
    auto retryAfter = state.snapshot();
    auto retryToken = retryAfter.GetNamedObject(L"browserChangeTokens").GetNamedString(L"retryFlag");
    Check(retryToken != retryBefore.GetNamedObject(L"browserChangeTokens").GetNamedString(L"retryFlag"), "Manual retry reused an old acknowledgement token");
    Check(detail::JsonEqual(retryBefore.GetNamedObject(L"pendingBrowserChanges"), retryAfter.GetNamedObject(L"pendingBrowserChanges")), "Manual retry changed queued values");
    auto oldRetryAcks = retryBefore.GetNamedObject(L"browserChangeTokens");
    state.receiveBrowserSnapshot(Object(LR"({"retryFlag":true})"), oldRetryAcks);
    Check(state.snapshot().GetNamedObject(L"pendingBrowserChanges").HasKey(L"retryFlag"), "Pre-retry acknowledgement cleared reissued changes");
    auto file = temp.directory / L"companion-state.json";
    auto bytes = detail::ReadBoundedFile(file, detail::MaximumStateBytes);
    auto blocker = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Check(blocker != INVALID_HANDLE_VALUE, "Could not open write-failure fixture");
    Throws([&] { state.setLocal(L"failedWrite", JsonValue::CreateBooleanValue(true)); }, "Atomic replacement should fail with file held without delete sharing");
    CloseHandle(blocker);
    Check(bytes == detail::ReadBoundedFile(file, detail::MaximumStateBytes), "Failed atomic write changed previous data");
    Check(!state.local().HasKey(L"failedWrite"), "Failed write leaked into state");
    detail::AtomicWrite(file, "{broken");
    Throws([&] { state.setLocal(L"anything", JsonValue::CreateBooleanValue(true)); }, "Corrupt state must not be overwritten");
    Check(detail::ReadBoundedFile(file, 100) == "{broken", "Corrupt state was silently replaced");
}
void ConcurrentTests() {
    Temporary temp;
    State state(temp.directory);
    state.setLocal(L"counter", JsonValue::CreateNumberValue(0));
    std::atomic_bool success = true;
    std::vector<std::jthread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back([&] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try { State peer(temp.directory); for (int n = 0; n < 30; ++n) Increment(peer); }
        catch (...) { success = false; }
        winrt::uninit_apartment();
    });
    threads.clear();
    Check(success && state.local().GetNamedNumber(L"counter") == 120, "Concurrent threads lost state updates");
    std::vector<PROCESS_INFORMATION> processes;
    for (int i = 0; i < 3; ++i) {
        auto command = L"\"" + Executable().native() + L"\" --increment \"" + temp.directory.native() + L"\"";
        STARTUPINFOW startup{}; startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        Check(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process), "Could not create cross-process state test");
        CloseHandle(process.hThread); processes.push_back(process);
    }
    for (auto& process : processes) {
        Check(WaitForSingleObject(process.hProcess, 30000) == WAIT_OBJECT_0, "Cross-process state test timed out");
        DWORD exit{}; GetExitCodeProcess(process.hProcess, &exit); CloseHandle(process.hProcess);
        Check(exit == 0, "Cross-process state writer failed");
    }
    Check(state.local().GetNamedNumber(L"counter") == 210, "Cross-process writers lost state updates");
}
void FramingTests() {
    auto message = Object(LR"({"type":"snapshot","settings":{"unicode":"Graft \u2600"}})");
    auto bytes = Framed(message);
    size_t offset = 0;
    auto decoded = ReadNativeMessage(Reader(bytes, offset));
    Check(decoded && detail::JsonEqual(*decoded, message), "Fragmented native frame did not round-trip");
    Check(!ReadNativeMessage(Reader(bytes, offset)), "Clean EOF not handled");
    auto pair = bytes; pair.insert(pair.end(), bytes.begin(), bytes.end()); offset = 0;
    auto reader = Reader(pair, offset, 3);
    Check(ReadNativeMessage(reader).has_value() && ReadNativeMessage(reader).has_value() && !ReadNativeMessage(reader), "Consecutive native frames failed");
    for (auto invalid : std::vector<std::vector<uint8_t>>{{0,0,0,0}, {0,9,61,0}, {1,0}, {5,0,0,0,'{','}'}, {2,0,0,0,'[',']'}, {2,0,0,0,0xc3,0x28}, {2,0,0,0,'{','}'}}) {
        size_t readOffset = 0;
        Throws([&] { ReadNativeMessage(Reader(invalid, readOffset)); }, "Malformed native frame accepted");
    }
    auto deep = std::string(65, '[') + "0" + std::string(65, ']');
    Throws([&] { detail::ParseObject(deep); }, "Deep JSON was not bounded");
    size_t writes = 0;
    Throws([&] { WriteNativeMessage(message, [&](std::span<uint8_t const>) { return writes++ ? size_t(0) : size_t(1); }); }, "Partial failed write was not detected");
}
void ProtocolTests() {
    Temporary temp;
    State state(temp.directory);
    Check(!state.connectionStatus().connected, "Unseen extension reported connected");
    HandleNativeMessage(state, Object(LR"({"type":"snapshot","settings":false})"));
    Check(!state.connectionStatus().connected, "Invalid snapshot claimed a live connection");
    auto ready = HandleNativeMessage(state, Object(LR"({"type":"snapshot","settings":{"custom":true}})"));
    Check(ready && ready->GetNamedString(L"type") == L"ready", "Snapshot did not return ready");
    Check(state.connectionStatus().connected, "Native snapshot did not touch extension presence");
    Check(!HandleNativeMessage(state, Object(LR"({"type":"futureMessage"})")), "Unknown message type should be tolerated");
    state.setBrowser(L"flag", JsonValue::CreateBooleanValue(true));
    auto before = state.snapshot().GetNamedObject(L"pendingBrowserChanges").Stringify();
    size_t calls = 0;
    Throws([&] { WriteNativeMessage(Object(LR"({"type":"applySettings","changes":{"flag":true}})"), [&](std::span<uint8_t const>) { return ++calls == 1 ? size_t(1) : size_t(0); }); }, "Failed output test did not fail");
    Check(state.snapshot().GetNamedObject(L"pendingBrowserChanges").Stringify() == before, "Failed output cleared pending changes");
    auto notification = Object(LR"({"type":"notification","requestID":"request-1","notification":{"id":"../../safe","title":"Title","message":"Body"}})");
    Check(!HandleNativeMessage(state, notification)->GetNamedBoolean(L"handled"), "Notification claimed handled without app presence");
    state.publishPresence(true, false);
    Check(HandleNativeMessage(state, notification)->GetNamedBoolean(L"handled"), "Notification not queued for present app");
    auto queued = state.drainNotifications();
    Check(queued.size() == 1 && queued[0].GetNamedString(L"title") == L"Title" && state.drainNotifications().empty(), "Notification queue not consumed exactly once");
    state.updateBrowser(Object(LR"({"robloxPlayerWatcherEnabled":true,"robloxPlayerWatcherWhitelist":["123"]})"));
    auto owner = Object(LR"({"type":"getRobloxWatcherOwner","requestID":"owner-1"})");
    Check(!HandleNativeMessage(state, owner)->GetNamedBoolean(L"active"), "Host claimed ownership without active poller");
    state.publishPresence(true, true);
    Check(HandleNativeMessage(state, owner)->GetNamedBoolean(L"active"), "Active poller ownership not reported");
    state.clearPresence();
    Check(!HandleNativeMessage(state, owner)->GetNamedBoolean(L"active"), "Stopped app still owns watcher");
    JsonObject stalePresence = Object(LR"({"canDeliverNotifications":true,"ownsRobloxWatcher":true})");
    auto presenceFile = temp.directory / L"app-presence.json";
    for (auto timestamp : {detail::NowMilliseconds() - 20000, detail::NowMilliseconds() + 20000}) {
        stalePresence.Insert(L"updatedAtEpochMilliseconds", JsonValue::CreateNumberValue(static_cast<double>(timestamp)));
        detail::AtomicWrite(presenceFile, detail::ToUtf8(stalePresence.Stringify()));
        Check(!state.appCanDeliverNotifications() && !state.appOwnsRobloxWatcher(), "Stale or future app presence suppressed extension fallback");
    }
    stalePresence.Insert(L"updatedAtEpochMilliseconds", JsonValue::CreateNumberValue(static_cast<double>(detail::NowMilliseconds())));
    stalePresence.Insert(L"canDeliverNotifications", JsonValue::CreateStringValue(L"true"));
    detail::AtomicWrite(presenceFile, detail::ToUtf8(stalePresence.Stringify()));
    Check(!state.appCanDeliverNotifications() && !state.appOwnsRobloxWatcher(), "Invalid presence capability suppressed extension fallback");
    detail::AtomicWrite(temp.directory / L"companion-state.json", "bad");
    auto error = HandleNativeMessage(state, Object(LR"({"type":"settingsApplied","settings":{"flag":true}})"));
    Check(error && error->GetNamedString(L"type") == L"syncError", "State failure did not return syncError");
}
void BackpressureShutdownTest() {
    Temporary temp;
    State state(temp.directory);
    state.setBrowser(L"largeSetting", JsonValue::CreateStringValue(std::wstring(256 * 1024, L'x')));
    HANDLE hostInput{}, clientOutput{}, clientInput{}, hostOutput{};
    Check(CreatePipe(&hostInput, &clientOutput, nullptr, 4096), "Create backpressure input failed");
    Check(CreatePipe(&clientInput, &hostOutput, nullptr, 4096), "Create backpressure output failed");
    std::atomic_int hostResult = -1;
    std::thread host([&] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        hostResult = RunNativeHost(state, hostInput, hostOutput);
        winrt::uninit_apartment();
    });
    auto cleanup = [&] {
        if (clientOutput) { CloseHandle(clientOutput); clientOutput = nullptr; }
        // Closing the reader also releases an old, uncancellable writer so a
        // failed regression test can report its result without hanging CTest.
        if (clientInput) { CloseHandle(clientInput); clientInput = nullptr; }
        if (host.joinable()) host.join();
        CloseHandle(hostInput); CloseHandle(hostOutput);
    };
    try {
        DWORD available{};
        auto deadline = GetTickCount64() + 5000;
        while (!available && GetTickCount64() < deadline) {
            Check(PeekNamedPipe(clientInput, nullptr, 0, nullptr, &available, nullptr), "Peek backpressure output failed");
            if (!available) Sleep(10);
        }
        Check(available != 0, "Native host did not start backpressure write");
        CloseHandle(clientOutput); clientOutput = nullptr;
        bool stopped = WaitForSingleObject(host.native_handle(), 3000) == WAIT_OBJECT_0;
        cleanup();
        Check(stopped && hostResult == 0, "Host hung when browser closed input without draining output");
    } catch (...) { cleanup(); throw; }
}
void PipeIntegrationTests() {
    Temporary temp;
    State state(temp.directory);
    state.setBrowser(L"flag", JsonValue::CreateBooleanValue(true));
    HANDLE hostInput{}, clientOutput{}, clientInput{}, hostOutput{};
    Check(CreatePipe(&hostInput, &clientOutput, nullptr, 0), "Create host input pipe failed");
    Check(CreatePipe(&clientInput, &hostOutput, nullptr, 0), "Create host output pipe failed");
    std::atomic_int hostResult = -1;
    std::thread host([&] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        hostResult = RunNativeHost(state, hostInput, hostOutput);
        winrt::uninit_apartment();
    });
    auto cleanup = [&] {
        if (clientOutput) { CloseHandle(clientOutput); clientOutput = nullptr; }
        if (host.joinable()) host.join();
        if (hostInput) { CloseHandle(hostInput); hostInput = nullptr; }
        if (hostOutput) { CloseHandle(hostOutput); hostOutput = nullptr; }
        if (clientInput) { CloseHandle(clientInput); clientInput = nullptr; }
    };
    try {
        auto read = [&](std::span<uint8_t> target) -> size_t {
            auto deadline = GetTickCount64() + 5000;
            DWORD available{};
            while (GetTickCount64() < deadline) {
                if (!PeekNamedPipe(clientInput, nullptr, 0, nullptr, &available, nullptr)) throw std::runtime_error("Peek native output failed");
                if (available) break;
                Sleep(10);
            }
            if (!available) throw std::runtime_error("Timed out waiting for native host output");
            DWORD count{};
            if (!ReadFile(clientInput, target.data(), static_cast<DWORD>(std::min<size_t>(target.size(), available)), &count, nullptr)) throw std::runtime_error("Read native output failed");
            return count;
        };
        auto first = ReadNativeMessage(read);
        Check(first && first->GetNamedString(L"type") == L"applySettings", "Host did not push pending settings");
        auto retry = ReadNativeMessage(read);
        Check(retry && detail::JsonEqual(first->GetNamedObject(L"tokens"), retry->GetNamedObject(L"tokens")), "Host did not retry exact pending tokens");
        Check(!state.connectionStatus().connected, "Unanswered pushes claimed a connected extension");
        JsonObject ack;
        ack.Insert(L"type", JsonValue::CreateStringValue(L"settingsApplied"));
        ack.Insert(L"settings", first->GetNamedObject(L"changes"));
        ack.Insert(L"acknowledgements", first->GetNamedObject(L"tokens"));
        ack.Insert(L"baseRevision", first->Lookup(L"revision"));
        auto bytes = Framed(ack);
        for (auto byte : bytes) {
            DWORD written{};
            Check(WriteFile(clientOutput, &byte, 1, &written, nullptr) && written == 1, "Fragmented client write failed");
        }
        bool ready = false;
        for (int i = 0; i < 5 && !ready; ++i) {
            auto response = ReadNativeMessage(read);
            ready = response && response->GetNamedString(L"type") == L"ready";
        }
        Check(ready && state.snapshot().GetNamedObject(L"pendingBrowserChanges").Size() == 0, "Real pipe acknowledgement did not commit");
        cleanup();
        Check(hostResult == 0, "Native host failed on clean pipe shutdown");
    } catch (...) { cleanup(); throw; }
}
void ManifestTests() {
    Check(IsValidExtensionId(L"abcdefghijklmnopabcdefghijklmnop"), "Valid extension ID rejected");
    Check(IsValidExtensionId(L"  aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa  "), "Trimmed extension ID rejected");
    Check(!IsValidExtensionId(L"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA") && !IsValidExtensionId(L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaq"), "Invalid extension ID accepted");
    auto manifest = NativeHostManifest(L"abcdefghijklmnopabcdefghijklmnop", Executable());
    Check(manifest.GetNamedString(L"name") == NativeHostName && manifest.GetNamedString(L"type") == L"stdio", "Incorrect native manifest");
    Check(manifest.GetNamedArray(L"allowed_origins").Size() == 1, "Manifest has overly broad origins");
    Check(manifest.GetNamedArray(L"allowed_origins").GetStringAt(0) == L"chrome-extension://abcdefghijklmnopabcdefghijklmnop/", "Incorrect native origin");
    Throws([&] { NativeHostManifest(L"invalid", Executable()); }, "Invalid extension ID accepted by manifest");
    // Never call InstallNativeHost here: automated tests must not change registry keys.
}
}
int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    try {
        if (argc == 3 && std::wstring_view(argv[1]) == L"--increment") {
            State state(argv[2]); for (int i = 0; i < 30; ++i) Increment(state); return 0;
        }
        StateTests(); ConcurrentTests(); FramingTests(); ProtocolTests(); PipeIntegrationTests(); BackpressureShutdownTest(); ManifestTests();
        std::cout << "PASS: state persistence, thread/process locking, acknowledgement ordering, fragmented framing, failure preservation, notification fallback, pipe shutdown, and manifest validation\n";
        return 0;
    } catch (winrt::hresult_error const& error) {
        std::wcerr << L"FAIL: " << error.message().c_str() << L" (" << error.code().value << L")\n";
    } catch (std::exception const& error) { std::cerr << "FAIL: " << error.what() << '\n'; }
    return 1;
}
