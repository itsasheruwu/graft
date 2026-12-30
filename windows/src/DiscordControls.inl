// The preview is local. Only the worker's detected activity can reach Discord.
std::unique_ptr<graft::presence::Client> discord;
graft::presence::Preferences presencePrefs;
struct PresenceView {
    TextBlock status, mode, title, details, elapsed, help;
    Border logo;
    TextBox appId;
    ToggleSwitch share{nullptr};
    Button next{nullptr};
    std::vector<Button> samples;
    std::vector<Border> pixels;
    Border scene;
    int painted = -1;
    DispatcherTimer clock;
    ~PresenceView() { clock.Stop(); }
};
std::unique_ptr<PresenceView> presenceView;
int previewMode = 0, previewPhase = 0;
int64_t sampleStart = std::time(nullptr) - 482;

void startDiscord() {
    auto local = state->local();
    using namespace graft::presence;
    auto preferred = js(local,L"discordPreferredAgent");
    auto id = js(local,L"discordApplicationId");
    presencePrefs = {validId(id) ? id : defaultApplicationId(),
                     jb(local,L"discordPresenceEnabled"),jb(local,L"discordShowTask",true),
                     jb(local,L"discordShowTime",true),
                     preferred == L"codex" ? Agent::Codex : preferred == L"claude" ? Agent::Claude : Agent::Recent};
    previewMode = presencePrefs.enabled ? 2 : 0;
    discord = std::make_unique<graft::presence::Client>();
    discord->configure(presencePrefs, false);
}
void syncDiscord() {
    bool visible = presenceView && IsWindowVisible(hwnd) && !IsIconic(hwnd);
    if (discord) discord->configure(presencePrefs, visible && previewMode == 2);
    if (presenceView) {
        auto& clock = presenceView->clock;
        if (visible && !clock.IsEnabled()) clock.Start();
        if (!visible && clock.IsEnabled()) clock.Stop();
    }
}
void drawAgent(Panel const& art) {
    // A low-resolution terminal companion. Change its expression with each sample.
    for (int y = 0; y != 11; ++y) {
        auto line = stack(2);
        line.Orientation(Orientation::Horizontal);
        for (int x = 0; x != 15; ++x) {
            Border pixel;
            pixel.Width(5); pixel.Height(5);
            pixel.CornerRadius({1,1,1,1});
            line.Children().Append(pixel);
            presenceView->pixels.push_back(pixel);
        }
        art.Children().Append(line);
    }
}
void paintAgent(graft::presence::Phase phase, Tint tint) {
    using P = graft::presence::Phase;
    const char* rows[] = {
        "       *       ", "       #       ", "    #######    ", "   #       #   ",
        "  #         #  ", " ##         ## ", "  #         #  ", "  #         #  ",
        "   #########   ", "     #   #     ", "    ##   ##    "
    };
    switch (phase) {
    case P::Idle: rows[5] = " ## --- --- ## "; break;
    case P::Reading:
        rows[4] = "  # ### ### #  "; rows[5] = " #### *#* #### "; rows[6] = "  # ### ### #  "; break;
    case P::Editing:
        rows[4] = "  # *     * #  "; rows[5] = " ##  *   *  ## "; rows[6] = "  # *     * #  "; break;
    case P::Running:
        rows[4] = "  # *       #  "; rows[5] = " ##  *      ## "; rows[6] = "  # *  **** #  "; break;
    case P::Searching:
        rows[4] = "  #  *   *  #  "; rows[5] = " ## *** *** ## "; rows[6] = "  #  *   *  #  "; break;
    case P::Thinking:
        rows[5] = " ##  *   *  ## "; rows[6] = "  #  *   *  #  "; rows[7] = "  #    *    #  "; break;
    }
    for (int i=0; i<165; ++i) {
        char c = rows[i/15][i%15];
        auto color = c == ' ' ? Tint{22,201,209,255} : c == '#' ? tint : Tint{255,253,253,255};
        presenceView->pixels[i].Background(SolidColorBrush(color));
    }
}
void updateDiscordPreview() {
    using namespace graft::presence;
    if (!presenceView || !discord) return;
    syncDiscord();
    auto& v = *presenceView;
    auto status = discord->status();
    auto now = std::time(nullptr);
    const Phase phases[]{Phase::Editing,Phase::Reading,Phase::Running,Phase::Searching,Phase::Thinking};
    bool live = previewMode == 2;
    Activity sample{previewMode == 1 ? Agent::Claude : Agent::Codex,phases[(previewMode+previewPhase)%5],sampleStart};
    auto activity = live ? status.activity : sample;
    auto display = describe(activity,presencePrefs);
    bool claude = activity.agent == Agent::Claude;
    auto tint = !activity.active() ? Tint{255,184,193,221} :
                claude ? Tint{255,255,174,127} : Tint{255,138,206,255};
    v.status.Text(!validId(presencePrefs.id) ? L"Sharing is off · Connect Discord to get started" :
                  !presencePrefs.enabled ? L"Sharing is off · Preview stays on this PC" :
                  status.message.empty() ? L"Checking agent activity…" : status.message);
    v.mode.Text(live ? L"LIVE PREVIEW" : L"SAMPLE PREVIEW");
    v.mode.Foreground(SolidColorBrush(tint));
    v.title.Text(!activity.active() ? L"No active agents" : display.name);
    v.details.Text(activity.active() ? display.details : L"Discord activity is hidden.");
    auto seconds = std::max<int64_t>(0, now - display.start);
    wchar_t time[64]{};
    swprintf_s(time,L"%02lld:%02lld:%02lld elapsed",seconds/3600,seconds/60%60,seconds%60);
    v.elapsed.Text(time);
    v.elapsed.Visibility(display.start ? Visibility::Visible : Visibility::Collapsed);
    v.elapsed.Foreground(SolidColorBrush(tint));
    v.next.IsEnabled(!live && presencePrefs.task);
    auto expression = presencePrefs.task ? activity.phase : activity.active() ? Phase::Thinking : Phase::Idle;
    auto scene = (claude ? 100 : 0) + previewMode * 10 + static_cast<int>(expression);
    if (v.painted == scene) return;
    v.painted = scene;
    v.logo.Visibility(activity.active() ? Visibility::Visible : Visibility::Collapsed);
    if (activity.active()) {
        auto path = graft::updates::folder()/L"resources"/(claude ? L"discord-claude-code.png" : L"discord-codex.png");
        ImageBrush image;
        image.ImageSource(Imaging::BitmapImage(winrt::Windows::Foundation::Uri(path.wstring())));
        v.logo.Background(image);
    }
    for (int i=0; i<3; ++i) {
        auto& b = v.samples[i];
        bool selected = i == previewMode;
        b.Background(SolidColorBrush(selected ? tint : Tint{19,255,255,255}));
        b.Foreground(SolidColorBrush(selected ? Tint{255,23,25,36} : Tint{255,225,229,245}));
        Automation::AutomationProperties::SetItemStatus(b,selected ? L"Selected" : L"");
    }
    paintAgent(expression,tint);
}
void presenceCard(StackPanel const& parent) {
    auto& v = *presenceView;
    auto panel = stack(12);
    panel.Padding({17,14,17,16});
    v.scene.CornerRadius({13,13,13,13});
    v.scene.RequestedTheme(ElementTheme::Dark);
    LinearGradientBrush gradient;
    gradient.StartPoint({0,0}); gradient.EndPoint({1,.85f});
    GradientStop start,end;
    start.Color({255,27,29,43}); end.Color({255,48,45,87}); end.Offset(1);
    gradient.GradientStops().Append(start); gradient.GradientStops().Append(end);
    v.scene.Background(gradient);
    v.scene.Child(panel);
    parent.Children().Append(v.scene);
    Grid top;
    column(top,1,GridUnitType::Star); column(top,1,GridUnitType::Auto);
    v.mode = heading(L"",11);
    v.mode.CharacterSpacing(105);
    v.mode.VerticalAlignment(VerticalAlignment::Center);
    top.Children().Append(v.mode);
    v.next = button(L"Next activity  →",[this]{ ++previewPhase; updateDiscordPreview(); });
    v.next.FontSize(12); v.next.Padding({10,4,10,4});
    Grid::SetColumn(v.next,1); top.Children().Append(v.next);
    panel.Children().Append(top);

    Grid body;
    body.ColumnSpacing(14);
    column(body,62); column(body,1,GridUnitType::Star); column(body,1,GridUnitType::Auto);
    v.logo.Height(62); v.logo.CornerRadius({14,14,14,14});
    v.logo.VerticalAlignment(VerticalAlignment::Center);
    body.Children().Append(v.logo);
    auto copy = stack(2);
    copy.VerticalAlignment(VerticalAlignment::Center);
    v.title = heading(L"",17);
    copy.Children().Append(v.title);
    v.details = text(L"",14);
    v.elapsed = heading(L"",12);
    copy.Children().Append(v.details); copy.Children().Append(v.elapsed);
    Grid::SetColumn(copy,1); body.Children().Append(copy);
    auto art = stack(2);
    art.VerticalAlignment(VerticalAlignment::Center);
    drawAgent(art);
    Grid::SetColumn(art,2); body.Children().Append(art);
    panel.Children().Append(body);
    Grid picker;
    picker.ColumnSpacing(5);
    for (auto label : {L"Codex",L"Claude Code",L"Live"}) {
        int i = static_cast<int>(v.samples.size());
        column(picker,i == 1 ? 1.45 : 1,GridUnitType::Star);
        auto choice = button(label,[this,i]{ previewMode=i;previewPhase=0;updateDiscordPreview(); });
        choice.FontSize(12);
        choice.HorizontalAlignment(HorizontalAlignment::Stretch);
        choice.Padding({2,6,2,6});
        Grid::SetColumn(choice,i);
        picker.Children().Append(choice);
        v.samples.push_back(choice);
    }
    panel.Children().Append(picker);
}
void discordSection() {
    using namespace graft::presence;
    presenceView = std::make_unique<PresenceView>();
    auto& v = *presenceView;
    auto rows = group(L"Discord Rich Presence");
    v.share = rawToggle(L"Share AI agent activity",presencePrefs.enabled);
    v.share.IsEnabled(validId(presencePrefs.id) || presencePrefs.enabled);
    auto labels = stack(1);
    labels.Children().Append(heading(L"Share AI agent activity",14));
    v.status = text(L"",12,true);
    labels.Children().Append(v.status);
    addrow(rows,labeledRow(labels,v.share,L"\uE8F2"));
    auto content = stack(10);
    content.Padding({14,3,14,14});
    rows.Children().Append(content);
    presenceCard(content);
    content.Children().Append(text(L"Live checks recent Codex and Claude Code session events on this PC. Prompts, filenames and commands stay private. Sharing clears when work stops.",12,true));
    auto setting = [&](std::wstring label, std::wstring key, bool Preferences::*field) {
        auto control = field == &Preferences::enabled ? v.share : rawToggle(label,presencePrefs.*field);
        control.Toggled([this,key,field](auto&& sender,auto&&){
            if (building) return;
            auto t = sender.template as<ToggleSwitch>();
            if (t.IsOn() == presencePrefs.*field) return;
            try {
                state->setLocal(key,JsonValue::CreateBooleanValue(t.IsOn()));
                presencePrefs.*field=t.IsOn();
                if (field == &Preferences::enabled) previewMode = t.IsOn() ? 2 : 0;
                updateDiscordPreview();
            } catch (...) { t.IsOn(presencePrefs.*field); show(errorText(),true); }
        });
        if (field != &Preferences::enabled) content.Children().Append(option(label,control));
    };
    setting(L"",L"discordPresenceEnabled",&Preferences::enabled);
    ComboBox preferred;
    for (auto value : {L"Most recent",L"Codex first",L"Claude Code first"}) preferred.Items().Append(box_value(value));
    preferred.SelectedIndex(static_cast<int>(presencePrefs.preferred));
    name(preferred,L"When both agents are active");
    preferred.SelectionChanged([this](auto&& sender,auto&&){
        auto box = sender.template as<ComboBox>();
        auto next = static_cast<Agent>(box.SelectedIndex());
        if(next==presencePrefs.preferred) return;
        try {
            state->setLocal(L"discordPreferredAgent",JsonValue::CreateStringValue(
                next==Agent::Codex ? L"codex" : next==Agent::Claude ? L"claude" : L"recent"));
            presencePrefs.preferred=next;
            updateDiscordPreview();
        } catch (...) {box.SelectedIndex(static_cast<int>(presencePrefs.preferred)); show(errorText(),true);}
    });
    content.Children().Append(option(L"When both agents are active",preferred));
    setting(L"Show current activity",L"discordShowTask",&Preferences::task);
    setting(L"Show elapsed time",L"discordShowTime",&Preferences::timer);
    content.Children().Append(rule());
    auto setup = stack(8);
    setup.Children().Append(text(L"Both agents use the built-in Discord connection. To use your own application, enter its public Application ID. Clear the field and save to restore the default.",12,true));
    Grid input;
    column(input,1,GridUnitType::Star); column(input,1,GridUnitType::Auto); input.ColumnSpacing(8);
    v.appId.PlaceholderText(L"Application ID");
    v.appId.Text(presencePrefs.id);
    name(v.appId,L"Discord Application ID");
    input.Children().Append(v.appId);
    auto apply=button(L"Save ID",[this]{
        auto& view=*presenceView;
        auto id=std::wstring(view.appId.Text());
        if (id.empty()) id=defaultApplicationId();
        if (!id.empty() && !validId(id)) {
            view.help.Text(L"Use a 17–20 digit public Application ID. Never enter a token or secret.");
            return;
        }
        try {
            if(id!=presencePrefs.id){
                JsonObject change;
                change.Insert(L"discordApplicationId",JsonValue::CreateStringValue(id));
                change.Insert(L"discordPresenceEnabled",JsonValue::CreateBooleanValue(false));
                state->updateLocal(change);
                presencePrefs.id=id;
                presencePrefs.enabled=false;
                view.share.IsOn(false);
            }
            view.appId.Text(id);
            view.share.IsEnabled(validId(id));
            view.help.Text(id.empty() ? L"Enter an Application ID to enable sharing." : presencePrefs.enabled ?
                           L"Application ID saved." : L"Saved. Turn on Share AI agent activity above when ready.");
            updateDiscordPreview();
        } catch (...) {show(errorText(),true);}
    });
    Grid::SetColumn(apply,1); input.Children().Append(apply); setup.Children().Append(input);
    v.help=text(L"Allow activity sharing in Discord’s Activity Privacy settings. Only a public ID is needed.",12,true);
    setup.Children().Append(v.help);
    auto advanced=Expander();
    advanced.Header(box_value(L"Advanced Discord settings"));
    advanced.HorizontalAlignment(HorizontalAlignment::Stretch);
    advanced.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    advanced.Content(setup);
    content.Children().Append(text(L"Open Discord desktop and allow activity sharing in Activity Privacy.",12,true));
    content.Children().Append(advanced);
    v.clock.Interval(std::chrono::seconds(1));
    v.clock.Tick([this](auto&&,auto&&){
        try { updateDiscordPreview(); } catch (...) { show(errorText(),true); }
    });
    refreshVisible=[this]{syncDiscord();};
    updateDiscordPreview();
}
