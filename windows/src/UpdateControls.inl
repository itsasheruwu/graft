// UI members. Keep network and signature verification off the dispatcher.
bool checkingUpdates = false, restartForUpdate = false, packaged = false;
ULONGLONG nextUpdateCheck{};
std::wstring readyVersion, updateMessage;
TextBlock updateStatus{nullptr};
StackPanel updatePanel{nullptr};
Button checkButton{nullptr}, installButton{nullptr};
bool automaticUpdates() {
    return localBool(L"automaticUpdates", packaged);
}
void startupUpdates() {
    std::error_code ec;
    packaged = std::filesystem::is_regular_file(graft::updates::folder() / L"START-HERE.txt", ec);
    auto failure = graft::updates::cache() / L"last-error.txt";
    if (std::filesystem::exists(failure, ec)) {
        try {
            updateMessage = graft::detail::FromUtf8(graft::detail::ReadBoundedFile(failure, 4096));
            show(updateMessage, true);
            std::filesystem::remove(failure, ec);
        } catch (...) {
        }
    }
}
void updateControls() {
    if (!updateStatus)
        return;
    updatePanel.Visibility(checkingUpdates || !updateMessage.empty() ? Visibility::Visible
                                                                     : Visibility::Collapsed);
    updateStatus.Text(checkingUpdates ? L"Checking for updates…" : updateMessage);
    checkButton.IsEnabled(!checkingUpdates);
    installButton.Visibility(readyVersion.empty() ? Visibility::Collapsed : Visibility::Visible);
    installButton.IsEnabled(!checkingUpdates);
}
void updateTick() {
    if (!checkingUpdates && GetTickCount64() >= nextUpdateCheck && readyVersion.empty() && automaticUpdates())
        checkUpdates();
}
fire_and_forget checkUpdates() {
    if (checkingUpdates)
        co_return;
    checkingUpdates = true;
    updateControls();
    auto self = shared_from_this();
    auto queue = root.DispatcherQueue();
    co_await resume_background();
    std::wstring release, error;
    try {
        release = graft::detail::FromUtf8(graft::updates::check(true));
    } catch (...) {
        error = errorText();
    }
    queue.TryEnqueue([self, release, error] {
        if (self->closed)
            return;
        self->checkingUpdates = false;
        self->nextUpdateCheck = GetTickCount64() + (error.empty() ? 86400000 : 3600000);
        self->readyVersion = release;
        self->updateMessage = !error.empty()    ? error
                              : release.empty() ? L"Graft is up to date."
                                                : L"Verified version " + release + L" is ready to install.";
        self->updateControls();
    });
}
void finishUpdates() {
    try {
        if (!readyVersion.empty() && (restartForUpdate || automaticUpdates()))
            graft::updates::onExit(restartForUpdate);
    } catch (...) {
        MessageBoxW(hwnd, L"Keep GraftUpdater.exe beside Graft.exe and try again.", L"Graft update", MB_ICONERROR);
    }
}
void updatesGroup() {
    auto rows = group(L"Updates");
    localRow(rows, L"Install updates automatically",
             L"Check daily and install verified Windows releases when you quit Graft.", L"automaticUpdates",
             packaged, L"\uE895");
    checkButton = button(L"Check for Updates", [this] { checkUpdates(); });
    addrow(rows, row(L"Graft " + graft::detail::FromUtf8(graft::updates::version), L"Windows x64", checkButton,
                     L"\uE946"));
    updatePanel = nested(L"");
    updateStatus = text(L"", 13, true);
    updatePanel.Children().Append(updateStatus);
    installButton = button(L"Install and restart", [this] {
        if (checkingUpdates || readyVersion.empty() || dialogBusy || operationBusy)
            return;
        restartForUpdate = true;
        quitting = true;
        window.Close();
    });
    updatePanel.Children().Append(installButton);
    rows.Children().Append(updatePanel);
    updateControls();
}
