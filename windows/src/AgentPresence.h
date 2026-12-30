#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace graft::presence {
enum class Phase { Idle, Thinking, Reading, Editing, Running, Searching };
enum class Agent { Recent, Codex, Claude };
struct Activity {
    Agent agent = Agent::Recent;
    Phase phase = Phase::Idle;
    int64_t start{};
    bool active() const { return phase != Phase::Idle; }
};
struct Sessions {
    Activity codex{Agent::Codex}, claude{Agent::Claude};
    Agent latest = Agent::Recent;
};
struct Preferences {
    std::wstring id;
    bool enabled{}, task{true}, timer{true};
    Agent preferred = Agent::Recent;
    bool operator==(Preferences const&) const = default;
};
struct Display {
    std::wstring name, details, image;
    int64_t start{};
    bool operator==(Display const&) const = default;
};
struct Status {
    Activity activity;
    std::wstring message;
};
bool validId(std::wstring_view id);
Display describe(Activity const&, Preferences const&);
Phase classify(std::string_view tail, bool codex);
std::wstring defaultApplicationId();
Activity selectAgent(Sessions const&, Preferences const&);
Sessions detect(std::filesystem::path const& codex, std::filesystem::path const& claude);
class Client {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit Client(std::wstring pipePrefix = LR"(\\?\pipe\discord-ipc-)");
    ~Client();
    void configure(Preferences const&, bool localPreview);
    Status status() const;
};
}
