// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "lilith_mods.hpp"

namespace lilith {

// Recommended mods, the built-in mod marketplace and user-added mod sources
// for Blackwall Compatibility. Network use is HTTPS only and skipped when
// offline mode is on.

inline constexpr const char* kGta6ModsFrBase = "https://gta6-mods.fr";
inline constexpr const char* kGta6ModdingBase = "https://gta6modding.net";
inline constexpr const char* kTrueKeysRepo = "FiveNine/truekeys";
inline constexpr const char* kNativeControlsPage =
    "https://gta6modding.net/en/mods/native-controls-clavier-et-souris-bien-integres";

// --- Sources -----------------------------------------------------------------

struct MarketSource {
    std::string id;
    std::string name;
    std::string url;
    bool builtin = false;
};

// User-added source URLs: one per line (spaces, semicolons and commas also
// split). Only https:// URLs are accepted; duplicates are dropped.
std::vector<MarketSource> ParseUserSources(std::string_view text, std::string& error_out);
std::string JoinUserSources(const std::vector<MarketSource>& sources);
std::vector<MarketSource> BuiltinMarketSources();

// --- Mod entries -------------------------------------------------------------

struct MarketMod {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string summary;
    std::string page_url;
    std::string download_url;     // empty when the site needs a browser login
    std::string sha256;           // 64 lowercase hex when the source gives one
    std::string file_name;
    std::uint64_t size_bytes = 0;
    std::string source_id;
    std::string source_name;
    bool needs_browser = false;   // true when install needs a manual download
    bool recommended = false;
};

// JSON catalog: {"schema":"lilith.mod-index/1","name":"...",
//   "mods":[{"id","name","version","author","summary","page_url",
//            "download_url","sha256","file_name"}]}
bool ParseMarketIndex(std::string_view json_text,
                      const MarketSource& source,
                      std::vector<MarketMod>& out,
                      std::string& error_out);

// gta6-mods.fr archive listing HTML. `page` is 1-based (0 = unknown).
std::vector<MarketMod> ParseGta6ModsFrListing(std::string_view html, const MarketSource& source, int page);
// sixmods/v1/mod/<id> JSON (public metadata, no download link).
bool ParseGta6ModsFrModJson(std::string_view json_text, MarketMod& inout, std::string& error_out);
// gta6modding.net /en/mods listing HTML.
std::vector<MarketMod> ParseGta6ModdingListing(std::string_view html, const MarketSource& source, int page);
// gta6modding.net mod page: version, SHA-256 checksum, file name and whether
// the download needs a signed-in browser session.
bool ParseGta6ModdingModPage(std::string_view html, MarketMod& inout, std::string& error_out);

// --- GitHub releases ---------------------------------------------------------

struct GitHubAsset {
    std::string name;
    std::string url;
    std::string sha256;
    std::uint64_t size = 0;
};

struct GitHubRelease {
    std::string tag;
    std::string version;
    std::vector<GitHubAsset> assets;
};

bool ParseGitHubLatestRelease(std::string_view json_text, GitHubRelease& out, std::string& error_out);
const GitHubAsset* PickWindowsZipAsset(const GitHubRelease& rel);
// "https://github.com/owner/repo..." -> "owner/repo", else empty.
std::string ParseGitHubRepoFromUrl(std::string_view url);

// --- Recommended mods (compatibility mode) ----------------------------------

struct RecommendedMod {
    std::string id;            // "truekeys" | "native-controls"
    std::string name;
    std::string description;
    std::string source_label;
    std::string page_url;
    std::string manual_note;   // shown when the site needs a browser login
};

std::vector<RecommendedMod> RecommendedCompatibilityMods();
const RecommendedMod* FindRecommendedMod(std::string_view id);
// Maps a mod file/folder name (e.g. "truekeys.dll", "NativeControls.dll") to
// the recommended mod id, or empty when it is not a recommended mod.
std::string RecommendedIdForModName(std::string_view name);

// Newest release the launcher can see for a recommended mod.
struct RecommendedLatest {
    std::string id;
    std::string version;
    std::string file_name;
    std::string download_url;
    std::string sha256;
    std::uint64_t size_bytes = 0;
    bool needs_browser = false;
};

// --- Installed state (mods/market-state.json) --------------------------------

struct MarketInstalledRecord {
    std::string version;
    std::string sha256;
    std::string name;
    std::string source;
    std::string page_url;
    std::vector<std::string> files;  // relative paths inside the mods folder
};

using MarketState = std::map<std::string, MarketInstalledRecord>;

MarketState LoadMarketState(const std::filesystem::path& mods_dir);
bool SaveMarketState(const std::filesystem::path& mods_dir, const MarketState& state, std::string& error_out);
// True when at least one recorded file is present (enabled or `.disabled`).
bool IsMarketRecordInstalled(const std::filesystem::path& mods_dir,
                             const MarketInstalledRecord& rec,
                             bool* enabled_out = nullptr);

// --- Installation ------------------------------------------------------------

enum class MarketInstallStatus {
    kOk,
    kNeedsBrowser,  // the site needs a browser login: the UI opens page_url
    kOffline,
    kFailed,
};

struct MarketInstallResult {
    MarketInstallStatus status = MarketInstallStatus::kFailed;
    std::string detail;
    std::vector<std::string> files;
};

// Downloads (when download_url + sha256 are known), verifies SHA-256 and
// installs into mods_dir. Records the version in market-state.json.
MarketInstallResult InstallMarketMod(const MarketMod& mod,
                                     const std::filesystem::path& mods_dir,
                                     bool offline,
                                     MarketState* state_inout = nullptr);

// Installs a mod file the user already downloaded (for example found in the
// downloads folder after opening the mod page). Verifies SHA-256 when known.
MarketInstallResult InstallMarketModFromFile(const MarketMod& mod,
                                             const std::filesystem::path& src_file,
                                             const std::filesystem::path& mods_dir,
                                             MarketState* state_inout = nullptr);

// Recommended mods: downloads the zip (when allowed), verifies SHA-256 and
// installs its .dll/.asi files flat into mods_dir so bwcompat loads them.
MarketInstallResult InstallRecommendedMod(const RecommendedMod& rec,
                                          const RecommendedLatest& latest,
                                          const std::filesystem::path& mods_dir,
                                          bool offline,
                                          MarketState* state_inout = nullptr);
MarketInstallResult InstallRecommendedFromFile(const RecommendedMod& rec,
                                               const RecommendedLatest& latest,
                                               const std::filesystem::path& src_file,
                                               const std::filesystem::path& mods_dir,
                                               MarketState* state_inout = nullptr);

// Extracts every .dll/.asi entry of a zip flat into mods_dir (last folder
// level removed). Used for zips whose files sit inside a top-level folder.
ModInstallOutcome InstallArchiveFlatDlls(const std::filesystem::path& zip_path,
                                         const std::filesystem::path& mods_dir);

// Finds a downloaded file named `file_name` in `dirs`, or the newest file with
// the same extension and a similar name. Empty when nothing matches.
std::filesystem::path FindDownloadedModFile(const std::string& file_name,
                                            const std::vector<std::filesystem::path>& dirs);

// Default folders where browsers save downloads (user Downloads folder).
std::vector<std::filesystem::path> DefaultDownloadDirs();

// One-at-a-time rule: enables the recommended mod `id` and disables the other
// recommended mod(s). Returns false with error_out when a rename fails.
bool EnableRecommendedMod(const std::filesystem::path& mods_dir,
                          std::string_view id,
                          bool enable,
                          std::vector<std::string>& changed_out,
                          std::string& error_out);
bool DisableOtherRecommendedMods(const std::filesystem::path& mods_dir,
                                 std::string_view keep_id,
                                 std::vector<std::string>& changed_out,
                                 std::string& error_out);

// --- Network fetches (Windows; HTTPS only) -----------------------------------

bool HttpGetUrl(const std::string& url,
                const std::vector<std::string>& headers,
                std::size_t max_bytes,
                std::vector<std::uint8_t>& body,
                std::string& error_out);

bool FetchRecommendedLatest(std::string_view id, RecommendedLatest& out, std::string& error_out);
bool FetchMarketSourcePage(const MarketSource& source, int page, std::vector<MarketMod>& out, std::string& error_out);
// Fetches the file name / SHA-256 of a mod before install when the source page
// gives them (gta6-mods.fr, gta6modding.net).
bool EnrichMarketMod(MarketMod& mod, std::string& error_out);

}  // namespace lilith
