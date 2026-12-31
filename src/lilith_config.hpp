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
    std::string engine = "compatibility";
    std::string launcher_language = "auto";
    std::string update_channel = "stable";
    std::string active_profile = "Default";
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
    // Shader warm-up helper controls (#7).
    int shader_thread_cap = 0;            // 0 = all CPUs
    bool shader_quiet_background = true;  // idle priority with EcoQoS
    bool safe_mode = false;
    bool auto_safe_mode_retry = true;
    bool dred_enabled = false;
    int dred_countdown = 0;
    std::string last_warmup_env_hash;
    std::string last_warmup_utc;

    // Compatibility engine: Console, Display, Startup & HDR
    std::string compat_console = "series-x";
    std::string compat_resolution = "auto";
    std::string compat_display = "auto";  // auto or monitor number 1..16 (BWCOMPAT_DISPLAY)
    std::string compat_display_mode = "auto";
    std::string compat_vsync = "auto";
    std::string compat_allow_tearing = "auto";
    std::string compat_hdr = "off";
    int compat_hdr_paper_white = 0;   // 0 = runtime default (150 nits), else 80..500
    int compat_hdr_peak_nits = 0;     // 0 = auto, else 400..4000
    int compat_hdr_black_level = -1;  // -1 = default (50), else 0..100
    int compat_hdr_brightness = -1;   // -1 = default (50), else 0..100
    int compat_gamma = -1;            // -1 = default (15), else 0..30
    std::string compat_smooth_frame_pacing = "auto";
    std::string compat_perf_alerts = "auto";  // auto, always, off
    std::string compat_panel_scale = "auto";  // auto, 75%, 100%, 125%, 150%, 200%
    std::string compat_panel_opacity = "auto"; // auto, 30%, 50%, 65%, 80%, 90%, 100%
    std::string compat_panel_corner = "auto"; // auto, top-left, top-right, bottom-left, bottom-right
    std::string compat_overlay_theme = "blackwall"; // blackwall, sunset, ember, obsidian, paper, zinc, chalk, ink
    std::string compat_hud_placement = "centered";   // centered or screen edges
    std::string compat_f10_style = "bwcompat";      // bwcompat or game
    bool compat_ultrawide = false;
    bool compat_hide_pipeline_banner = false;
    bool compat_perf_overlay = false;
    std::string compat_game_language = "auto";

    // Compatibility engine: Upscaling & Frame Generation
    std::string compat_upscaler = "off";
    std::string compat_upscaler_mode = "auto";
    std::string compat_rr_mode = "auto";
    std::string compat_dlss_preset = "default";
    std::string compat_rr_preset = "default";
    std::string compat_dlss_int8 = "off";
    std::string compat_dlss_int8_fg_engine = "dlss";
    std::string compat_sharpening = "auto";
    std::string compat_sharpener = "rcas";
    std::string compat_frame_generation = "off";
    std::string compat_frame_generator = "auto";
    std::string compat_reflex = "auto";
    bool compat_frame_warp = false;
    std::string compat_frame_warp_reach = "1.9";
    std::string compat_ray_reconstruction = "off";
    bool compat_max_rt = false;
    std::string compat_neural_rendering = "off";
    std::string compat_nr_scale = "70%";  // 25%..100% in 5% steps
    std::string compat_nr_style = "standard"; // standard, natural, cinematic, 3
    std::string compat_nr_preset = "0";       // 0..3
    std::string compat_nr_intensity = "100%";
    std::string compat_nr_structure = "100%";
    std::string compat_nr_tone = "0%";
    std::string compat_nr_skin = "auto";
    std::string compat_exposure = "0.0";

    // Compatibility engine: Quality, World & GPU Fixes
    std::string compat_texture_detail = "full";
    bool compat_aniso_16 = false;
    bool compat_full_reflections = false;
    std::string compat_draw_scale = "auto";
    std::string compat_crowd_density = "auto";
    std::string compat_traffic_density = "auto";
    std::string compat_depth_of_field = "auto";
    std::string compat_vignette = "auto";
    std::string compat_aim_vignette = "auto";
    std::string compat_dark_edges = "auto";
    std::string compat_heat_haze = "auto";
    std::string compat_yellow_filter = "auto";
    std::string compat_rain_fix = "auto";
    std::string compat_weather_fix = "auto";
    bool compat_shadow_fix = false;
    bool compat_amd_foliage_fix = false;
    bool compat_steady_light = false;
    bool compat_first_person = false;
    int compat_first_person_fov = 0;  // 0 = game default, else 70..120
    std::string compat_scaling_mode = "auto";
    std::string compat_taa = "auto";
    std::string compat_allow_taa_off = "auto";
    std::string compat_motion_blur = "auto";
    std::string compat_motion_blur_limit = "auto";
    std::string compat_motion_blur_scale = "auto";
    int compat_sync_interval = 0;     // 0 = default, else 1..4
    std::string compat_tree_tessellation = "auto";

    // Compatibility engine: Memory, Performance, Audio, Controller & Mods
    std::string compat_async_compute = "auto";
    bool compat_large_pages = false;
    std::string compat_gpu_upload = "auto"; // auto, off (ReBAR / GPU upload heaps)
    int compat_subrender_workers = 0;    // 0 = auto, else 5..8
    std::string compat_lazy_pipelines = "auto";
    std::string compat_prepare_mode = "full"; // full, balanced, fast
    std::string compat_dred = "off";     // off, 1, hw
    std::string compat_mip_bias = "";    // empty = auto, else e.g. -0.5
    bool compat_no_mods = false;
    int compat_cache_max_gb = 0;         // 0 = unlimited, else 1..200
    int compat_stream_budget_mb = 0;     // 0 = auto, else 512..65536
    int compat_card_budget_mb = 0;       // 0 = auto, else 512..65536
    int compat_kept_mips_mb = 0;         // 0 = auto, else 64..16384
    int compat_dstorage_cache_gb = 0;    // 0 = auto, else 1..200
    std::string compat_audio_headphones = "auto";
    int compat_audio_buffer_ms = 0;      // 0 = auto, else 10..200
    std::string compat_audio_mmcss = "auto";
    std::string compat_mnk = "auto";
    std::string compat_bindings_path;
    std::string compat_ds_haptics = "auto";
    std::string compat_ds_triggers = "auto";
    std::string compat_ds_trigger_strength = "auto"; // auto, strong, medium, weak, off
    std::string compat_ds_trigger_rumble = "auto";
    std::string compat_ds_sdl = "auto";
    std::string compat_ds_touchpad = "auto";
    std::string compat_ds_speaker = "auto";
    std::string compat_ds_bt_speaker = "auto";
    std::string compat_ds_police_radio = "auto";
    int compat_ds_speaker_gain_db = 0;   // -12..12
    std::string compat_ds_lightbar = "auto";
    std::string compat_ds_ps5_feel = "auto";
    std::string compat_xbox_led = "auto";
    std::string compat_achievements = "auto";
    std::string compat_achievement_toasts = "auto";
    std::string compat_mods_dir;
    std::string compat_fsr_path;
    std::string compat_xess_path;
    std::string compat_dlss_path;
    std::string compat_mfg_unlocker;
    std::string compat_shader_replace;
    std::string compat_custom_env;
    std::string compat_ui_scale = "auto"; // auto, 85%, 100%, 115%, 125%, 140%
    bool compat_auto_minimize = false;
    bool compat_remember_window = true;
    bool show_playtime = true;
    std::vector<std::pair<std::string, std::string>> compat_engine_overrides;
    std::string preflight_dismissed;  // comma-separated dismissed pre-flight checklist ids
    bool offline_mode = false;        // skip all optional network checks/downloads
    std::string mod_sources;          // user-added marketplace source URLs, one per line
    bool mod_update_check_startup = true;  // check mod updates at launcher startup

    // LC-1: Unknown keys preserved in memory and round-tripped on save.
    std::vector<std::pair<std::string, json::Value>> unknown_fields;
};

// Parses a WxH resolution with even width/height in 640..7680 x 360..4320.
// Returns false for "auto" and for invalid values without changing outputs.
bool ParseCompatResolution(std::string_view value, int& width, int& height);
// True for "auto" or a valid WxH custom/preset resolution.
bool IsAllowedCompatResolution(std::string_view value);

// Applies a named Compatibility preset ("default", "max-fps", "performance", "balanced",
// "quality", "max-quality", "portwatch", "series-s", "series-x", "ps5-pro", "ps5-pro-rt").
void ApplyCompatibilityPreset(LauncherConfig& cfg, std::string_view preset_id);
// Returns matching preset id or "custom".
std::string DetectCompatibilityPreset(const LauncherConfig& cfg);
// Estimates VRAM consumption (GiB) for the Compatibility configuration.
double EstimateCompatVramGib(const LauncherConfig& cfg);
// Counts how many Compatibility settings differ from default.
int CountNonDefaultCompatSettings(const LauncherConfig& cfg);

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


// ---------------------------------------------------------------------------
// Settings row metadata (#4): Live / Restart badges, per-row reset defaults
// ---------------------------------------------------------------------------

struct SettingRowMeta {
    const char* id;         // ImGui widget id used by the Settings row
    bool restart;           // true = takes effect only after restarting the game
    int reset_to;           // default value: index for combo/seg, int/bool value otherwise
};

// Returns row metadata for a Settings row id, or nullptr when the id has none.
const SettingRowMeta* FindSettingRowMeta(const char* id);

// True for upscaler modes whose labels read "better" but cost more GPU/VRAM
// than Performance (Quality, Ultra Quality, Native).
bool IsUpscalerModeHighCost(std::string_view mode);

// ---------------------------------------------------------------------------
// Hardware-matched preset (#4)
// ---------------------------------------------------------------------------

struct HardwareInfo {
    int cpu_threads = 0;               // logical processors
    unsigned long long ram_bytes = 0;   // physical RAM
    unsigned long long vram_bytes = 0;  // dedicated VRAM (from doctor report when known)
    unsigned int gpu_vendor_id = 0;     // PCI vendor id (0x10DE NVIDIA, 0x1002 AMD, 0x8086 Intel)
    unsigned int os_build = 0;          // Windows build number
};

// Probes CPU threads, RAM and Windows build on this PC. GPU fields stay 0.
HardwareInfo ProbeHardwareInfo();

// Picks the compatibility preset id that matches the detected hardware.
// Keeps the console baseline (series-x) and prefers the vendor upscaler.
std::string RecommendPresetForHardware(const HardwareInfo& hw);

// Applies the hardware-matched preset to cfg (console left at series-x).
void ApplyHardwareMatchedPreset(LauncherConfig& cfg, const HardwareInfo& hw);

}  // namespace lilith
