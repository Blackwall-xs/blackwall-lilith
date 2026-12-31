// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lilith_config.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lilith {

// --- settings.ini / bindings.ini sync for Blackwall Compatibility ---

// Minimal key/value reader and atomic updater preserving comments, section order,
// and unknown keys.
struct IniEntry {
    std::string section;
    std::string key;
    std::string value;
};

// Reads key=value pairs from an INI file (ignoring comments and empty lines).
std::vector<IniEntry> ReadIniFile(const std::filesystem::path& path);

// Updates or inserts key=value pairs under their specified sections atomically,
// preserving existing comments, formatting, and unrecognized keys.
bool UpdateIniFileAtomic(
    const std::filesystem::path& path,
    const std::vector<IniEntry>& updates,
    std::string& error_out);

// Resolves `<compat_data_dir>/<8-hex-title-id>/settings.ini` using the title's
// MicrosoftGame.config (when `package_dir` is given) or an existing 8-hex folder.
// Falls back to `<compat_data_dir>/settings.ini` when no title folder is known.
std::filesystem::path ResolveCompatSettingsIniPath(
    const std::filesystem::path& compat_data_dir,
    const std::filesystem::path& package_dir = {});

// Writes all supported Blackwall Compatibility settings from `cfg` into the
// resolved title `settings.ini` (`[picture]` and `[untested]` sections) so the
// in-game F10 menu stays unlocked instead of being fixed by env vars.
bool SyncCompatSettingsIni(
    const std::filesystem::path& compat_data_dir,
    const LauncherConfig& cfg,
    std::string& error_out,
    const std::filesystem::path& package_dir = {});

// Reads editable values from the resolved title `settings.ini` back into `cfg`
// (for example after in-game F10 changes). Returns true if any field changed.
bool PullCompatSettingsIni(
    const std::filesystem::path& compat_data_dir,
    LauncherConfig& cfg,
    const std::filesystem::path& package_dir = {});

// Controls / bindings.ini top-level options (preserves all custom keybinds).
struct CompatBindingsConfig {
    bool enabled = true;
    bool native_aim = true;
    std::string aim_sensitivity = "";      // empty = default (0.0015)
    std::string wheel_sensitivity = "";    // empty = default
    bool invert_y = false;
    bool menu_mouse = true;
    bool wheel_weapon_switch = true;
    std::string prompts = "auto";          // auto, keys, xbox, playstation
    bool native_actions = true;
    bool auto_pad_layout = true;
    bool keyboard_driving = true;
    std::string vehicle_auto_center = "auto";  // auto, off, on
    int gas_rise_ms = 0;                   // 0, 300, 500, 700, 1000, 1500
    std::string sprint_mode = "holda";     // tap, holda, click, hold
    bool aircraft_bumper_yaw = false;
    bool aircraft_tenkeyless = false;
};

CompatBindingsConfig LoadCompatBindings(const std::filesystem::path& bindings_path);
bool SaveCompatBindings(
    const std::filesystem::path& bindings_path,
    const CompatBindingsConfig& b,
    std::string& error_out);

// Returns the curated high-detail engine overrides used by the PS5 Pro profile.
const std::vector<std::pair<std::string, std::string>>& GetProDetailOverrides();
// PS5 Pro RT overrides: ray-traced sun/local shadows, light shadow maps.
const std::vector<std::pair<std::string, std::string>>& GetPs5ProRtOverrides();

// --- Named Settings Profiles ---

std::filesystem::path ProfilesDir(const std::filesystem::path& data_root);
std::vector<std::string> ListNamedProfiles(const std::filesystem::path& data_root);
bool SaveNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view name,
    const LauncherConfig& cfg,
    std::string& error_out);
bool LoadNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view name,
    LauncherConfig& cfg_out,
    std::string& error_out);
bool DeleteNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view name,
    std::string& error_out);
bool RenameNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view old_name,
    std::string_view new_name,
    std::string& error_out);

// --- Real VRAM Fit Model & Breakdown ---

struct VramSegment {
    std::string id;
    std::string label;
    double gb = 0.0;
};

struct VramTrimAction {
    std::string key;
    std::string value;
};

struct VramBreakdown {
    double total_vram_gb = 0.0;
    double budget_gb = 0.0;
    double estimated_gb = 0.0;
    double uncertainty_gb = 0.3;
    std::string verdict;  // "fits", "tight", "over", "unknown"
    std::vector<VramSegment> segments;
    std::vector<VramTrimAction> trim_actions;
    std::vector<std::string> reasons;
};

VramBreakdown EstimateCompatVramBreakdown(
    const LauncherConfig& cfg,
    double total_vram_gb,
    bool is_amd_gpu);

// Applies one trim step from `breakdown.trim_actions` to reduce VRAM below budget.
// Returns true if at least one setting was lowered.
bool ApplyVramTrim(
    LauncherConfig& cfg,
    double total_vram_gb,
    bool is_amd_gpu);

// --- Interactive Mods Manager ---

struct ModEntry {
    std::string name;         // display name without .disabled suffix
    std::string file_name;    // actual filename on disk
    std::filesystem::path full_path;
    bool is_dir = false;
    bool enabled = true;
    std::uint64_t bytes = 0;
};

std::vector<ModEntry> ListCompatMods(const std::filesystem::path& mods_dir);
bool ToggleCompatMod(const ModEntry& mod, bool enable, std::string& error_out);
bool DeleteCompatMod(const ModEntry& mod, std::string& error_out);
bool AreAllModsDisabledByMarker(const std::filesystem::path& mods_dir);
bool SetAllModsDisabledMarker(const std::filesystem::path& mods_dir, bool disabled, std::string& error_out);

// --- Saves Backup Manager ---

struct SaveSlotEntry {
    std::string display_name;
    std::string folder_name;
    std::filesystem::path full_path;
    std::string time_str;
    std::uint64_t bytes = 0;
    bool is_dir = false;
    bool is_story_slot = false;
};

struct SaveOverview {
    std::filesystem::path saves_dir;
    int slot_count = 0;
    std::string latest_slot_name;
    std::string latest_time_str;
    std::vector<SaveSlotEntry> slots;
};

// Resolves `<compat_data_dir>/<8-hex-title-id>/saves` when present,
// otherwise returns `compat_data_dir`.
std::filesystem::path ResolveCompatSavesDir(const std::filesystem::path& compat_data_dir);

// Scans story save slots (e.g. `SARC0015~<hash>`) inside `saves_dir`.
SaveOverview ScanCompatSaveOverview(const std::filesystem::path& saves_dir);

struct SaveBackupEntry {
    std::string id;
    std::string reason;
    std::string created_str;
    std::filesystem::path path;
    std::size_t file_count = 0;
    int slot_count = 0;
    std::uint64_t bytes = 0;
};

std::vector<SaveBackupEntry> ListSaveBackups(const std::filesystem::path& backups_dir);
bool RestoreSaveBackup(
    const std::filesystem::path& backup_dir,
    const std::filesystem::path& saves_dir,
    const std::filesystem::path& backups_dir,
    std::filesystem::path& safety_backup_out,
    std::string& error_out);

// --- Shader Cache Stats & Clear ---

struct CacheStats {
    std::size_t file_count = 0;
    std::uint64_t total_bytes = 0;
};

CacheStats MeasureDirectoryStats(const std::filesystem::path& dir, std::size_t max_files = 200000);
bool ClearDirectoryContents(const std::filesystem::path& dir, std::uint64_t& freed_bytes_out, std::string& error_out);

// --- Playtime Counter ---

std::uint64_t ReadPlaytimeSeconds(const std::filesystem::path& data_root);
void AddPlaytimeSeconds(const std::filesystem::path& data_root, std::uint64_t delta_seconds);
void ResetPlaytimeSeconds(const std::filesystem::path& data_root);

// --- Update Checker ---

struct UpdateCheckResult {
    bool ok = false;
    bool update_available = false;
    std::string current_version;
    std::string latest_version;
    std::string release_url;
    std::string error;
};

UpdateCheckResult CheckGitHubLatestRelease(
    std::string_view repo_slug,
    std::string_view current_version);

// --- Desktop Shortcut (Windows) ---

bool CreateLauncherDesktopShortcut(
    const std::filesystem::path& launcher_exe,
    std::string& message_out);
bool RemoveLauncherDesktopShortcut(std::string& message_out);

}  // namespace lilith
