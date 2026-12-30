// Native split shell. Only the navigation rail collapses at narrow widths.
Grid toolbar;
TextBlock pageTitle, subtitle;
Border statusDot;
Button connectionButton;
std::wstring renderedPage;

void connectionState(bool online) {
    auto message = online ? L"Extension connected" : L"Extension offline";
    connection.Text(message);
    name(connectionButton, message);
    statusDot.Background(SolidColorBrush(online ? green : Tint{255, 139, 144, 154}));
}
void makeShell() {
    MONITORINFO display{sizeof(MONITORINFO)};
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &display)) {
        auto dpi = GetDpiForWindow(hwnd);
        auto width = std::min<int>(MulDiv(1000, dpi, 96), display.rcWork.right - display.rcWork.left);
        auto height = std::min<int>(MulDiv(800, dpi, 96), display.rcWork.bottom - display.rcWork.top);
        window.AppWindow().Resize({width, height});
    }
    window.ExtendsContentIntoTitleBar(true);
    if (!winrt::Windows::UI::ViewManagement::AccessibilitySettings().HighContrast()) {
        auto resource = [this](std::wstring_view key, Tint color) {
            root.Resources().Insert(box_value(hstring(key)), SolidColorBrush(color));
        };
        for (auto suffix : {L"", L"PointerOver", L"Pressed"}) {
            auto color = *suffix == 0                              ? blue
                         : std::wstring_view(suffix) == L"Pressed" ? Tint{255, 22, 92, 196}
                                                                   : Tint{255, 52, 142, 252};
            resource(std::wstring(L"ToggleSwitchFillOn") + suffix, color);
            resource(std::wstring(L"ToggleSwitchStrokeOn") + suffix, color);
            resource(std::wstring(L"ToggleSwitchKnobFillOn") + suffix, {255, 255, 255, 255});
        }
        resource(L"ListViewItemBackgroundSelected", {40, 63, 137, 245});
        resource(L"ListViewItemBackgroundSelectedPointerOver", {52, 63, 137, 245});
        resource(L"ListViewItemSelectionIndicatorBrush", blue);
    }
    column(root, 216);
    column(root, 1, GridUnitType::Star);
    auto rail = Grid();
    rail.Background(SolidColorBrush({9, 78, 134, 226}));
    track(rail);
    track(rail, GridUnitType::Star);
    track(rail);
    root.Children().Append(rail);
    auto identity = Grid();
    identity.Margin({15, 39, 10, 23});
    identity.ColumnSpacing(11);
    column(identity, 36);
    column(identity, 1, GridUnitType::Star);
    Border mark;
    mark.Width(36);
    mark.Height(36);
    mark.CornerRadius({9, 9, 9, 9});
    ImageBrush image;
    auto logoPath = graft::updates::folder() / L"resources" / L"graft-256.png";
    image.ImageSource(Imaging::BitmapImage(winrt::Windows::Foundation::Uri(logoPath.wstring())));
    mark.Background(image);
    identity.Children().Append(mark);
    auto labels = stack(1);
    labels.Children().Append(heading(L"Graft", 18));
    labels.Children().Append(text(L"Windows and web tweaks", 11, true));
    Grid::SetColumn(labels, 1);
    identity.Children().Append(labels);
    rail.Children().Append(identity);

    nav.Margin({6, 0, 6, 0});
    nav.SelectionMode(ListViewSelectionMode::Single);
    Grid::SetRow(nav, 1);
    rail.Children().Append(nav);
    std::vector<TextBlock> captions;
    for (auto [title, glyph] : std::vector<std::pair<std::wstring, std::wstring>>{{L"Web Extension", L"\uE774"},
                                                                                  {L"Windows Tweaks", L"\uE770"},
                                                                                  {L"Activity", L"\uE81C"},
                                                                                  {L"Connection", L"\uE968"}}) {
        ListViewItem item;
        item.Tag(box_value(title));
        name(item, title);
        item.Padding({12, 4, 4, 4});
        item.MinHeight(42);
        item.MinWidth(0);
        item.CornerRadius({9, 9, 9, 9});
        ToolTipService::SetToolTip(item, box_value(title));
        auto line = stack(10);
        line.Orientation(Orientation::Horizontal);
        line.Children().Append(chip(glyph, 22));
        auto caption = text(title, 14);
        caption.VerticalAlignment(VerticalAlignment::Center);
        caption.TextWrapping(TextWrapping::NoWrap);
        captions.push_back(caption);
        line.Children().Append(caption);
        item.Content(line);
        nav.Items().Append(item);
    }
    name(nav, L"Graft sections");
    auto bottom = stack(6);
    bottom.Margin({10, 4, 10, 10});
    bottom.Children().Append(rule());
    connectionButton = subtle(L"Open Connection");
    connectionButton.HorizontalAlignment(HorizontalAlignment::Stretch);
    connectionButton.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    connectionButton.Padding({9, 10, 9, 10});
    auto readout = Grid();
    column(readout, 10);
    column(readout, 1, GridUnitType::Star);
    column(readout, 12);
    readout.ColumnSpacing(8);
    statusDot.Width(8);
    statusDot.Height(8);
    statusDot.CornerRadius({4, 4, 4, 4});
    readout.Children().Append(statusDot);
    connection = text(L"", 12, true);
    connection.TextWrapping(TextWrapping::NoWrap);
    Grid::SetColumn(connection, 1);
    readout.Children().Append(connection);
    auto arrow = symbol(L"\uE76C", 10);
    arrow.Opacity(.5);
    Grid::SetColumn(arrow, 2);
    readout.Children().Append(arrow);
    connectionButton.Content(readout);
    connectionButton.Click([this](auto &&, auto &&) { navigate(L"Connection"); });
    connectionState(state->connectionStatus().connected);
    bottom.Children().Append(connectionButton);
    Grid::SetRow(bottom, 2);
    rail.Children().Append(bottom);
    root.SizeChanged([this, captions, labels, identity, arrow](auto &&, SizeChangedEventArgs const &args) {
        bool slim = args.NewSize().Width < 835;
        root.ColumnDefinitions().GetAt(0).Width({slim ? 66. : 216., GridUnitType::Pixel});
        auto visibility = slim ? Visibility::Collapsed : Visibility::Visible;
        labels.Visibility(visibility);
        connection.Visibility(visibility);
        arrow.Visibility(visibility);
        identity.Margin({15, slim ? 41. : 39., slim ? 0. : 10., slim ? 26. : 23.});
        connectionButton.Padding({slim ? 17. : 9., 10, slim ? 0. : 9., 10});
        for (auto const &t : captions)
            t.Visibility(visibility);
    });

    auto surface = Markup::XamlReader::Load(
                       L"<Border xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' "
                       L"Background='{ThemeResource LayerFillColorDefaultBrush}' BorderBrush='{ThemeResource "
                       L"DividerStrokeColorDefaultBrush}' BorderThickness='1,0,0,0'/>")
                       .as<Border>();
    Grid::SetColumn(surface, 1);
    root.Children().Append(surface);
    Grid content;
    content.MaxWidth(764);
    surface.Child(content);
    track(content);
    track(content);
    track(content, GridUnitType::Star);
    toolbar.Padding({30, 34, 30, 13});
    toolbar.ColumnSpacing(14);
    column(toolbar, 1, GridUnitType::Star);
    column(toolbar, 1, GridUnitType::Auto);
    auto intro = stack(3);
    pageTitle = heading(L"", 23);
    subtitle = text(L"", 13, true);
    intro.Children().Append(pageTitle);
    intro.Children().Append(subtitle);
    toolbar.Children().Append(intro);
    content.Children().Append(toolbar);
    notice.IsOpen(false);
    notice.IsClosable(true);
    notice.Margin({28, 0, 28, 12});
    Grid::SetRow(notice, 1);
    content.Children().Append(notice);
    scroll.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    scroll.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
    scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    Grid::SetRow(scroll, 2);
    content.Children().Append(scroll);

    Grid drag;
    drag.Height(32);
    drag.VerticalAlignment(VerticalAlignment::Top);
    Grid::SetColumnSpan(drag, 2);
    root.Children().Append(drag);
    window.Content(root);
    window.SetTitleBar(drag);
    lidEffects = std::make_unique<graft::LidEffects>(hwnd, root);
    configureLid();
    root.ActualThemeChanged([this](auto &&, auto &&) { applyTitleBarTheme(); });
    applyTheme();
    applyWindowSettings();
    nav.SelectionChanged([this](auto &&, auto &&) {
        if (auto item = nav.SelectedItem().try_as<ListViewItem>()) {
            destination = unbox_value<hstring>(item.Tag());
            query.clear();
            render();
        }
    });
    nav.SelectedIndex(0);
}

void preparePage() {
    pageTitle.Text(destination);
    subtitle.Text(destination == L"Web Extension"       ? L"Customize how websites look and work."
                  : destination == L"Windows Tweaks"    ? L"Manage system settings and app integrations."
                  : destination == L"Activity"          ? L"Review the last 200 checks and repairs on this PC."
                  : destination == L"Connection"        ? L"Connect the Graft extension in Chrome or Edge."
                  : destination == L"Listening History" ? L"Recent sessions from watched Spotify friends."
                                                        : L"Recent activity from watched Roblox players.");
    while (toolbar.Children().Size() > 1)
        toolbar.Children().RemoveAtEnd();
    if (renderedPage != destination) {
        scroll.ChangeView(nullptr, box_value(0.).as<winrt::Windows::Foundation::IReference<double>>(), nullptr,
                          true);
        renderedPage = destination;
    }
    page = stack(18);
    page.Padding({28, 2, 28, 30});
    page.HorizontalAlignment(HorizontalAlignment::Stretch);
    scroll.Content(page);
}
void toolbarSearch(TextBox const &box, std::wstring_view label) {
    auto field = searchField(box, label);
    field.Width(208);
    field.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(field, 1);
    toolbar.Children().Append(field);
}
