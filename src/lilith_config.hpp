// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lilith_json.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lilith {

inline constexpr int kConfigSchemaVersion = 1;

enum class ConfigFieldType {
    kInt,
    kBool,
    kEnum,
    kPath,
    kString,
};

struct ConfigFieldDesc {
    const char* key;
    ConfigFieldType type;
    const char* default_value;
    std::int64_t min_int;
    std::int64_t max_int;
    const char* allowed_values;  // comma-separated for enums, or nullptr
    const char* validator_rule;
};

// LC-6: Single ordered table holding every launcher config key, type, default,
// clamp bounds, and validator rule.
const std::vector<ConfigFieldDesc>& GetConfigSchemaTable();

struct LauncherConfig {
    int schema_version = kConfigSchemaVersion;
    bool setup_complete = false;
    std::string engine = "blackwall";
    std::string compat_renderer = "auto";
    std::string compat_exe_path;
    std::string runner_path;
    std::string package_dir;
    std::string cache_root;
    std::string data_root;
    std::string save_root;
    std::string gpu_backend = "d3d12";
    int frame_cap = -1;
    int pipeline_workers = 0;
    bool safe_mode = false;
    bool auto_safe_mode_retry = true;
    bool dred_enabled = false;
    int dred_countdown = 0;
    std::string last_warmup_env_hash;
    std::string last_warmup_utc;

    // Compatibility engine: Display & HDR
    std::string compat_resolution = "auto";
    std::string compat_display_mode = "auto";
    std::string compat_vsync = "auto";
    std::string compat_hdr = "off";
    int compat_hdr_paper_white = 0;   // 0 = runtime default (150 nits), else 80..500
    int compat_hdr_peak_nits = 0;     // 0 = auto, else 200..4000
    bool compat_ultrawide = false;

    // Compatibility engine: Upscaling & Frame Generation
    std::string compat_upscaler = "off";
    std::string compat_upscaler_mode = "auto";
    std::string compat_sharpening = "auto";
    std::string compat_sharpener = "rcas";
    std::string compat_frame_generation = "off";
    std::string compat_frame_generator = "auto";
    std::string compat_reflex = "auto";
    std::string compat_ray_reconstruction = "off";
    bool compat_max_rt = false;

    // Compatibility engine: Quality & World
    std::string compat_texture_detail = "full";
    bool compat_aniso_16 = false;
    bool compat_full_reflections = false;
    std::string compat_draw_scale = "auto";
    std::string compat_crowd_density = "auto";
    std::string compat_traffic_density = "auto";
    std::string compat_depth_of_field = "auto";
    std::string compat_vignette = "auto";
    std::string compat_heat_haze = "auto";
    std::string compat_yellow_filter = "auto";
    std::string compat_rain_fix = "auto";
    bool compat_first_person = false;

    // Compatibility engine: Performance, Audio & Controller
    std::string compat_async_compute = "auto";
    bool compat_large_pages = false;
    int compat_cache_max_gb = 0;      // 0 = unlimited, else 1..200
    std::string compat_audio_headphones = "auto";
    std::string compat_ds_haptics = "auto";
    std::string compat_ds_triggers = "auto";
    std::string compat_ds_touchpad = "auto";

    // LC-1: Unknown keys preserved in memory and round-tripped on save.
    std::vector<std::pair<std::string, json::Value>> unknown_fields;
};

struct ConfigLoadResult {
    bool ok = false;
    bool modified_on_load = false;
    bool migrated = false;
    LauncherConfig config;
    std::vector<std::string> warnings;
    std::string error;
};

struct ConfigValidationOptions {
    bool require_runner_path = false;
    bool require_package_dir = false;
    std::filesystem::path launcher_exe_path;
};

// Returns true if `package_dir` exists, is a directory, and contains
// MicrosoftGame.Config (case-insensitive check).
bool ValidatePackageDirectory(const std::filesystem::path& package_dir, std::string& error_out);

// Checks whether `dir` is absolute, exists as a directory (or can be created if
// create_if_missing is true), and is writable.
bool IsDirectoryWritable(const std::filesystem::path& dir, bool create_if_missing, std::string& error_out);

// LC-1, LC-2, LC-3, LC-7: Parses, migrates, and clamps a config JSON string.
ConfigLoadResult LoadConfigFromString(std::string_view json_text);

// Serializes `cfg` (including unknown_fields) to JSON.
std::string SerializeConfig(const LauncherConfig& cfg);

// LC-4: Validates `cfg` before saving. Returns human-readable errors and writes nothing on failure.
bool ValidateConfigForSave(
    const LauncherConfig& cfg,
    const ConfigValidationOptions& opts,
    std::vector<std::string>& errors_out);

// LC-5: Atomic file write (same-dir temp file, flush/sync, bounded-retry replace).
bool AtomicWriteFile(
    const std::filesystem::path& dest,
    std::string_view content,
    std::string& error_out,
    int max_retries = 5);

// Loads config from disk; if missing, returns defaults without writing.
// LC-3: Rewrites the file ONLY if `modified_on_load` is true (clamp/migration).
ConfigLoadResult LoadConfigFromFile(
    const std::filesystem::path& path,
    const ConfigValidationOptions& opts = {});

// Validates (LC-4) and atomically writes (LC-5) `cfg` to `path`.
bool SaveConfigToFile(
    const std::filesystem::path& path,
    const LauncherConfig& cfg,
    const ConfigValidationOptions& opts,
    std::vector<std::string>& errors_out);

// Returns default launcher data directory (e.g. %LOCALAPPDATA%/Blackwall/Lilith on Windows).
std::filesystem::path DefaultLauncherDataDir();
std::filesystem::path DefaultConfigPath();
std::filesystem::path LocationPointerPath();
// Resolves startup config path: portable (<launcher_dir>/lilith_config.json) ->
// location.json custom folder -> DefaultConfigPath().
std::filesystem::path ResolveStartupConfigPath(
    const std::filesystem::path& launcher_exe_path,
    bool& is_portable_out);
bool SaveLocationPointer(const std::filesystem::path& config_dir, std::string& error_out);
void ClearLocationPointer();
// Returns isolated per-engine profile directory under data_root (saves, shader cache, logs).
std::filesystem::path EngineProfileDir(const std::filesystem::path& data_root, std::string_view engine);

}  // namespace lilith
