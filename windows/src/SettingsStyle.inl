// Shared WinUI settings geometry and palette.
using Tint = winrt::Windows::UI::Color;
constexpr Tint blue{255, 38, 124, 239}, mint{255, 20, 170, 133}, indigo{255, 99, 87, 216},
    orange{255, 237, 132, 23}, teal{255, 16, 151, 168}, pink{255, 229, 65, 120}, green{255, 43, 166, 81},
    cyan{255, 13, 156, 209}, violet{255, 150, 79, 205};

Tint tintFor(std::wstring_view glyph) {
    if (glyph == L"\uE708")
        return indigo;
    if (glyph == L"\uE790" || glyph == L"\uE81C")
        return teal;
    if (glyph == L"\uEB9F")
        return pink;
    if (glyph == L"\uE767" || glyph == L"\uE968" || glyph == L"\uE8B7")
        return orange;
    if (glyph == L"\uE74A")
        return mint;
    if (glyph == L"\uE716" || glyph == L"\uE73F")
        return cyan;
    if (glyph == L"\uE82D")
        return {255, 156, 119, 82};
    if (glyph == L"\uE8BD")
        return {255, 55, 58, 66};
    if (glyph == L"\uE8F2" || glyph == L"\uEA8F")
        return {255, 228, 53, 65};
    if (glyph == L"\uE8D6" || glyph == L"\uE7E8" || glyph == L"\uE770")
        return green;
    if (glyph == L"\uE9D9" || glyph == L"\uE8A7")
        return violet;
    if (glyph == L"\uE890")
        return violet;
    if (glyph == L"\uE7F4")
        return indigo;
    if (glyph == L"\uE823")
        return mint;
    return blue;
}
void column(Grid const &g, double width, GridUnitType type = GridUnitType::Pixel) {
    ColumnDefinition c;
    c.Width(GridLength{width, type});
    g.ColumnDefinitions().Append(c);
}
void track(Grid const &g, GridUnitType type = GridUnitType::Auto) {
    RowDefinition r;
    r.Height({1, type});
    g.RowDefinitions().Append(r);
}
TextBlock text(std::wstring_view value, double size = 14, bool secondary = false) {
    TextBlock t;
    t.Text(value);
    t.FontSize(size);
    t.TextWrapping(TextWrapping::Wrap);
    if (secondary)
        t.Opacity(.71);
    return t;
}
TextBlock heading(std::wstring_view value, double size = 13) {
    auto t = text(value, size);
    t.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    return t;
}
StackPanel stack(double spacing = 0) {
    StackPanel s;
    s.Spacing(spacing);
    return s;
}
void name(DependencyObject const &obj, std::wstring_view value) {
    Automation::AutomationProperties::SetName(obj, value);
}
Button button(std::wstring_view title, std::function<void()> action) {
    Button b;
    b.Content(box_value(title));
    b.FontSize(13);
    b.CornerRadius({7, 7, 7, 7});
    b.Click([action = std::move(action)](auto &&, auto &&) { action(); });
    name(b, title);
    return b;
}
Button subtle(std::wstring_view label) {
    auto b = Markup::XamlReader::Load(L"<Button xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' "
                                      L"Style='{StaticResource SubtleButtonStyle}' CornerRadius='7'/>")
                 .as<Button>();
    name(b, label);
    return b;
}
FontIcon symbol(std::wstring_view glyph, double size) {
    FontIcon i;
    i.FontFamily(FontFamily(L"Segoe Fluent Icons"));
    i.Glyph(glyph);
    i.FontSize(size);
    return i;
}
Border chip(std::wstring_view glyph, double size = 28) {
    auto tint = tintFor(glyph);
    auto lift = [](uint8_t channel) { return static_cast<uint8_t>(channel + (255 - channel) * .23); };
    LinearGradientBrush fill;
    fill.StartPoint({0, 0});
    fill.EndPoint({.22f, 1});
    GradientStop top, bottom;
    top.Color({255, lift(tint.R), lift(tint.G), lift(tint.B)});
    bottom.Color(tint);
    bottom.Offset(1);
    fill.GradientStops().Append(top);
    fill.GradientStops().Append(bottom);
    Border b;
    b.Width(size);
    b.Height(size);
    auto radius = size * .265;
    b.CornerRadius({radius, radius, radius, radius});
    b.Background(fill);
    auto i = symbol(glyph, size * .55);
    i.Foreground(SolidColorBrush({255, 255, 255, 255}));
    b.Child(i);
    return b;
}
Border card(UIElement const &child) {
    auto b = Markup::XamlReader::Load(
                 L"<Border xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' "
                 L"Background='{ThemeResource CardBackgroundFillColorDefaultBrush}' BorderBrush='{ThemeResource "
                 L"CardStrokeColorDefaultBrush}' BorderThickness='1' CornerRadius='13'/>")
                 .as<Border>();
    b.Child(child);
    return b;
}
Grid labeledRow(StackPanel const& label, UIElement const& trailing, std::wstring_view glyph) {
    Grid g;
    g.Padding({14, 9, 14, 9});
    g.ColumnSpacing(12);
    g.MinHeight(48);
    column(g, 28);
    column(g, 1, GridUnitType::Star);
    column(g, 1, GridUnitType::Auto);
    auto icon = chip(glyph);
    icon.VerticalAlignment(VerticalAlignment::Center);
    g.Children().Append(icon);
    label.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(label, 1);
    g.Children().Append(label);
    if (trailing) {
        auto e = trailing.as<FrameworkElement>();
        Grid::SetColumn(e, 2);
        e.VerticalAlignment(VerticalAlignment::Center);
        g.Children().Append(e);
    }
    return g;
}
Grid row(std::wstring_view title, std::wstring_view detail, UIElement const &trailing = nullptr,
         std::wstring_view glyph = L"\uE713") {
    auto label = stack(1);
    label.Children().Append(heading(title, 14));
    if (!detail.empty())
        label.Children().Append(text(detail, 12, true));
    return labeledRow(label, trailing, glyph);
}
Grid option(std::wstring_view title, UIElement const& trailing, std::wstring_view detail=L""){
    Grid line;
    column(line,1,GridUnitType::Star);
    column(line,1,GridUnitType::Auto);
    line.ColumnSpacing(14);
    auto labels=stack(2);
    labels.VerticalAlignment(VerticalAlignment::Center);
    labels.Children().Append(text(title,13));
    if(!detail.empty())labels.Children().Append(text(detail,12,true));
    line.Children().Append(labels);
    auto item=trailing.as<FrameworkElement>();
    Grid::SetColumn(item,1);
    item.VerticalAlignment(VerticalAlignment::Center);
    line.Children().Append(item);
    return line;
}
Border rule(double inset = 0) {
    auto line =
        Markup::XamlReader::Load(L"<Border xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' "
                                 L"Background='{ThemeResource DividerStrokeColorDefaultBrush}' Height='1'/>")
            .as<Border>();
    line.Margin({inset, 0, 0, 0});
    return line;
}
void addrow(StackPanel const &rows, UIElement const &e) {
    if (rows.Children().Size())
        rows.Children().Append(rule(54));
    rows.Children().Append(e);
}
StackPanel sectionRows(StackPanel const &parent, std::wstring_view title, std::wstring_view footer = L"") {
    auto outer = stack(6);
    if (!title.empty()) {
        auto label = heading(title);
        label.Margin({6, 0, 6, 0});
        label.Opacity(.79);
        outer.Children().Append(label);
    }
    auto rows = stack();
    outer.Children().Append(card(rows));
    if (!footer.empty()) {
        Grid note;
        note.Margin({6, 1, 6, 0});
        note.ColumnSpacing(7);
        column(note, 14);
        column(note, 1, GridUnitType::Star);
        auto info = symbol(L"\uE946", 12);
        info.Opacity(.64);
        info.VerticalAlignment(VerticalAlignment::Top);
        info.Margin({0, 3, 0, 0});
        note.Children().Append(info);
        auto f = text(footer, 12, true);
        Grid::SetColumn(f, 1);
        note.Children().Append(f);
        outer.Children().Append(note);
    }
    parent.Children().Append(outer);
    return rows;
}
Grid searchField(TextBox const &box, std::wstring_view label) {
    Grid field;
    box.PlaceholderText(label);
    name(box, label);
    box.FontSize(13);
    box.Padding({32, 5, 10, 6});
    box.CornerRadius({10, 10, 10, 10});
    field.Children().Append(box);
    auto icon = symbol(L"\uE721", 13);
    icon.IsHitTestVisible(false);
    icon.Opacity(.65);
    icon.HorizontalAlignment(HorizontalAlignment::Left);
    icon.Margin({11, 0, 0, 0});
    field.Children().Append(icon);
    return field;
}
StackPanel emptyState(std::wstring_view glyph, std::wstring_view title, std::wstring_view detail) {
    auto view = stack(5);
    view.Padding({20, 26, 20, 26});
    auto mark = symbol(glyph, 25);
    mark.Opacity(.56);
    mark.Margin({0, 0, 0, 5});
    view.Children().Append(mark);
    auto label = heading(title, 15);
    label.TextAlignment(TextAlignment::Center);
    view.Children().Append(label);
    auto message = text(detail, 13, true);
    message.TextAlignment(TextAlignment::Center);
    view.Children().Append(message);
    return view;
}
// A single disclosure action shared by the keyboard button and the row label.
// Keep the switch in a separate column so toggling never expands the row.
void disclosure(Grid const &line, StackPanel const &controls, StackPanel const &content, std::wstring_view label,
                std::function<void(bool)> changed, bool fixed = false) {
    auto arrow = symbol(content.Visibility() == Visibility::Visible ? L"\uE70D" : L"\uE76C", 12);
    auto toggle = subtle(label);
    toggle.Padding({0, 0, 0, 0});
    toggle.Width(30);
    toggle.Height(30);
    toggle.Content(arrow);
    toggle.IsEnabled(!fixed);
    controls.Children().InsertAt(0, toggle);
    if (fixed)
        return;
    auto flip = [arrow, content, changed] {
        bool opening = content.Visibility() != Visibility::Visible;
        changed(opening);
        content.Visibility(opening ? Visibility::Visible : Visibility::Collapsed);
        arrow.Glyph(opening ? L"\uE70D" : L"\uE76C");
    };
    toggle.Click([flip](auto &&, auto &&) { flip(); });
    auto hit = subtle(label);
    hit.IsTabStop(false);
    hit.Padding({0, 0, 0, 0});
    hit.Margin({-11, -6, -8, -6});
    hit.HorizontalAlignment(HorizontalAlignment::Stretch);
    hit.VerticalAlignment(VerticalAlignment::Stretch);
    Automation::AutomationProperties::SetAccessibilityView(hit, Automation::Peers::AccessibilityView::Raw);
    Grid::SetColumnSpan(hit, 2);
    hit.Click([flip](auto &&, auto &&) { flip(); });
    line.Children().Append(hit);
}
