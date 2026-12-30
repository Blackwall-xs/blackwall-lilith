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

}  // namespace lilith
