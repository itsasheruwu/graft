#include "AgentPresence.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <ctime>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

namespace graft::presence {
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

bool validId(std::wstring_view id) {
    return id.size() >= 17 && id.size() <= 20 && id.front() != L'0' &&
           id.find_first_not_of(L"0123456789") == id.npos &&
           (id.size() < 20 || id <= L"18446744073709551615");
}

std::wstring defaultApplicationId() {
#ifdef GRAFT_DISCORD_APPLICATION_ID
    return GRAFT_DISCORD_APPLICATION_ID;
#else
    return L"1586220786115678220";
#endif
}

Activity selectAgent(Sessions const& sessions, Preferences const& prefs) {
    bool codex = sessions.codex.active();
    bool claude = sessions.claude.active();
    if (!codex && !claude) return {};
    auto first = prefs.preferred == Agent::Recent ? sessions.latest : prefs.preferred;
    return codex && (!claude || first == Agent::Codex) ? sessions.codex : sessions.claude;
}

// Only these fixed strings and an optional timestamp can cross the IPC boundary.
Display describe(Activity const& a, Preferences const& prefs) {
    if (!a.active()) return {};
    Display out;
    const bool codex = a.agent == Agent::Codex;
    out.name = codex ? L"Codex" : L"Claude Code";
    out.image = L"https://cdn.jsdelivr.net/npm/@lobehub/icons-static-png@2.13.0/dark/";
    out.image += codex ? L"codex-color.png" : L"claudecode-color.png";
    out.details = L"Working on a task";
    if (prefs.task) {
        switch (a.phase) {
        case Phase::Reading: out.details = L"Reading files"; break;
        case Phase::Editing: out.details = L"Editing code"; break;
        case Phase::Running: out.details = L"Running tools"; break;
        case Phase::Searching: out.details = L"Searching"; break;
        default: out.details = L"Thinking"; break;
        }
    }
    if (prefs.timer) out.start = a.start;
    return out;
}

namespace {
winrt::hstring stringField(JsonObject const& data, std::wstring_view key) {
    auto value = data.TryLookup(key);
    return value && value.ValueType() == JsonValueType::String ? value.GetString() : winrt::hstring{};
}
Phase tool(std::wstring_view name) {
    if (name == L"Edit" || name == L"Write" || name == L"MultiEdit" || name == L"apply_patch") return Phase::Editing;
    if (name == L"Read" || name == L"read_file" || name == L"view_image") return Phase::Reading;
    if (name == L"Grep" || name == L"Glob" || name == L"WebSearch" || name == L"web_search") return Phase::Searching;
    return Phase::Running;
}
}

Phase classify(std::string_view tail, bool codex) {
    // Walk complete events newest first. Ignore partial writes, telemetry and
    // unrelated records. Never use message text or tool arguments for presence.
    while (!tail.empty()) {
        auto pos = tail.rfind('\n');
        auto line = tail.substr(pos == tail.npos ? 0 : pos + 1);
        tail = pos == tail.npos ? std::string_view{} : tail.substr(0, pos);
        if (line.empty() || line.front() != '{') continue;
        try {
            JsonObject event{nullptr};
            if (!JsonObject::TryParse(winrt::to_hstring(line), event)) continue;
            auto type = event.GetNamedString(L"type", L"");
            if (codex) {
                if (type != L"event_msg" && type != L"response_item") continue;
                auto payload = event.GetNamedObject(L"payload");
                auto kind = payload.GetNamedString(L"type", L"");
                if (kind == L"task_complete" || kind == L"turn_aborted" || kind == L"task_failed" ||
                    (kind == L"message" && stringField(payload,L"phase") == L"final_answer")) return Phase::Idle;
                if (kind == L"function_call" || kind == L"custom_tool_call") return tool(payload.GetNamedString(L"name", L""));
                if (kind == L"web_search_call") return Phase::Searching;
                if (kind == L"reasoning" || kind == L"task_started" || kind == L"user_message" ||
                    kind == L"function_call_output" || kind == L"custom_tool_call_output") return Phase::Thinking;
            } else {
                if (type == L"system" && event.GetNamedString(L"subtype", L"") == L"turn_duration") return Phase::Idle;
                if (type == L"assistant") {
                    auto msg = event.GetNamedObject(L"message");
                    auto stop = stringField(msg,L"stop_reason");
                    if (stop == L"end_turn" || stop == L"stop_sequence" || stop == L"max_tokens") return Phase::Idle;
                    auto content = msg.GetNamedArray(L"content");
                    for (auto i = content.Size(); i > 0; --i) {
                        auto part = content.GetObjectAt(i - 1);
                        if (part.GetNamedString(L"type", L"") == L"tool_use") return tool(part.GetNamedString(L"name", L""));
                    }
                    return Phase::Thinking;
                }
                if (type == L"call-started" || type == L"api-request" || type == L"user") return Phase::Thinking;
            }
        } catch (winrt::hresult_error const&) {}
    }
    return Phase::Idle;
}

namespace {
fs::path home(wchar_t const* variable, wchar_t const* fallback) {
    wchar_t path[32768]{};
    auto n = GetEnvironmentVariableW(variable, path, ARRAYSIZE(path));
    if (n && n < ARRAYSIZE(path)) return path;
    n = GetEnvironmentVariableW(L"USERPROFILE", path, ARRAYSIZE(path));
    return n && n < ARRAYSIZE(path) ? fs::path(path) / fallback : fs::path{};
}
Phase readTail(fs::path const& file, bool codex) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    std::streamoff end = input.tellg();
    if (end <= 0) return Phase::Idle;
    auto length = std::min<std::streamoff>(end, 256 * 1024);
    input.seekg(end - length);
    std::string bytes(static_cast<size_t>(length), '\0');
    input.read(bytes.data(), length);
    bytes.resize(static_cast<size_t>(input.gcount()));
    return classify(bytes, codex);
}
}

Sessions detect(fs::path const& codex, fs::path const& claude) {
    Sessions result;
    auto latest = fs::file_time_type::clock::now() - 90s;
    auto cutoff = latest;
    auto scan = [&](fs::path const& root, bool isCodex) {
        if (root.empty()) return;
        auto newest = cutoff;
        std::error_code ec;
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        size_t inspected = 0;
        for (; !ec && it != end && inspected++ < 50000; it.increment(ec)) {
            auto const& path = it->path();
            if (it.depth() >= (isCodex ? 3 : 1)) it.disable_recursion_pending();
            if (path.extension() != L".jsonl" || it.depth() != (isCodex ? 3 : 1)) continue;
            if (isCodex && !path.filename().native().starts_with(L"rollout-")) continue;
            std::error_code error;
            auto modified = it->last_write_time(error);
            if (error || modified < cutoff || modified > fs::file_time_type::clock::now() + 5s) continue;
            if (modified < newest) continue;
            auto phase = readTail(path, isCodex);
            if (phase == Phase::Idle) continue;
            newest = modified;
            auto& agent = isCodex ? result.codex : result.claude;
            agent.phase = phase;
            if (modified >= latest) { latest = modified; result.latest = agent.agent; }
        }
    };
    scan(codex, true);
    scan(claude, false);
    return result;
}

namespace {
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    Handle() = default;
    Handle(Handle const&) = delete;
    void reset() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); value = INVALID_HANDLE_VALUE; }
    ~Handle() { reset(); }
};
struct Disconnected {};
struct Rejected {};

class Pipe {
    Handle pipe, event;
    uint64_t serial{};
    void transfer(void* buffer, DWORD length, bool write, Clock::time_point until) {
        auto ptr = static_cast<char*>(buffer);
        while (length) {
            if (Clock::now() >= until) throw Disconnected{};
            OVERLAPPED op{};
            op.hEvent = event.value;
            ResetEvent(op.hEvent);
            DWORD done{};
            auto ok = write ? WriteFile(pipe.value, ptr, length, &done, &op) :
                              ReadFile(pipe.value, ptr, length, &done, &op);
            if (!ok) {
                if (GetLastError() != ERROR_IO_PENDING) throw Disconnected{};
                auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
                if (left <= 0 || WaitForSingleObject(op.hEvent, static_cast<DWORD>(left)) != WAIT_OBJECT_0) {
                    CancelIoEx(pipe.value, &op);
                    GetOverlappedResult(pipe.value, &op, &done, TRUE);
                    throw Disconnected{};
                }
                if (!GetOverlappedResult(pipe.value, &op, &done, FALSE)) throw Disconnected{};
            }
            if (!done) throw Disconnected{};
            ptr += done;
            length -= done;
        }
    }
    void send(DWORD code, std::string const& bytes, Clock::time_point until) {
        DWORD header[]{code, static_cast<DWORD>(bytes.size())};
        transfer(header, sizeof header, true, until);
        transfer(const_cast<char*>(bytes.data()), header[1], true, until);
    }
    bool receive(Clock::time_point until, std::wstring_view nonce) {
        DWORD header[2]{};
        transfer(header, sizeof header, false, until);
        if (header[1] > 1024 * 1024) throw Disconnected{};
        std::string bytes(header[1], '\0');
        transfer(bytes.data(), header[1], false, until);
        if (header[0] == 3) { send(4, bytes, until); return false; }
        if (header[0] == 4) return false;
        if (header[0] == 2) throw Rejected{};
        if (header[0] != 1) throw Disconnected{};
        auto data = JsonObject::Parse(winrt::to_hstring(bytes));
        auto evt = stringField(data,L"evt");
        if (evt == L"ERROR") throw Rejected{};
        if (nonce.empty()) return evt == L"READY";
        return stringField(data,L"cmd") == L"SET_ACTIVITY" && stringField(data,L"nonce") == nonce;
    }
public:
    Pipe() { event.value = CreateEventW(nullptr, TRUE, FALSE, nullptr); }
    bool open() const { return pipe.value != INVALID_HANDLE_VALUE; }
    void close() { pipe.reset(); }
    void connect(std::wstring const& prefix, std::wstring const& id) {
        if (!event.value) throw Disconnected{};
        for (int i = 0; i < 10; ++i) {
            pipe.value = CreateFileW((prefix + std::to_wstring(i)).c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (open()) break;
        }
        if (!open()) throw Disconnected{};
        auto until = Clock::now() + 1500ms;
        send(0, "{\"v\":1,\"client_id\":\"" + winrt::to_string(id) + "\"}", until);
        while (!receive(until, {})) {}
    }
    void pump() {
        auto until = Clock::now() + 500ms;
        DWORD available{};
        for (;;) {
            if (!PeekNamedPipe(pipe.value, nullptr, 0, nullptr, &available, nullptr)) throw Disconnected{};
            if (!available) return;
            receive(until, L"unused");
        }
    }
    void publish(Display const& display) {
        JsonObject command, args;
        auto nonce = std::to_wstring(++serial);
        command.Insert(L"cmd", JsonValue::CreateStringValue(L"SET_ACTIVITY"));
        command.Insert(L"nonce", JsonValue::CreateStringValue(nonce));
        args.Insert(L"pid", JsonValue::CreateNumberValue(GetCurrentProcessId()));
        if (display.details.empty()) args.Insert(L"activity", JsonValue::CreateNullValue());
        else {
            JsonObject a;
            a.Insert(L"name", JsonValue::CreateStringValue(display.name));
            a.Insert(L"type", JsonValue::CreateNumberValue(0));
            a.Insert(L"status_display_type", JsonValue::CreateNumberValue(0));
            JsonObject assets;
            assets.Insert(L"large_image", JsonValue::CreateStringValue(display.image));
            assets.Insert(L"large_text", JsonValue::CreateStringValue(display.name));
            a.Insert(L"assets", assets);
            a.Insert(L"details", JsonValue::CreateStringValue(display.details));
            if (display.start) {
                JsonObject stamp;
                stamp.Insert(L"start", JsonValue::CreateNumberValue(static_cast<double>(display.start)));
                a.Insert(L"timestamps", stamp);
            }
            args.Insert(L"activity", a);
        }
        command.Insert(L"args", args);
        auto until = Clock::now() + 1500ms;
        send(1, winrt::to_string(command.Stringify()), until);
        while (!receive(until, nonce)) {}
    }
};
}

struct Client::Impl {
    std::wstring prefix;
    mutable std::mutex lock;
    std::condition_variable wake;
    Status status;
    Preferences prefs;
    bool preview{}, stopping{};
    uint64_t version{};
    std::thread worker;

    explicit Impl(std::wstring value) : prefix(std::move(value)) {}
    ~Impl() {
        { std::lock_guard guard(lock); stopping = true; }
        wake.notify_all();
        if (worker.joinable()) worker.join();
    }
    void run() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        Pipe pipe;
        Display sent;
        Sessions sessions;
        Activity activity;
        std::wstring connectedId, message;
        Clock::time_point retry{}, nextChange{}, nextScan{};
        auto codex = home(L"CODEX_HOME", L".codex");
        auto claude = home(L"CLAUDE_CONFIG_DIR", L".claude");
        auto clear = [&] {
            if (pipe.open() && !sent.details.empty()) {
                try { pipe.publish({}); } catch (...) {}
            }
            pipe.close();
            sent = {};
            nextChange = {};
        };
        std::unique_lock guard(lock);
        while (!stopping) {
            auto config = prefs;
            bool sharing = config.enabled && validId(config.id);
            bool inspect = preview || sharing;
            auto generation = version;
            guard.unlock();
            try {
                if (!inspect) { sessions = {}; nextScan = {}; }
                else if (Clock::now() >= nextScan) {
                    auto found = detect(codex.empty() ? codex : codex / L"sessions",
                                        claude.empty() ? claude : claude / L"projects");
                    auto keepStart = [](Activity& current, Activity const& previous) {
                        if (current.active()) current.start = previous.active() ? previous.start : std::time(nullptr);
                    };
                    keepStart(found.codex, sessions.codex);
                    keepStart(found.claude, sessions.claude);
                    sessions = found;
                    nextScan = Clock::now() + 3s;
                }
                activity = selectAgent(sessions, config);
                auto id = sharing ? config.id : std::wstring{};
                if (connectedId != id) {
                    clear();
                    connectedId = id;
                    retry = {};
                    message.clear();
                }
                if (id.empty()) message.clear();
                else if (Clock::now() >= retry) {
                    if (!pipe.open()) pipe.connect(prefix, id);
                    else pipe.pump();
                    auto desired = describe(activity, config);
                    if (desired != sent && (!activity.active() || Clock::now() >= nextChange)) {
                        guard.lock();
                        if (stopping || generation != version) continue;
                        guard.unlock();
                        pipe.publish(desired);
                        sent = desired;
                        nextChange = activity.active() ? Clock::now() + 5s : Clock::time_point{};
                    }
                    message = !activity.active() ? L"Connected · Waiting for an agent" :
                              desired != sent ? L"Updating Discord…" :
                              activity.agent == Agent::Codex ? L"Discord accepted Codex activity" : L"Discord accepted Claude Code activity";
                }
            } catch (Rejected const&) {
                pipe.close(); sent = {};
                retry = Clock::now() + 30s;
                message = L"Discord declined the request. Check your Application ID.";
            } catch (...) {
                pipe.close(); sent = {};
                retry = Clock::now() + 6s;
                message = L"Waiting for Discord desktop · Retrying automatically";
            }
            guard.lock();
            if (version == generation) status = {activity, message};
            auto changed = [&]{ return stopping || version != generation; };
            if (inspect) wake.wait_for(guard, 1s, changed);
            else wake.wait(guard, changed);
        }
        guard.unlock();
        clear();
        winrt::uninit_apartment();
    }
};

Client::Client(std::wstring prefix) : impl(std::make_unique<Impl>(std::move(prefix))) {}
Client::~Client() = default;
void Client::configure(Preferences const& config, bool localPreview) {
    std::lock_guard guard(impl->lock);
    if (config == impl->prefs && localPreview == impl->preview) return;
    impl->prefs = config;
    impl->preview = localPreview;
    impl->status.message.clear();
    ++impl->version;
    if (!impl->worker.joinable() && (config.enabled || localPreview))
        impl->worker = std::thread([p = impl.get()] { p->run(); });
    impl->wake.notify_all();
}
Status Client::status() const {
    std::lock_guard guard(impl->lock);
    return impl->status;
}
}
