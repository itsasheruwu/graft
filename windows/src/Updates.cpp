#include "Updates.h"
#include "UpdateKey.h"
#include "State.h"
#include <bcrypt.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <charconv>
#include <stdexcept>
#include <vector>
#include <algorithm>

namespace graft::updates {
namespace {
constexpr wchar_t site[] = L"github.com";
constexpr wchar_t base[] = L"/itsasheruwu/graft/releases/";
constexpr wchar_t feedName[] = L"Graft-Windows-x64.update.json";
constexpr wchar_t zipName[] = L"Graft-Windows-x64.zip";
void require(bool ok, char const *why) {
    if (!ok)
        throw std::runtime_error(why);
}
struct Algorithm {
    BCRYPT_ALG_HANDLE h{};
    explicit Algorithm(LPCWSTR name) {
        require(BCryptOpenAlgorithmProvider(&h, name, nullptr, 0) >= 0, "Windows cryptography is unavailable.");
    }
    ~Algorithm() {
        BCryptCloseAlgorithmProvider(h, 0);
    }
};
struct Key {
    BCRYPT_KEY_HANDLE h{};
    ~Key() {
        if (h)
            BCryptDestroyKey(h);
    }
};
std::array<BYTE, 32> digest(std::string_view bytes) {
    Algorithm alg(BCRYPT_SHA256_ALGORITHM);
    std::array<BYTE, 32> result{};
    require(BCryptHash(alg.h, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char *>(bytes.data())),
                       static_cast<ULONG>(bytes.size()), result.data(), 32) >= 0,
            "Could not hash update.");
    return result;
}
std::vector<BYTE> decode(std::string const &text) {
    require(!text.empty() && text.size() <= maxFeed, "Invalid update data.");
    DWORD length = static_cast<DWORD>(text.size());
    std::vector<BYTE> bytes(length);
    require(CryptStringToBinaryA(text.c_str(), length, CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT, bytes.data(),
                                 &length, nullptr, nullptr) &&
                length,
            "Invalid update encoding.");
    bytes.resize(length);
    return bytes;
}
struct Http {
    HINTERNET h;
    explicit Http(HINTERNET value) : h(value) {
        require(h != nullptr, "Could not connect to the Graft release feed.");
    }
    ~Http() {
        WinHttpCloseHandle(h);
    }
};
std::string fetch(std::wstring const &path, size_t limit) {
    Http session(WinHttpOpen(L"Graft-Windows", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
    WinHttpSetTimeouts(session.h, 5000, 5000, 10000, 20000);
    Http connection(WinHttpConnect(session.h, site, INTERNET_DEFAULT_HTTPS_PORT, 0));
    Http request(WinHttpOpenRequest(connection.h, L"GET", path.c_str(), nullptr, nullptr, nullptr,
                                    WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH));
    DWORD disable = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    require(WinHttpSetOption(request.h, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable)) &&
                WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)),
            "Could not enforce the update download policy.");
    require(WinHttpSendRequest(request.h, nullptr, 0, nullptr, 0, 0, 0) &&
                WinHttpReceiveResponse(request.h, nullptr),
            "Could not download the Graft update. Check your connection.");
    DWORD status{}, size = sizeof(status);
    require(WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status,
                                &size, nullptr) &&
                status == 200,
            "The Windows release is unavailable on GitHub. Try again later.");
    std::string result;
    char buffer[32768];
    DWORD count{};
    auto deadline = GetTickCount64() + 90000;
    for (;;) {
        require(GetTickCount64() < deadline && WinHttpReadData(request.h, buffer, sizeof(buffer), &count),
                "Update download interrupted.");
        if (!count)
            break;
        require(result.size() + count <= limit, "Update download exceeds the allowed size.");
        result.append(buffer, count);
    }
    return result;
}
void launch(fs::path const &exe, std::wstring arguments, bool wait) {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exe.wstring() + L"\" " + arguments;
    require(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                           exe.parent_path().c_str(), &si, &pi),
            "Could not launch the update helper.");
    winrt::handle process(pi.hProcess), thread(pi.hThread);
    if (wait) {
        if (WaitForSingleObject(process.get(), 60000) != WAIT_OBJECT_0) {
            TerminateProcess(process.get(), 1);
            throw std::runtime_error("Extraction timed out.");
        }
        DWORD code{};
        require(GetExitCodeProcess(process.get(), &code) && code == 0,
                "Could not extract the verified Windows package.");
    }
}
void noLinks(fs::path const &path) {
    auto attr = GetFileAttributesW(path.c_str());
    require(attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_REPARSE_POINT),
            "Update path cannot be a link.");
}
} // namespace
std::array<unsigned, 3> parseVersion(std::string_view value) {
    std::array<unsigned, 3> parts{};
    for (size_t i = 0; i < parts.size(); ++i) {
        auto dot = value.find('.');
        require((dot == value.npos) == (i == 2), "Expected a three-part Windows version.");
        auto field = value.substr(0, dot);
        require(!field.empty() && field.size() < 6 && (field.size() == 1 || field.front() != '0'),
                "Invalid Windows version.");
        auto last = field.data() + field.size();
        auto result = std::from_chars(field.data(), last, parts[i]);
        require(result.ec == std::errc{} && result.ptr == last && parts[i] <= 65535,
                "Invalid Windows release number.");
        if (dot != value.npos)
            value.remove_prefix(dot + 1);
    }
    return parts;
}
Release verifyManifest(std::string_view envelope) {
    auto wrapper = detail::ParseObject(envelope, maxFeed);
    auto bytes = decode(winrt::to_string(wrapper.GetNamedString(L"manifest")));
    auto signature = decode(winrt::to_string(wrapper.GetNamedString(L"signature")));
    std::string_view message(reinterpret_cast<char const *>(bytes.data()), bytes.size());
    auto hash = digest(message);
    auto blob = decode(publicKey);
    Algorithm alg(BCRYPT_ECDSA_P256_ALGORITHM);
    Key key;
    require(BCryptImportKeyPair(alg.h, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key.h, blob.data(),
                                static_cast<ULONG>(blob.size()), 0) >= 0,
            "Graft update verification key is invalid.");
    require(signature.size() == 64 &&
                BCryptVerifySignature(key.h, nullptr, hash.data(), 32, signature.data(), 64, 0) >= 0,
            "Graft update signature rejected.");
    auto manifest = detail::ParseObject(message, maxFeed);
    auto tag = winrt::to_string(manifest.GetNamedString(L"version"));
    parseVersion(tag);
    auto size = manifest.GetNamedNumber(L"size");
    auto sha = winrt::to_string(manifest.GetNamedString(L"sha256"));
    require(manifest.GetNamedString(L"product") == L"Graft-Windows-x64" && size > 0 && size <= maxArchive &&
                static_cast<size_t>(size) == size && sha.size() == 64 &&
                sha.find_first_not_of("0123456789abcdef") == sha.npos,
            "Invalid Windows release metadata.");
    return {tag, static_cast<size_t>(size), sha};
}
void verifyArchive(Release const &release, std::string_view bytes) {
    require(bytes.size() == release.size, "The update package is incomplete.");
    std::string hash;
    constexpr char hex[] = "0123456789abcdef";
    for (auto byte : digest(bytes)) {
        hash += hex[byte >> 4];
        hash += hex[byte & 15];
    }
    require(hash == release.hash, "Graft update checksum rejected.");
}
fs::path folder() {
    wchar_t path[32768]{};
    auto count = GetModuleFileNameW(nullptr, path, 32768);
    require(count && count < 32768, "Missing Windows application path.");
    return fs::path(path).parent_path();
}
fs::path cache() {
    return State::defaultDirectory() / L"Updates";
}
// The mapped updater cannot be deleted until its process exits. Only a
// successful transaction renames the old helper to this cleanup name.
void cleanupRetired() {
    try {
        for (auto const &entry : fs::directory_iterator(folder())) {
            auto name = entry.path().filename().wstring();
            if (!name.starts_with(L".graft-update-") || name.size() != 50 ||
                name.find_first_not_of(L"0123456789ABCDEF-", 14) != name.npos)
                continue;
            noLinks(entry.path());
            auto old = entry.path() / L"retired.exe";
            if (fs::is_regular_file(old)) {
                noLinks(old);
                fs::remove(old);
                fs::remove(entry.path());
            }
        }
    } catch (...) {
    }
}
std::string check(bool download) {
    cleanupRetired();
    auto envelope = fetch(std::wstring(base) + L"latest/download/" + feedName, maxFeed);
    auto release = verifyManifest(envelope);
    if (parseVersion(release.tag) <= parseVersion(version))
        return {};
    if (download) {
        require(fs::is_regular_file(folder() / L"GraftUpdater.exe"), "Keep GraftUpdater.exe next to Graft.exe.");
        auto archive =
            fetch(std::wstring(base) + L"download/v" + winrt::to_hstring(release.tag).c_str() + L"/" + zipName,
                  release.size);
        verifyArchive(release, archive);
        detail::AtomicWrite(cache() / zipName, archive);
        detail::AtomicWrite(cache() / feedName, envelope);
    }
    return release.tag;
}
void onExit(bool restart) {
    launch(folder() / L"GraftUpdater.exe",
           L"--apply " + std::to_wstring(GetCurrentProcessId()) + (restart ? L" --restart" : L""), false);
}
void install(fs::path const &root, fs::path const &staging, std::string_view current) {
    auto release = verifyManifest(detail::ReadBoundedFile(staging / feedName, maxFeed));
    require(parseVersion(release.tag) > parseVersion(current), "Refusing a duplicate or older release.");
    auto zip = staging / zipName;
    noLinks(zip);
    winrt::handle locked(CreateFileW(zip.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL, nullptr));
    require(locked.get() != INVALID_HANDLE_VALUE && locked.get() != nullptr,
            "Unable to lock the downloaded package.");
    verifyArchive(release, detail::ReadBoundedFile(zip, maxArchive));
    wchar_t system[MAX_PATH]{};
    require(GetSystemDirectoryW(system, MAX_PATH) > 0, "Windows system folder missing.");
    auto work = root / (L".graft-update-" + detail::NewToken());
    require(fs::create_directory(work), "Could not prepare an update folder.");
    auto source = work / L"Graft-Windows-x64", backup = work / L"previous";
    struct Clean {
        fs::path path;
        bool keep{};
        ~Clean() {
            if (!keep) {
                std::error_code ec;
                fs::remove_all(path, ec);
            }
        }
    } cleanup{work};
    launch(fs::path(system) / L"tar.exe", L"-xf \"" + zip.wstring() + L"\" -C \"" + work.wstring() + L"\"", true);
    noLinks(source);
    for (auto name : {L"Graft.exe", L"GraftNativeHost.exe", L"GraftIntegrationCli.exe", L"GraftUpdater.exe",
                      L"Microsoft.WindowsAppRuntime.Bootstrap.dll", L"resources/graft-spotify-bridge.js",
                      L"resources/graft-256.png", L"resources/graft.ico"})
        require(fs::is_regular_file(source / name), "Incomplete Graft release. No files were replaced.");
    std::vector<fs::path> files;
    for (auto const &entry : fs::recursive_directory_iterator(source)) {
        noLinks(entry.path());
        if (!entry.is_regular_file())
            continue;
        auto file = entry.path().lexically_relative(source);
        for (auto path = file; !path.empty(); path = path.parent_path())
            noLinks(root / path);
        require(!fs::exists(root / file) || fs::is_regular_file(root / file), "An update target is not a file.");
        files.push_back(file);
    }
    // The app executable is the last commit. Preserve unrelated portable files.
    auto last = std::find(files.begin(), files.end(), fs::path(L"Graft.exe"));
    require(last != files.end(), "Missing Graft executable.");
    std::iter_swap(last, files.end() - 1);
    std::vector<fs::path> replaced, added;
    replaced.reserve(files.size());
    added.reserve(files.size());
    try {
        for (auto const &file : files) {
            auto target = root / file;
            fs::create_directories(target.parent_path());
            if (fs::exists(target)) {
                fs::create_directories((backup / file).parent_path());
                fs::rename(target, backup / file);
                replaced.push_back(file);
            }
            fs::rename(source / file, target);
            added.push_back(file);
        }
    } catch (...) {
        std::error_code error;
        for (auto const &file : added) {
            fs::remove(root / file, error);
            if (error)
                cleanup.keep = true;
        }
        for (auto const &file : replaced) {
            fs::rename(backup / file, root / file, error);
            if (error)
                cleanup.keep = true;
        }
        if (cleanup.keep)
            throw std::runtime_error(
                "Update rollback incomplete. The previous files were retained in the .graft-update folder.");
        throw std::runtime_error("Update could not replace files. Close active browser bridges and retry.");
    }
    locked.close();
    std::error_code error;
    fs::rename(backup / L"GraftUpdater.exe", work / L"retired.exe", error);
    fs::remove(zip, error);
    fs::remove(staging / feedName, error);
}
} // namespace graft::updates
