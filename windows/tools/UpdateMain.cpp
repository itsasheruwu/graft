#include "Updates.h"
#include "State.h"
#include <iostream>
#include <stdexcept>
#include <charconv>
using namespace graft;
using namespace graft::updates;

static void waitForApp(wchar_t const *raw) {
    auto text = winrt::to_string(raw);
    DWORD pid{};
    auto last = text.data() + text.size();
    auto result = std::from_chars(text.data(), last, pid);
    if (result.ec != std::errc{} || result.ptr != last || !pid)
        throw std::runtime_error("Invalid Graft process.");
    winrt::handle parent(OpenProcess(SYNCHRONIZE, FALSE, pid));
    if (!parent) {
        if (GetLastError() == ERROR_INVALID_PARAMETER)
            return;
        throw std::runtime_error("Cannot wait for Graft to quit.");
    }
    if (WaitForSingleObject(parent.get(), 60000) != WAIT_OBJECT_0)
        throw std::runtime_error("Graft is still running.");
}

int wmain(int argc, wchar_t **argv) {
    winrt::init_apartment();
    bool applying = false, restart = false;
    try {
        std::wstring cmd = argc > 1 ? argv[1] : L"";
        if (cmd == L"--check" && argc == 2) {
            auto result = check(false);
            std::cout << (result.empty() ? "Up to date" : result) << "\n";
            return 0;
        }
        if (cmd == L"--verify" && argc == 4) {
            auto release = verifyManifest(detail::ReadBoundedFile(argv[2], maxFeed));
            verifyArchive(release, detail::ReadBoundedFile(argv[3], maxArchive));
            if (release.tag != version)
                throw std::runtime_error("The manifest version differs from this build.");
            std::cout << "Verified Windows " << release.tag << " " << release.hash << "\n";
            return 0;
        }
#ifdef GRAFT_UPDATE_TEST
        if (cmd == L"--test" && argc == 2) {
            if (parseVersion("1.10.0") <= parseVersion("1.9.99"))
                return 1;
            for (auto invalid : {"1.2", "-1.0.0", "01.0.0", "1.2.3.4", "1.0.3/test", "1..3", "1.0.65536"}) {
                try {
                    parseVersion(invalid);
                    return 1;
                } catch (std::exception const &) {
                }
            }
            try {
                verifyManifest(R"({"signature":"AQ==","manifest":"YQ=="})");
                return 1;
            } catch (...) {
            }
            try {
                verifyArchive({"1.0.4", 3, std::string(64, '0')}, "abc");
                return 1;
            } catch (...) {
            }
            return 0;
        }
        if (cmd == L"--same-version" && argc == 3 && fs::exists(folder() / L"fixture.marker")) {
            install(folder(), fs::absolute(argv[2]), version);
            return 0;
        }
        if (cmd == L"--fixture" && argc == 3 && fs::exists(folder() / L"fixture.marker")) {
            install(folder(), fs::absolute(argv[2]), "1.0.2");
            return 0;
        }
#endif
        if (cmd != L"--apply" || (argc != 3 && argc != 4) || (argc == 4 && std::wstring(argv[3]) != L"--restart"))
            return 2;
        applying = true;
        restart = argc == 4;
        waitForApp(argv[2]);
        auto root = folder();
        winrt::handle mutex(CreateMutexW(nullptr, TRUE, L"Local\\Graft.Windows.SingleInstance.v1"));
        if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS)
            throw std::runtime_error("Another copy of Graft is running.");
        install(root, cache(), version);
        mutex.close();
        if (restart) {
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            if (!CreateProcessW((root / L"Graft.exe").c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr,
                                root.c_str(), &si, &pi))
                throw std::runtime_error("The update is installed. Open Graft.exe to continue.");
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        return 0;
    } catch (...) {
        std::string why = "The Windows update could not be verified.";
        try {
            throw;
        } catch (std::exception const &error) {
            why = error.what();
        } catch (...) {
        }
        std::cerr << why << "\n";
        if (applying) {
            try {
                detail::AtomicWrite(cache() / L"last-error.txt", why);
            } catch (...) {
            }
            if (restart)
                MessageBoxW(nullptr, winrt::to_hstring(why).c_str(), L"Graft update", MB_ICONERROR);
        }
        return 1;
    }
}
