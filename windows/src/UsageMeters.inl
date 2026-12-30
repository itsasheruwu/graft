// Members of UI. Only the dispatcher touches the controls and shell icons.
struct Provider {
    const wchar_t *name;
    const wchar_t *key;
    const wchar_t *cli;
    JsonObject usage;
    TextBlock label{nullptr};
    ProgressBar bar{nullptr};
    std::wstring error;
    double next{};
    bool busy = false, checkingReset = false;
};
Provider meters[3] = {{L"ChatGPT / Codex", L"dockAIUsageCodex", L"codex"},
                      {L"Claude", L"dockAIUsageClaude", L"claude"},
                      {L"Cursor", L"dockAIUsageCursor", L"cursor"}};
std::atomic_bool monitoring{true};
TextBlock autoStatus{nullptr};
std::wstring autoMessage;
static double unixNow() {
    return graft::detail::NowMilliseconds() / 1000.;
}

graft::taskbar::Overlay taskbar;
std::array<graft::taskbar::Reading, 3> readings{};
DispatcherTimer overlayTimer;
bool discovering = false;
ULONGLONG nextDiscovery = 0;
fire_and_forget findButtons() {
    auto self = shared_from_this();
    auto dispatcher = root.DispatcherQueue();
    discovering = true;
    co_await resume_background();
    std::vector<graft::taskbar::Tile> tiles;
    try {
        tiles = graft::taskbar::discover();
    } catch (...) {
    }
    dispatcher.TryEnqueue([self, tiles = std::move(tiles)]() mutable {
        self->discovering = false;
        if (self->closed || !self->overlayTimer.IsEnabled())
            return;
        self->taskbar.refresh(std::move(tiles));
        self->taskbar.draw(self->readings);
    });
}
void startOverlays() {
    overlayTimer.Interval(std::chrono::milliseconds(80));
    overlayTimer.Tick([this](auto &&, auto &&) {
        if (!discovering && GetTickCount64() >= nextDiscovery) {
            nextDiscovery = GetTickCount64() + 800;
            findButtons();
        }
        taskbar.draw(readings);
    });
}
void stopOverlays() {
    overlayTimer.Stop();
    taskbar.clear();
    nextDiscovery = 0;
}
static std::wstring countdown(double seconds) {
    if (seconds < 60)
        return L"<1m";
    auto m = static_cast<long long>(seconds / 60);
    if (m >= 1440)
        return std::to_wstring(m / 1440) + L"d " + std::to_wstring(m % 1440 / 60) + L"h";
    if (m >= 60)
        return std::to_wstring(m / 60) + L"h " + std::to_wstring(m % 60) + L"m";
    return std::to_wstring(m) + L"m";
}
void drawMeter(int index, bool enabled) {
    auto &m = meters[index];
    double used = -1, reset = 0;
    auto date = unixNow();
    if (enabled)
        for (auto const &item : ja(m.usage, L"windows")) {
            auto slot = item.GetObject();
            auto time = jn(slot, L"resetsAt");
            auto value = 100 - jn(slot, L"remainingPercent", 101);
            if ((!time || time > date) && value > used) {
                used = value;
                reset = time;
            }
        }
    auto percent = static_cast<int>(std::round(used));
    std::wstring detail = !enabled           ? L"Off"
                          : !m.error.empty() ? m.error
                          : m.busy           ? L"Checking…"
                                             : L"No current usage window";
    if (percent >= 0) {
        detail = std::to_wstring(percent) + L"% used";
        if (reset)
            detail += L"  ·  Resets in " + countdown(reset - date);
    }
    if (m.label)
        m.label.Text(detail);
    if (m.bar) {
        m.bar.Visibility(percent < 0 ? Visibility::Collapsed : Visibility::Visible);
        m.bar.Value(std::max(0, percent));
    }
    readings[index] = {percent, reset ? countdown(reset - date) : std::wstring{}};
    bool active = std::any_of(readings.begin(), readings.end(), [](auto const &r) { return r.percent >= 0; });
    if (active && !overlayTimer.IsEnabled())
        overlayTimer.Start();
    if (!active && overlayTimer.IsEnabled())
        stopOverlays();
}
fire_and_forget pollMeter(int index, bool automatic) {
    auto self = shared_from_this();
    auto dispatcher = root.DispatcherQueue();
    auto &m = meters[index];
    m.busy = true;
    m.checkingReset = automatic;
    auto provider = std::wstring(m.cli);
    co_await resume_background();
    JsonObject result, usage;
    std::wstring error;
    try {
        if (automatic) {
            result = graft::CodexIntegration::monitor(*state, [this] { return monitoring.load(); });
            if (result.HasKey(L"usage"))
                usage = result.GetNamedObject(L"usage");
            auto outcome = js(result, L"outcome");
            if (outcome == L"reset" || outcome == L"alreadyRedeemed" || outcome == L"nothingToReset" ||
                outcome == L"noCredit")
                services->record(L"System", L"info", L"Automatic Codex reset", outcome);
        } else
            usage = index == 0 ? graft::CodexIntegration::readUsage() : graft::Services::providerUsage(provider);
    } catch (...) {
        error = index == 0 ? L"Check Codex sign-in and CLI availability."
                           : L"Check CodexBar CLI and provider sign-in.";
    }
    dispatcher.TryEnqueue([self, index, result, usage, error, automatic] {
        if (self->closed)
            return;
        auto &meter = self->meters[index];
        meter.busy = false;
        meter.checkingReset = false;
        meter.next = unixNow() + 60;
        try {
            auto prefs = self->state->local();
            meter.error = error;
            meter.usage = usage;
            if (automatic) {
                auto code = js(result, L"outcome");
                meter.next = std::min(meter.next, jn(result, L"nextCheck", meter.next));
                if (!error.empty())
                    self->autoMessage = L"Check failed. Retrying in one minute.";
                else if (code == L"accountChanged")
                    self->autoMessage = L"Paused. Sign in to the approved account or re-enable for this one.";
                else if (code == L"inventoryUnavailable")
                    self->autoMessage = L"Waiting for credit expiration details from Codex.";
                else if (code == L"paused")
                    self->autoMessage = L"Paused. Resolve any pending manual attempt first.";
                else if (code == L"monitoring") {
                    double soonest = 0;
                    for (auto const &date : ja(usage, L"expiries"))
                        if (!soonest || date.GetNumber() < soonest)
                            soonest = date.GetNumber();
                    self->autoMessage = soonest ? L"Next credit expires in " + countdown(soonest - unixNow())
                                                : L"No expiring credits. Checking every minute.";
                } else {
                    self->autoMessage = L"Last check · " + code;
                    meter.next = unixNow() + 3;
                }
                if (self->autoStatus && jb(prefs, L"codexAutoUseResetsEnabled"))
                    self->autoStatus.Text(self->autoMessage);
            }
            self->drawMeter(index, jb(prefs, L"dockAIUsageEnabled") && jb(prefs, meter.key, true));
        } catch (...) {
            self->show(errorText(), true);
        }
    });
}
void usageTick(bool refresh = false) {
    auto prefs = state->local();
    for (int i = 0; i < 3; ++i) {
        auto &m = meters[i];
        bool enabled = jb(prefs, L"dockAIUsageEnabled") && jb(prefs, m.key, true);
        bool automatic = i == 0 && jb(prefs, L"codexAutoUseResetsEnabled");
        if (refresh)
            m.next = 0;
        if ((enabled || automatic) && !m.busy && unixNow() >= m.next)
            pollMeter(i, automatic);
        if (!enabled && !automatic) {
            m.usage = JsonObject();
            m.next = 0;
        }
        drawMeter(i, enabled);
    }
}
void usagePage(StackPanel const &applications) {
    auto rows = optionRow(
        applications, L"Show AI usage on taskbar icons", L"Hover over an app icon to see its reset time",
        L"\uE9D9", toggle(L"Show AI usage on taskbar icons", L"dockAIUsageEnabled", false), L"AI usage settings");
    rows.Children().Append(text(
        L"Open or pin each app. ChatGPT uses Codex. Claude and Cursor require a configured CodexBar CLI on PATH.",
        12, true));
    for (auto &m : meters) {
        auto panel = stack(4);
        auto heading = option(m.name, toggle(m.name, m.key, false, true));
        m.label = text(L"", 12, true);
        heading.Children().GetAt(0).as<StackPanel>().Children().Append(m.label);
        panel.Children().Append(heading);
        m.bar = ProgressBar();
        m.bar.Maximum(100);
        m.bar.Margin({0, 0, 0, 4});
        panel.Children().Append(m.bar);
        rows.Children().Append(panel);
    }
    addrow(rows, row(L"Refresh usage", L"Checks run every minute while Graft is open",
                     button(L"Check now", [this] { usageTick(true); }), L"\uE895"));
    usageTick();
}
void setAutomatic(bool enable) {
    if (!enable) {
        state->setLocal(L"codexAutoUseResetsEnabled", JsonValue::CreateBooleanValue(false));
        autoMessage.clear();
        render();
        return;
    }
    if (!js(state->local(), L"codexResetPendingAttempt").empty()) {
        render();
        show(L"Resolve the pending reset before enabling automatic use.", true);
        return;
    }
    confirm(
        L"Automatically use expiring Codex resets?",
        L"Graft can spend a banked reset without another prompt during its last five minutes, only on the current "
        L"Codex account and when eligible. It checks every minute while running. Turn this off at any time.",
        [this] {
            async(
                [this] {
                    auto usage = graft::CodexIntegration::readUsage();
                    auto binding = js(usage, L"accountBinding");
                    if (binding.empty())
                        throw std::runtime_error("Codex did not identify the signed-in account.");
                    JsonObject changes;
                    changes.Insert(L"codexAutoBinding", JsonValue::CreateStringValue(binding));
                    changes.Insert(L"codexAutoUseResetsEnabled", JsonValue::CreateBooleanValue(true));
                    state->updateLocal(changes);
                },
                L"Automatic resets enabled for this account.",
                [this](bool ok) {
                    if (ok)
                        meters[0].next = 0;
                    render();
                });
        });
}
