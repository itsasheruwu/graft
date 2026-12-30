#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <string_view>

namespace graft::updates {
namespace fs = std::filesystem;
inline constexpr char version[] = GRAFT_VERSION;
inline constexpr size_t maxFeed = 16384, maxArchive = 32 * 1024 * 1024;
struct Release {
    std::string tag;
    size_t size;
    std::string hash;
};
std::array<unsigned, 3> parseVersion(std::string_view value);
Release verifyManifest(std::string_view envelope);
void verifyArchive(Release const &release, std::string_view bytes);
fs::path folder();
fs::path cache();
std::string check(bool download);
void onExit(bool restart);
void install(fs::path const &root, fs::path const &staging, std::string_view current);
} // namespace graft::updates
