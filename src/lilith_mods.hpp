// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lilith {

// MOD-1..MOD-6: Mods tab installer, plugin host detection and verified
// tool updates. Everything here is local-first; the only network use is
// the optional SHA-256 verified tool update and it is skipped offline.

struct ModInstallOutcome {
    bool ok = false;
    std::vector<std::string> installed;  // relative paths written into the mods folder
    std::vector<std::string> skipped;    // entries refused by policy
    std::string error;
};

struct ArchivePlan {
    std::vector<std::string> unpack;   // relative entries safe to extract
    std::vector<std::string> skipped;  // entries refused by extension
    std::string error;                 // non-empty rejects the whole archive
};

// Entry policy: scripts, executables and nested archives are never installed.
bool IsRejectedModEntryName(std::string_view name);
bool IsAllowedModFileExtension(std::string_view name);
bool IsSafeArchiveEntryPath(std::string_view name);

// Parses the zip central directory without inflating anything.
std::vector<std::string> ListZipEntryNames(const std::filesystem::path& zip_path, std::string& error_out);

// Decides which entries of an archive may be extracted. Any traversal path
// or archive-in-archive rejects the whole archive.
ArchivePlan PlanModArchive(const std::vector<std::string>& entry_names);

// Installs a single .dll/.asi (copied) or a .zip (validated, extracted with
// the system tar.exe into a temp folder, then only allowlisted files copied).
ModInstallOutcome InstallModFile(const std::filesystem::path& src_file, const std::filesystem::path& mods_dir);

// Plugin host / sibling .asi detection for the Mods tab status strip.
struct ModHostStatus {
    bool asi_loader_present = false;
    std::string asi_loader_name;
    std::vector<std::string> asi_mods;
    std::vector<std::string> host_dlls;
};
ModHostStatus DetectModHosts(const std::filesystem::path& mods_dir);

// SHA-256 of a file on disk (lowercase hex); empty and ok=false on failure.
std::string ComputeFileSha256Hex(const std::filesystem::path& path, bool& ok);

// Verified tool update manifest: mods/tools.json
// {"tools":[{"id":"...","name":"...","url":"https://...","sha256":"<64 hex>"}]}
struct ToolManifestEntry {
    std::string id;
    std::string name;
    std::string url;
    std::string sha256;
};
std::vector<ToolManifestEntry> LoadToolManifest(const std::filesystem::path& manifest_path, std::string& error_out);

enum class ToolUpdateState {
    kUpToDate,
    kUpdateAvailable,
    kOffline,
    kInvalidManifest,
    kError,
};

struct ToolUpdateResult {
    ToolUpdateState state = ToolUpdateState::kError;
    std::string detail;
};
// Compares the installed file hash with the manifest hash. Offline mode
// never touches the network and reports kOffline when an update is due.
ToolUpdateResult CheckToolUpdate(const ToolManifestEntry& entry, const std::filesystem::path& target_file, bool offline);

// Downloads the manifest URL into memory, verifies SHA-256 against the
// manifest and writes it to target_file only when the hash matches.
bool DownloadVerifiedToolUpdate(const ToolManifestEntry& entry, const std::filesystem::path& target_file, std::string& error_out);

// --- Mod manager upgrades (#8) ---------------------------------------------
//
// Manifest: a folder mod carries `lilith-mod.json`; a file mod uses the
// sidecar `<mods_dir>/<file_name>.mod.json`. Fields: name, version, author,
// description, source (https update JSON), readme, preview, conflicts[].

struct ModManifest {
    bool has_manifest = false;
    std::string name;
    std::string version;
    std::string author;
    std::string description;
    std::string source_url;
    std::string readme;
    std::string preview;
    std::vector<std::string> conflicts;
    std::filesystem::path manifest_path;
};

bool IsSafeModRelativePath(std::string_view rel);
ModManifest LoadModManifest(const std::filesystem::path& mod_path,
                            bool is_dir,
                            const std::filesystem::path& mods_dir,
                            std::string& error_out);
bool LoadModReadme(const ModManifest& manifest,
                   const std::filesystem::path& mod_path,
                   bool is_dir,
                   const std::filesystem::path& mods_dir,
                   std::string& text_out,
                   std::filesystem::path& resolved_out);
bool ResolveModPreviewPath(const ModManifest& manifest,
                           const std::filesystem::path& mod_path,
                           bool is_dir,
                           const std::filesystem::path& mods_dir,
                           std::filesystem::path& out_path);

// Packs: mods/packs.json {"packs":[{"id","name","mods":["a.dll","b.dll"]}]}
struct ModPack {
    std::string id;
    std::string name;
    std::vector<std::string> mods;
};
std::vector<ModPack> LoadModPacks(const std::filesystem::path& path, std::string& error_out);
bool ApplyModPack(const ModPack& pack,
                  const std::filesystem::path& mods_dir,
                  bool enable,
                  std::vector<std::string>& changed_out,
                  std::string& error_out);

// load-order.txt maintenance (runtime order file in the mods folder).
std::vector<std::string> LoadLoadOrder(const std::filesystem::path& mods_dir);
bool SyncLoadOrderWithMods(const std::filesystem::path& mods_dir, std::string& error_out);
int LoadOrderIndex(const std::filesystem::path& mods_dir, std::string_view file_name);

struct ModConflict {
    std::string a;
    std::string b;
    std::string reason;
};
std::vector<ModConflict> DetectModConflicts(const std::filesystem::path& mods_dir);

enum class ModUpdateState {
    kNotConfigured,
    kUpToDate,
    kUpdateAvailable,
    kSkippedOffline,
    kError,
};

struct ModUpdateInfo {
    std::string version;
    std::string download_url;
    std::string sha256;
    std::string notes;
};

struct ModUpdateCheck {
    ModUpdateState state = ModUpdateState::kNotConfigured;
    std::string detail;
    ModUpdateInfo info;
};

int CompareModVersions(std::string_view a, std::string_view b);
bool ParseModUpdateJson(std::string_view text, ModUpdateInfo& out, std::string& error_out);
// Opt-in update check against the manifest source URL. Never touches the
// network when offline or when allow_network is false.
ModUpdateCheck CheckModUpdate(const ModManifest& manifest, bool offline, bool allow_network);
// Downloads the update, verifies its SHA-256, moves the installed mod into
// mods/disabled/ and installs the new file; restores on failure.
bool StageModUpdate(const ModManifest& manifest,
                    const std::filesystem::path& mod_path,
                    bool is_dir,
                    const std::filesystem::path& mods_dir,
                    const ModUpdateInfo& info,
                    std::string& error_out);

struct ModTidyItem {
    std::filesystem::path path;
    std::uint64_t bytes = 0;
    std::string reason;
};

struct ModTidyPlan {
    std::vector<ModTidyItem> items;
    std::uint64_t total_bytes = 0;
};

ModTidyPlan PlanModTidy(const std::filesystem::path& mods_dir);
bool MoveModTidy(const ModTidyPlan& plan,
                 const std::filesystem::path& mods_dir,
                 const std::filesystem::path& backup_root,
                 std::filesystem::path& moved_to_out,
                 std::uint64_t& bytes_out,
                 std::string& error_out);

}  // namespace lilith
