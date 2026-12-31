// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_config.hpp"
#include "lilith_compat_ini.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace lilith {

namespace {

std::string ToLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool IsAllowedGpuBackend(std::string_view val) {
    return val == "d3d12" || val == "vulkan";
}

bool IsAllowedEngine(std::string_view val) {
    // Blackwall Core is not selectable in Lilith yet; only Compatibility is supported.
    return val == "compatibility";
}

bool IsAllowedUpdateChannel(std::string_view val) {
    return val == "stable" || val == "nightly";
}

bool IsAllowedCompatRenderer(std::string_view val) {
    return val == "auto" || val == "translated" || val == "native";
}

bool IsPathInsideDir(const std::filesystem::path& child, const std::filesystem::path& parent) {
    std::error_code ec;
    const auto canon_child = std::filesystem::weakly_canonical(child, ec);
    if (ec) {
        return false;
    }
    const auto canon_parent = std::filesystem::weakly_canonical(parent, ec);
    if (ec) {
        return false;
    }
    auto it_p = canon_parent.begin();
    auto it_c = canon_child.begin();
    for (; it_p != canon_parent.end(); ++it_p, ++it_c) {
        if (it_c == canon_child.end() || *it_p != *it_c) {
            return false;
        }
    }
    return true;
}

bool PathsEqualCanonical(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code ec1;
    std::error_code ec2;
    const auto ca = std::filesystem::weakly_canonical(a, ec1);
    const auto cb = std::filesystem::weakly_canonical(b, ec2);
    if (!ec1 && !ec2) {
        return ca == cb;
    }
    return a.lexically_normal() == b.lexically_normal();
}

bool IsInAllowedList(std::string_view val, std::string_view allowed_csv) {
    std::size_t start = 0;
    while (start <= allowed_csv.size()) {
        const std::size_t comma = allowed_csv.find(',', start);
        const std::string_view token = (comma == std::string_view::npos)
                                           ? allowed_csv.substr(start)
                                           : allowed_csv.substr(start, comma - start);
        if (val == token) {
            return true;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    return false;
}

const char* const kAllowedLauncherLanguages = "auto,en,ar,de,es,fr,it,ja,ko,pl,pt-BR,pt-PT,ru,tr,vi,zh-CN,zh-TW";
const char* const kAllowedConsoles = "series-x,series-s";
const char* const kAllowedResolutions = "auto,1280x720,1280x800,1920x1080,2560x1440,3440x1440,3840x1200,3840x2160";
const char* const kAllowedDisplayMonitors = "auto,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16";
const char* const kAllowedDisplayModes = "auto,borderless,windowed";
const char* const kAllowedHudPlacements = "centered,screen edges";
const char* const kAllowedF10Styles = "bwcompat,game";
const char* const kAllowedNrStyles = "standard,natural,cinematic,3";
const char* const kAllowedNrPresets = "0,1,2,3";
const char* const kAllowedVsync = "auto,0,1";
const char* const kAllowedHdr = "off,on,renodx";
const char* const kAllowedGameLanguages = "auto,en-US,fr-FR,de-DE,it-IT,es-ES,es-MX,pt-BR,pt-PT,ru-RU,pl-PL,ko-KR,zh-CN,zh-TW";
const char* const kAllowedUpscalers = "off,dlss,fsr,xess";
const char* const kAllowedUpscalerModes = "auto,native,ultra quality,quality,balanced,performance,ultra performance";
const char* const kAllowedDlssPresets = "default,m,l,k,j,e,d,c,b,a";
const char* const kAllowedDlssInt8 = "off,auto-precision,auto-performance,m-int8,m-perf,l-int8,l-perf";
const char* const kAllowedDlssInt8FgEngine = "dlss,xess";
const char* const kAllowedSharpening = "auto,off,0.1,0.2,0.3,0.4,0.5,0.6,0.7,0.8,0.9,1";
const char* const kAllowedSharpener = "rcas,cas";
const char* const kAllowedFrameGen = "off,2x,3x,4x";
const char* const kAllowedFrameGenImpl = "auto,dlss,fsr,xess";
const char* const kAllowedReflex = "auto,off,on,boost";
const char* const kAllowedRr = "off,on,force on";
const char* const kAllowedTexDetail = "full,1 level down,2 levels down";
const char* const kAllowedDrawScale = "auto,20%,30%,40%,50%,60%,70%,80%,90%,100%,125%,150%";
const char* const kAllowedDensity = "auto,0%,10%,25%,40%,50%,65%,75%,85%,100%,125%,150%";
const char* const kAllowedTriState = "auto,on,off";
const char* const kAllowedYellowFilter = "auto,0%,25%,50%,75%,100%";
const char* const kAllowedHeadphones = "auto,1,0";
const char* const kAllowedDsSpeaker = "auto,off,police,all";
const char* const kAllowedGpuUpload = "auto,off";
const char* const kAllowedLightbar = "auto,dynamic,off";
const char* const kAllowedPerfAlerts = "auto,always,off";
const char* const kAllowedPanelScales = "auto,75%,100%,125%,150%,200%";
const char* const kAllowedPanelOpacities = "auto,30%,50%,65%,80%,90%,100%";
const char* const kAllowedPanelCorners = "auto,top-left,top-right,bottom-left,bottom-right";
const char* const kAllowedOverlayThemes = "blackwall,sunset,ember,obsidian,paper,zinc,chalk,ink";
const char* const kAllowedNrScales = "25%,30%,35%,40%,45%,50%,55%,60%,65%,70%,75%,80%,85%,90%,95%,100%";
const char* const kAllowedNrLevels = "0%,5%,10%,15%,20%,25%,30%,35%,40%,45%,50%,55%,60%,65%,70%,75%,80%,85%,90%,95%,100%";
const char* const kAllowedNrSkin = "auto,0%,5%,10%,15%,20%,25%,30%,35%,40%,45%,50%,55%,60%,65%,70%,75%,80%,85%,90%,95%,100%";
const char* const kAllowedExposure = "-2.0,-1.5,-1.0,-0.75,-0.5,-0.25,0.0,+0.25,+0.5,+0.75,+1.0,+1.5,+2.0";
const char* const kAllowedFrameWarpReach = "1.0,1.5,1.9,2.5,3.0,4.0";
const char* const kAllowedPrepareMode = "full,balanced,fast";
const char* const kAllowedDred = "off,1,hw";
const char* const kAllowedTriggerStrength = "auto,strong,medium,weak,off";
const char* const kAllowedUiScale = "auto,85%,100%,115%,125%,140%";

// LC-7: Compatibility migration shim for retired keys and v0 files.
bool ApplyLegacyMigrations(json::Value& obj, std::vector<std::string>& warnings) {
    bool migrated = false;
    if (!obj.IsObject()) {
        return false;
    }

    auto migrate_key = [&](const char* old_key, const char* new_key) {
        const json::Value* old_val = obj.Find(old_key);
        if (old_val != nullptr) {
            if (obj.Find(new_key) == nullptr) {
                obj.Set(new_key, *old_val);
            }
            auto& vec = obj.object_val;
            vec.erase(
                std::remove_if(vec.begin(), vec.end(),
                               [&](const auto& kv) { return kv.first == old_key; }),
                vec.end());
            warnings.push_back(std::string("Migrated retired key '") + old_key + "' -> '" + new_key + "'");
            migrated = true;
        }
    };

    migrate_key("runner_exe", "runner_path");
    migrate_key("package_path", "package_dir");
    migrate_key("renderer", "gpu_backend");

    if (const json::Value* legacy_ver = obj.Find("version")) {
        if (obj.Find("schema_version") == nullptr && legacy_ver->IsInt()) {
            obj.Set("schema_version", json::Value::MakeInt(kConfigSchemaVersion));
        }
        auto& vec = obj.object_val;
        vec.erase(
            std::remove_if(vec.begin(), vec.end(),
                           [](const auto& kv) { return kv.first == "version"; }),
            vec.end());
        warnings.push_back("Migrated legacy 'version' field to 'schema_version'");
        migrated = true;
    }

    return migrated;
}

bool IsKnownSchemaKey(std::string_view key) {
    for (const auto& desc : GetConfigSchemaTable()) {
        if (key == desc.key) {
            return true;
        }
    }
    return false;
}

std::uint64_t CurrentPid() {
#if defined(_WIN32)
    return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    return static_cast<std::uint64_t>(getpid());
#endif
}

}  // namespace

bool ParseCompatResolution(std::string_view value, int& width, int& height) {
    if (value == "auto") return false;
    const std::size_t x = value.find('x');
    if (x == std::string_view::npos || x == 0 || x + 1 >= value.size() ||
        value.find('x', x + 1) != std::string_view::npos) {
        return false;
    }
    int w = 0;
    int h = 0;
    for (std::size_t i = 0; i < x; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(value[i]))) return false;
        w = w * 10 + (value[i] - '0');
        if (w > 7680) return false;
    }
    for (std::size_t i = x + 1; i < value.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(value[i]))) return false;
        h = h * 10 + (value[i] - '0');
        if (h > 4320) return false;
    }
    if (w < 640 || h < 360 || (w % 2) != 0 || (h % 2) != 0) return false;
    width = w;
    height = h;
    return true;
}

bool IsAllowedCompatResolution(std::string_view value) {
    if (value == "auto") return true;
    int width = 0;
    int height = 0;
    return ParseCompatResolution(value, width, height);
}

const std::vector<ConfigFieldDesc>& GetConfigSchemaTable() {
    static const std::vector<ConfigFieldDesc> kTable = {
        {"schema_version", ConfigFieldType::kInt, "1", 1, kConfigSchemaVersion, nullptr, "integer in [1, 1]"},
        {"setup_complete", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"engine", ConfigFieldType::kEnum, "compatibility", 0, 0, "compatibility", "compatibility (Blackwall Core not available yet)"},
        {"launcher_language", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedLauncherLanguages, "auto or supported UI locale"},
        {"update_channel", ConfigFieldType::kEnum, "stable", 0, 0, "stable,nightly", "one of {stable, nightly}"},
        {"active_profile", ConfigFieldType::kString, "Default", 0, 0, nullptr, "active named profile"},
        {"compat_renderer", ConfigFieldType::kEnum, "auto", 0, 0, "auto,translated,native", "one of {auto, translated, native}"},
        {"compat_exe_path", ConfigFieldType::kPath, "", 0, 0, nullptr, "empty or absolute path to title .exe for Blackwall Compatibility"},
        {"runner_path", ConfigFieldType::kPath, "", 0, 0, nullptr, "exists, absolute, .exe on Windows, != launcher, not in package_dir"},
        {"package_dir", ConfigFieldType::kPath, "", 0, 0, nullptr, "exists, directory, contains MicrosoftGame.Config"},
        {"cache_root", ConfigFieldType::kPath, "", 0, 0, nullptr, "absolute, writable directory, != runner_dir"},
        {"data_root", ConfigFieldType::kPath, "", 0, 0, nullptr, "absolute, writable directory, != runner_dir"},
        {"save_root", ConfigFieldType::kPath, "", 0, 0, nullptr, "empty or absolute, writable directory, != runner_dir"},
        {"gpu_backend", ConfigFieldType::kEnum, "d3d12", 0, 0, "d3d12,vulkan", "one of {d3d12, vulkan}"},
        {"frame_cap", ConfigFieldType::kInt, "-1", -1, 1000, nullptr, "integer in [-1, 1000]"},
        {"pipeline_workers", ConfigFieldType::kInt, "0", 0, 128, nullptr, "integer in [0, 128]"},
        {"shader_thread_cap", ConfigFieldType::kInt, "0", 0, 64, nullptr, "integer in [0, 64]; 0 uses all CPUs"},
        {"shader_quiet_background", ConfigFieldType::kBool, "true", 0, 1, nullptr, "boolean"},
        {"safe_mode", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"auto_safe_mode_retry", ConfigFieldType::kBool, "true", 0, 1, nullptr, "boolean"},
        {"dred_enabled", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"dred_countdown", ConfigFieldType::kInt, "0", 0, 10, nullptr, "integer in [0, 10]"},
        {"last_warmup_env_hash", ConfigFieldType::kString, "", 0, 0, nullptr, "hex string"},
        {"last_warmup_utc", ConfigFieldType::kString, "", 0, 0, nullptr, "ISO-8601 UTC timestamp"},
        {"compat_console", ConfigFieldType::kEnum, "series-x", 0, 0, kAllowedConsoles, "series-x or series-s"},
        {"compat_resolution", ConfigFieldType::kString, "auto", 0, 0, nullptr, "auto, preset, or even WxH in 640..7680 x 360..4320"},
        {"compat_display", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedDisplayMonitors, "auto or monitor number 1..16"},
        {"compat_display_mode", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedDisplayModes, "auto, borderless, or windowed"},
        {"compat_hud_placement", ConfigFieldType::kEnum, "centered", 0, 0, kAllowedHudPlacements, "centered or screen edges"},
        {"compat_f10_style", ConfigFieldType::kEnum, "bwcompat", 0, 0, kAllowedF10Styles, "bwcompat or game"},
        {"compat_vsync", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedVsync, "auto, 0, or 1"},
        {"compat_allow_tearing", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_hdr", ConfigFieldType::kEnum, "off", 0, 0, kAllowedHdr, "off, on, or renodx"},
        {"compat_hdr_paper_white", ConfigFieldType::kInt, "0", 0, 500, nullptr, "0 (default) or nits up to 500"},
        {"compat_hdr_peak_nits", ConfigFieldType::kInt, "0", 0, 4000, nullptr, "0 (auto) or nits up to 4000"},
        {"compat_hdr_black_level", ConfigFieldType::kInt, "-1", -1, 100, nullptr, "-1 (default) or 0..100"},
        {"compat_hdr_brightness", ConfigFieldType::kInt, "-1", -1, 100, nullptr, "-1 (default) or 0..100"},
        {"compat_gamma", ConfigFieldType::kInt, "-1", -1, 30, nullptr, "-1 (default) or 0..30"},
        {"compat_smooth_frame_pacing", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_perf_alerts", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedPerfAlerts, "auto, always, or off"},
        {"compat_panel_scale", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedPanelScales, "auto or 75%..200%"},
        {"compat_panel_opacity", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedPanelOpacities, "auto or 30%..100%"},
        {"compat_panel_corner", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedPanelCorners, "auto or screen corner"},
        {"compat_overlay_theme", ConfigFieldType::kEnum, "blackwall", 0, 0, kAllowedOverlayThemes, "overlay palette preset"},
        {"compat_ultrawide", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_hide_pipeline_banner", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_perf_overlay", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_game_language", ConfigFieldType::kString, "auto", 0, 0, kAllowedGameLanguages, "auto or locale tag"},
        {"compat_upscaler", ConfigFieldType::kEnum, "off", 0, 0, kAllowedUpscalers, "off, dlss, fsr, or xess"},
        {"compat_upscaler_mode", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedUpscalerModes, "upscaler quality mode"},
        {"compat_rr_mode", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedUpscalerModes, "ray reconstruction scale mode"},
        {"compat_dlss_preset", ConfigFieldType::kEnum, "default", 0, 0, kAllowedDlssPresets, "default or A..M"},
        {"compat_rr_preset", ConfigFieldType::kEnum, "default", 0, 0, kAllowedDlssPresets, "default or A..M"},
        {"compat_dlss_int8", ConfigFieldType::kEnum, "off", 0, 0, kAllowedDlssInt8, "DLSS INT8 mode"},
        {"compat_dlss_int8_fg_engine", ConfigFieldType::kEnum, "dlss", 0, 0, kAllowedDlssInt8FgEngine, "dlss or xess"},
        {"compat_sharpening", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedSharpening, "auto, off, or 0.1..1"},
        {"compat_sharpener", ConfigFieldType::kEnum, "rcas", 0, 0, kAllowedSharpener, "rcas or cas"},
        {"compat_frame_generation", ConfigFieldType::kEnum, "off", 0, 0, kAllowedFrameGen, "off, 2x, 3x, or 4x"},
        {"compat_frame_generator", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedFrameGenImpl, "auto, dlss, fsr, or xess"},
        {"compat_reflex", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedReflex, "auto, off, on, or boost"},
        {"compat_frame_warp", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_frame_warp_reach", ConfigFieldType::kEnum, "1.9", 0, 0, kAllowedFrameWarpReach, "degrees"},
        {"compat_ray_reconstruction", ConfigFieldType::kEnum, "off", 0, 0, kAllowedRr, "off, on, or force on"},
        {"compat_max_rt", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_neural_rendering", ConfigFieldType::kEnum, "off", 0, 0, kAllowedRr, "off, on, or force on"},
        {"compat_nr_scale", ConfigFieldType::kEnum, "70%", 0, 0, kAllowedNrScales, "25%..100% in 5% steps"},
        {"compat_nr_style", ConfigFieldType::kEnum, "standard", 0, 0, kAllowedNrStyles, "standard, natural, cinematic, or 3"},
        {"compat_nr_preset", ConfigFieldType::kEnum, "0", 0, 0, kAllowedNrPresets, "DLSS 5 model preset 0..3"},
        {"compat_nr_intensity", ConfigFieldType::kEnum, "100%", 0, 0, kAllowedNrLevels, "percentage"},
        {"compat_nr_structure", ConfigFieldType::kEnum, "100%", 0, 0, kAllowedNrLevels, "percentage"},
        {"compat_nr_tone", ConfigFieldType::kEnum, "0%", 0, 0, kAllowedNrLevels, "percentage"},
        {"compat_nr_skin", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedNrSkin, "auto or percentage"},
        {"compat_exposure", ConfigFieldType::kEnum, "0.0", 0, 0, kAllowedExposure, "EV offset"},
        {"compat_texture_detail", ConfigFieldType::kEnum, "full", 0, 0, kAllowedTexDetail, "full, 1 level down, or 2 levels down"},
        {"compat_aniso_16", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_full_reflections", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_draw_scale", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedDrawScale, "auto or 50%..150%"},
        {"compat_crowd_density", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedDensity, "auto or 0%..150%"},
        {"compat_traffic_density", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedDensity, "auto or 0%..150%"},
        {"compat_depth_of_field", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_vignette", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_aim_vignette", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_dark_edges", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_heat_haze", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_yellow_filter", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedYellowFilter, "auto or 0%..100%"},
        {"compat_rain_fix", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_weather_fix", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_shadow_fix", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_amd_foliage_fix", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_steady_light", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_first_person", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_first_person_fov", ConfigFieldType::kInt, "0", 0, 120, nullptr, "0 (default) or 70..120"},
        {"compat_scaling_mode", ConfigFieldType::kString, "auto", 0, 0, nullptr, "auto or fraction"},
        {"compat_taa", ConfigFieldType::kString, "auto", 0, 0, nullptr, "auto, 0, 1, or 2"},
        {"compat_allow_taa_off", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_motion_blur", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_motion_blur_limit", ConfigFieldType::kString, "auto", 0, 0, nullptr, "auto or value"},
        {"compat_motion_blur_scale", ConfigFieldType::kString, "auto", 0, 0, nullptr, "auto or value"},
        {"compat_sync_interval", ConfigFieldType::kInt, "0", 0, 4, nullptr, "0 (default) or 1..4"},
        {"compat_tree_tessellation", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_async_compute", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_large_pages", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_gpu_upload", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedGpuUpload, "auto or off"},
        {"compat_subrender_workers", ConfigFieldType::kInt, "0", 0, 8, nullptr, "0 (auto) or 5..8"},
        {"compat_lazy_pipelines", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_prepare_mode", ConfigFieldType::kEnum, "full", 0, 0, kAllowedPrepareMode, "full, balanced, or fast"},
        {"compat_dred", ConfigFieldType::kEnum, "off", 0, 0, kAllowedDred, "off, 1, or hw"},
        {"compat_mip_bias", ConfigFieldType::kString, "", 0, 0, nullptr, "empty (auto) or float bias"},
        {"compat_no_mods", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_cache_max_gb", ConfigFieldType::kInt, "0", 0, 200, nullptr, "integer in [0, 200]"},
        {"compat_stream_budget_mb", ConfigFieldType::kInt, "0", 0, 65536, nullptr, "integer in [0, 65536]"},
        {"compat_card_budget_mb", ConfigFieldType::kInt, "0", 0, 65536, nullptr, "integer in [0, 65536]"},
        {"compat_kept_mips_mb", ConfigFieldType::kInt, "0", 0, 16384, nullptr, "integer in [0, 16384]"},
        {"compat_dstorage_cache_gb", ConfigFieldType::kInt, "0", 0, 200, nullptr, "integer in [0, 200]"},
        {"compat_audio_headphones", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedHeadphones, "auto, 1, or 0"},
        {"compat_audio_buffer_ms", ConfigFieldType::kInt, "0", 0, 200, nullptr, "0 (auto) or 10..200"},
        {"compat_audio_mmcss", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_mnk", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_bindings_path", ConfigFieldType::kPath, "", 0, 0, nullptr, "optional bindings.ini path"},
        {"compat_ds_haptics", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_ds_triggers", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_ds_trigger_strength", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriggerStrength, "auto, strong, medium, weak, or off"},
        {"compat_ds_trigger_rumble", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_ds_sdl", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_ds_touchpad", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_ds_speaker", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedDsSpeaker, "auto, off, police, or all"},
        {"compat_ds_bt_speaker", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_ds_police_radio", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_ds_speaker_gain_db", ConfigFieldType::kInt, "0", -12, 12, nullptr, "dB in [-12, 12]"},
        {"compat_ds_lightbar", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedLightbar, "auto, dynamic, or off"},
        {"compat_ds_ps5_feel", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_xbox_led", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedLightbar, "auto, dynamic, or off"},
        {"compat_achievements", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_achievement_toasts", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedTriState, "auto, on, or off"},
        {"compat_mods_dir", ConfigFieldType::kPath, "", 0, 0, nullptr, "empty or absolute mods directory"},
        {"compat_fsr_path", ConfigFieldType::kPath, "", 0, 0, nullptr, "optional FSR runtime folder"},
        {"compat_xess_path", ConfigFieldType::kPath, "", 0, 0, nullptr, "optional XeSS runtime folder"},
        {"compat_dlss_path", ConfigFieldType::kPath, "", 0, 0, nullptr, "optional DLSS runtime folder"},
        {"compat_mfg_unlocker", ConfigFieldType::kPath, "", 0, 0, nullptr, "optional MFG unlocker DLL"},
        {"compat_shader_replace", ConfigFieldType::kPath, "", 0, 0, nullptr, "optional shader replacements folder"},
        {"compat_custom_env", ConfigFieldType::kString, "", 0, 0, nullptr, "semicolon-separated BWCOMPAT_* pairs"},
        {"compat_ui_scale", ConfigFieldType::kEnum, "auto", 0, 0, kAllowedUiScale, "launcher UI scale"},
        {"show_playtime", ConfigFieldType::kBool, "true", 0, 1, nullptr, "boolean"},
        {"compat_auto_minimize", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"compat_remember_window", ConfigFieldType::kBool, "true", 0, 1, nullptr, "boolean"},
        {"compat_engine_overrides", ConfigFieldType::kString, "", 0, 0, nullptr, "key/value map for [untested] settings.ini"},
        {"preflight_dismissed", ConfigFieldType::kString, "", 0, 0, nullptr, "comma-separated dismissed pre-flight ids"},
        {"offline_mode", ConfigFieldType::kBool, "false", 0, 1, nullptr, "boolean"},
        {"mod_sources", ConfigFieldType::kString, "", 0, 0, nullptr, "user-added mod marketplace source URLs, one per line"},
        {"mod_update_check_startup", ConfigFieldType::kBool, "true", 0, 1, nullptr, "boolean"},
    };
    return kTable;
}

bool ValidatePackageDirectory(const std::filesystem::path& package_dir, std::string& error_out) {
    error_out.clear();
    if (package_dir.empty()) {
        error_out = "Package directory is empty.";
        return false;
    }
    if (!package_dir.is_absolute()) {
        error_out = "Package directory must be an absolute path: " + package_dir.string();
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(package_dir, ec) || ec) {
        error_out = "Package directory does not exist: " + package_dir.string();
        return false;
    }
    if (!std::filesystem::is_directory(package_dir, ec) || ec) {
        error_out = "Package path is not a directory: " + package_dir.string();
        return false;
    }

    bool found_manifest = false;
    for (const auto& entry : std::filesystem::directory_iterator(package_dir, ec)) {
        if (ec) {
            break;
        }
        if (entry.is_regular_file(ec) &&
            ToLowerAscii(entry.path().filename().string()) == "microsoftgame.config") {
            found_manifest = true;
            break;
        }
    }
    if (!found_manifest) {
        error_out = "Package directory is missing MicrosoftGame.Config: " + package_dir.string();
        return false;
    }
    return true;
}

bool IsDirectoryWritable(const std::filesystem::path& dir, bool create_if_missing, std::string& error_out) {
    error_out.clear();
    if (dir.empty()) {
        error_out = "Directory path is empty.";
        return false;
    }
    if (!dir.is_absolute()) {
        error_out = "Directory path must be absolute: " + dir.string();
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) {
        if (create_if_missing) {
            if (!std::filesystem::create_directories(dir, ec) || ec) {
                error_out = "Cannot create directory '" + dir.string() + "': " + ec.message();
                return false;
            }
        } else {
            error_out = "Directory does not exist: " + dir.string();
            return false;
        }
    }
    if (!std::filesystem::is_directory(dir, ec) || ec) {
        error_out = "Path is not a directory: " + dir.string();
        return false;
    }

    static std::atomic<std::uint64_t> probe_seq{0};
    const std::string probe_name =
        ".lilith_write_probe_" + std::to_string(CurrentPid()) + "_" +
        std::to_string(probe_seq.fetch_add(1, std::memory_order_relaxed));
    const std::filesystem::path probe_path = dir / probe_name;
    {
        std::ofstream ofs(probe_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            error_out = "Directory is not writable: " + dir.string();
            return false;
        }
        ofs << "ok";
        ofs.flush();
        if (!ofs.good()) {
            ofs.close();
            std::filesystem::remove(probe_path, ec);
            error_out = "Directory write probe failed: " + dir.string();
            return false;
        }
    }
    std::filesystem::remove(probe_path, ec);
    return true;
}

ConfigLoadResult LoadConfigFromString(std::string_view json_text) {
    ConfigLoadResult res;
    json::Value root;
    std::string parse_err;
    if (!json::Parse(json_text, root, parse_err)) {
        res.error = "Config JSON parse error: " + parse_err;
        return res;
    }
    if (!root.IsObject()) {
        res.error = "Config root must be a JSON object.";
        return res;
    }

    res.migrated = ApplyLegacyMigrations(root, res.warnings);
    if (res.migrated) {
        res.modified_on_load = true;
    }

    LauncherConfig cfg;

    auto read_clamped_int = [&](const char* key, int default_val, int min_val, int max_val, int& out_val) {
        const json::Value* v = root.Find(key);
        if (v == nullptr) {
            out_val = default_val;
            return;
        }
        if (!v->IsInt()) {
            out_val = default_val;
            res.modified_on_load = true;
            res.warnings.push_back(std::string("Config key '") + key + "' had invalid type; reset to default.");
            return;
        }
        const std::int64_t raw = v->int_val;
        const std::int64_t clamped = std::clamp<std::int64_t>(raw, min_val, max_val);
        if (clamped != raw) {
            res.modified_on_load = true;
            res.warnings.push_back(std::string("Config key '") + key + "' clamped from " +
                                   std::to_string(raw) + " to " + std::to_string(clamped) + ".");
        }
        out_val = static_cast<int>(clamped);
    };

    auto read_string = [&](const char* key, std::string& out_val) {
        const json::Value* v = root.Find(key);
        if (v == nullptr) {
            return;
        }
        if (!v->IsString()) {
            res.modified_on_load = true;
            res.warnings.push_back(std::string("Config key '") + key + "' had invalid type; reset to default.");
            return;
        }
        out_val = v->string_val;
    };

    auto read_bool = [&](const char* key, bool default_val, bool& out_val) {
        const json::Value* v = root.Find(key);
        if (v == nullptr) {
            out_val = default_val;
            return;
        }
        if (!v->IsBool()) {
            out_val = default_val;
            res.modified_on_load = true;
            res.warnings.push_back(std::string("Config key '") + key + "' had invalid type; reset to default.");
            return;
        }
        out_val = v->bool_val;
    };

    auto read_enum = [&](const char* key, const char* allowed_csv, const char* def_val, std::string& out_val) {
        const json::Value* v = root.Find(key);
        if (v == nullptr) {
            out_val = def_val;
            return;
        }
        if (!v->IsString()) {
            out_val = def_val;
            res.modified_on_load = true;
            res.warnings.push_back(std::string("Config key '") + key + "' had invalid type; reset to default.");
            return;
        }
        const std::string lower = ToLowerAscii(v->string_val);
        if (!IsInAllowedList(lower, allowed_csv)) {
            out_val = def_val;
            res.modified_on_load = true;
            res.warnings.push_back(std::string("Config key '") + key + "' unsupported value '" + v->string_val +
                                   "'; reset to '" + def_val + "'.");
            return;
        }
        if (lower != v->string_val) {
            res.modified_on_load = true;
        }
        out_val = lower;
    };

    read_clamped_int("schema_version", kConfigSchemaVersion, 1, kConfigSchemaVersion, cfg.schema_version);
    read_bool("setup_complete", false, cfg.setup_complete);
    if (const json::Value* ve = root.Find("engine")) {
        if (!ve->IsString()) {
            cfg.engine = "compatibility";
            res.modified_on_load = true;
            res.warnings.push_back("Config key 'engine' had invalid type; reset to 'compatibility'.");
        } else {
            const std::string lower = ToLowerAscii(ve->string_val);
            if (!IsAllowedEngine(lower)) {
                cfg.engine = "compatibility";
                res.modified_on_load = true;
                if (lower == "blackwall") {
                    res.warnings.push_back(
                        "Config key 'engine' was 'blackwall'; Blackwall Core is not available yet, using 'compatibility'.");
                } else {
                    res.warnings.push_back("Config key 'engine' unsupported value '" + ve->string_val +
                                           "'; clamped to 'compatibility'.");
                }
            } else {
                if (lower != ve->string_val) {
                    res.modified_on_load = true;
                }
                cfg.engine = lower;
            }
        }
    }
    if (const json::Value* vuc = root.Find("update_channel")) {
        if (!vuc->IsString()) {
            cfg.update_channel = "stable";
            res.modified_on_load = true;
            res.warnings.push_back("Config key 'update_channel' had invalid type; reset to 'stable'.");
        } else {
            const std::string lower = ToLowerAscii(vuc->string_val);
            if (!IsAllowedUpdateChannel(lower)) {
                cfg.update_channel = "stable";
                res.modified_on_load = true;
                res.warnings.push_back("Config key 'update_channel' unsupported value '" + vuc->string_val +
                                       "'; clamped to 'stable'.");
            } else {
                if (lower != vuc->string_val) res.modified_on_load = true;
                cfg.update_channel = lower;
            }
        }
    }
    if (const json::Value* vr = root.Find("compat_renderer")) {
        if (!vr->IsString()) {
            cfg.compat_renderer = "auto";
            res.modified_on_load = true;
            res.warnings.push_back("Config key 'compat_renderer' had invalid type; reset to 'auto'.");
        } else {
            const std::string lower = ToLowerAscii(vr->string_val);
            if (!IsAllowedCompatRenderer(lower)) {
                cfg.compat_renderer = "auto";
                res.modified_on_load = true;
                res.warnings.push_back("Config key 'compat_renderer' unsupported value '" + vr->string_val +
                                       "'; clamped to 'auto'.");
            } else {
                if (lower != vr->string_val) {
                    res.modified_on_load = true;
                }
                cfg.compat_renderer = lower;
            }
        }
    }
    read_string("compat_exe_path", cfg.compat_exe_path);
    read_string("launcher_language", cfg.launcher_language);
    if (cfg.launcher_language.empty()) cfg.launcher_language = "auto";
    read_string("active_profile", cfg.active_profile);
    if (cfg.active_profile.empty()) cfg.active_profile = "Default";
    read_string("runner_path", cfg.runner_path);
    read_string("package_dir", cfg.package_dir);
    read_string("cache_root", cfg.cache_root);
    read_string("data_root", cfg.data_root);
    read_string("save_root", cfg.save_root);

    if (const json::Value* vb = root.Find("gpu_backend")) {
        if (!vb->IsString()) {
            cfg.gpu_backend = "d3d12";
            res.modified_on_load = true;
            res.warnings.push_back("Config key 'gpu_backend' had invalid type; reset to 'd3d12'.");
        } else {
            const std::string lower = ToLowerAscii(vb->string_val);
            if (!IsAllowedGpuBackend(lower)) {
                cfg.gpu_backend = "d3d12";
                res.modified_on_load = true;
                res.warnings.push_back("Config key 'gpu_backend' unsupported value '" + vb->string_val +
                                       "'; clamped to 'd3d12'.");
            } else {
                if (lower != vb->string_val) {
                    res.modified_on_load = true;
                }
                cfg.gpu_backend = lower;
            }
        }
    }

    read_clamped_int("frame_cap", -1, -1, 1000, cfg.frame_cap);
    read_clamped_int("pipeline_workers", 0, 0, 128, cfg.pipeline_workers);
    read_clamped_int("shader_thread_cap", 0, 0, 64, cfg.shader_thread_cap);
    read_bool("shader_quiet_background", true, cfg.shader_quiet_background);
    read_bool("safe_mode", false, cfg.safe_mode);
    read_bool("auto_safe_mode_retry", true, cfg.auto_safe_mode_retry);
    read_bool("dred_enabled", false, cfg.dred_enabled);
    read_clamped_int("dred_countdown", 0, 0, 10, cfg.dred_countdown);
    read_string("last_warmup_env_hash", cfg.last_warmup_env_hash);
    read_string("last_warmup_utc", cfg.last_warmup_utc);

    read_enum("compat_console", kAllowedConsoles, "series-x", cfg.compat_console);
    if (const json::Value* vres = root.Find("compat_resolution")) {
        if (!vres->IsString()) {
            cfg.compat_resolution = "auto";
            res.modified_on_load = true;
            res.warnings.push_back("Config key 'compat_resolution' had invalid type; reset to 'auto'.");
        } else {
            const std::string lower = ToLowerAscii(vres->string_val);
            if (!IsAllowedCompatResolution(lower)) {
                cfg.compat_resolution = "auto";
                res.modified_on_load = true;
                res.warnings.push_back("Config key 'compat_resolution' unsupported value '" + vres->string_val +
                                       "'; reset to 'auto'.");
            } else {
                if (lower != vres->string_val) res.modified_on_load = true;
                cfg.compat_resolution = lower;
            }
        }
    } else {
        cfg.compat_resolution = "auto";
    }
    read_enum("compat_display", kAllowedDisplayMonitors, "auto", cfg.compat_display);
    read_enum("compat_display_mode", kAllowedDisplayModes, "auto", cfg.compat_display_mode);
    read_enum("compat_hud_placement", kAllowedHudPlacements, "centered", cfg.compat_hud_placement);
    read_enum("compat_f10_style", kAllowedF10Styles, "bwcompat", cfg.compat_f10_style);
    read_enum("compat_vsync", kAllowedVsync, "auto", cfg.compat_vsync);
    read_enum("compat_allow_tearing", kAllowedTriState, "auto", cfg.compat_allow_tearing);
    read_enum("compat_hdr", kAllowedHdr, "off", cfg.compat_hdr);
    read_clamped_int("compat_hdr_paper_white", 0, 0, 500, cfg.compat_hdr_paper_white);
    read_clamped_int("compat_hdr_peak_nits", 0, 0, 4000, cfg.compat_hdr_peak_nits);
    read_clamped_int("compat_hdr_black_level", -1, -1, 100, cfg.compat_hdr_black_level);
    read_clamped_int("compat_hdr_brightness", -1, -1, 100, cfg.compat_hdr_brightness);
    read_clamped_int("compat_gamma", -1, -1, 30, cfg.compat_gamma);
    read_enum("compat_smooth_frame_pacing", kAllowedTriState, "auto", cfg.compat_smooth_frame_pacing);
    read_enum("compat_perf_alerts", kAllowedPerfAlerts, "auto", cfg.compat_perf_alerts);
    read_enum("compat_panel_scale", kAllowedPanelScales, "auto", cfg.compat_panel_scale);
    read_enum("compat_panel_opacity", kAllowedPanelOpacities, "auto", cfg.compat_panel_opacity);
    read_enum("compat_panel_corner", kAllowedPanelCorners, "auto", cfg.compat_panel_corner);
    read_enum("compat_overlay_theme", kAllowedOverlayThemes, "blackwall", cfg.compat_overlay_theme);
    read_bool("compat_ultrawide", false, cfg.compat_ultrawide);
    read_bool("compat_hide_pipeline_banner", false, cfg.compat_hide_pipeline_banner);
    read_bool("compat_perf_overlay", false, cfg.compat_perf_overlay);
    read_string("compat_game_language", cfg.compat_game_language);
    if (cfg.compat_game_language.empty()) cfg.compat_game_language = "auto";

    read_enum("compat_upscaler", kAllowedUpscalers, "off", cfg.compat_upscaler);
    read_enum("compat_upscaler_mode", kAllowedUpscalerModes, "auto", cfg.compat_upscaler_mode);
    read_enum("compat_rr_mode", kAllowedUpscalerModes, "auto", cfg.compat_rr_mode);
    read_enum("compat_dlss_preset", kAllowedDlssPresets, "default", cfg.compat_dlss_preset);
    read_enum("compat_rr_preset", kAllowedDlssPresets, "default", cfg.compat_rr_preset);
    read_enum("compat_dlss_int8", kAllowedDlssInt8, "off", cfg.compat_dlss_int8);
    read_enum("compat_dlss_int8_fg_engine", kAllowedDlssInt8FgEngine, "dlss", cfg.compat_dlss_int8_fg_engine);
    read_enum("compat_sharpening", kAllowedSharpening, "auto", cfg.compat_sharpening);
    read_enum("compat_sharpener", kAllowedSharpener, "rcas", cfg.compat_sharpener);
    read_enum("compat_frame_generation", kAllowedFrameGen, "off", cfg.compat_frame_generation);
    read_enum("compat_frame_generator", kAllowedFrameGenImpl, "auto", cfg.compat_frame_generator);
    read_enum("compat_reflex", kAllowedReflex, "auto", cfg.compat_reflex);
    read_bool("compat_frame_warp", false, cfg.compat_frame_warp);
    read_enum("compat_frame_warp_reach", kAllowedFrameWarpReach, "1.9", cfg.compat_frame_warp_reach);
    read_enum("compat_ray_reconstruction", kAllowedRr, "off", cfg.compat_ray_reconstruction);
    read_bool("compat_max_rt", false, cfg.compat_max_rt);
    read_enum("compat_neural_rendering", kAllowedRr, "off", cfg.compat_neural_rendering);
    read_enum("compat_nr_scale", kAllowedNrScales, "70%", cfg.compat_nr_scale);
    read_enum("compat_nr_style", kAllowedNrStyles, "standard", cfg.compat_nr_style);
    read_enum("compat_nr_preset", kAllowedNrPresets, "0", cfg.compat_nr_preset);
    read_enum("compat_nr_intensity", kAllowedNrLevels, "100%", cfg.compat_nr_intensity);
    read_enum("compat_nr_structure", kAllowedNrLevels, "100%", cfg.compat_nr_structure);
    read_enum("compat_nr_tone", kAllowedNrLevels, "0%", cfg.compat_nr_tone);
    read_enum("compat_nr_skin", kAllowedNrSkin, "auto", cfg.compat_nr_skin);
    read_enum("compat_exposure", kAllowedExposure, "0.0", cfg.compat_exposure);

    read_enum("compat_texture_detail", kAllowedTexDetail, "full", cfg.compat_texture_detail);
    read_bool("compat_aniso_16", false, cfg.compat_aniso_16);
    read_bool("compat_full_reflections", false, cfg.compat_full_reflections);
    read_enum("compat_draw_scale", kAllowedDrawScale, "auto", cfg.compat_draw_scale);
    read_enum("compat_crowd_density", kAllowedDensity, "auto", cfg.compat_crowd_density);
    read_enum("compat_traffic_density", kAllowedDensity, "auto", cfg.compat_traffic_density);
    read_enum("compat_depth_of_field", kAllowedTriState, "auto", cfg.compat_depth_of_field);
    read_enum("compat_vignette", kAllowedTriState, "auto", cfg.compat_vignette);
    read_enum("compat_aim_vignette", kAllowedTriState, "auto", cfg.compat_aim_vignette);
    read_enum("compat_dark_edges", kAllowedTriState, "auto", cfg.compat_dark_edges);
    read_enum("compat_heat_haze", kAllowedTriState, "auto", cfg.compat_heat_haze);
    read_enum("compat_yellow_filter", kAllowedYellowFilter, "auto", cfg.compat_yellow_filter);
    read_enum("compat_rain_fix", kAllowedTriState, "auto", cfg.compat_rain_fix);
    read_enum("compat_weather_fix", kAllowedTriState, "auto", cfg.compat_weather_fix);
    read_bool("compat_shadow_fix", false, cfg.compat_shadow_fix);
    read_bool("compat_amd_foliage_fix", false, cfg.compat_amd_foliage_fix);
    read_bool("compat_steady_light", false, cfg.compat_steady_light);
    read_bool("compat_first_person", false, cfg.compat_first_person);
    read_clamped_int("compat_first_person_fov", 0, 0, 120, cfg.compat_first_person_fov);
    read_string("compat_scaling_mode", cfg.compat_scaling_mode);
    if (cfg.compat_scaling_mode.empty()) cfg.compat_scaling_mode = "auto";
    read_string("compat_taa", cfg.compat_taa);
    if (cfg.compat_taa.empty()) cfg.compat_taa = "auto";
    read_enum("compat_allow_taa_off", kAllowedTriState, "auto", cfg.compat_allow_taa_off);
    read_enum("compat_motion_blur", kAllowedTriState, "auto", cfg.compat_motion_blur);
    read_string("compat_motion_blur_limit", cfg.compat_motion_blur_limit);
    if (cfg.compat_motion_blur_limit.empty()) cfg.compat_motion_blur_limit = "auto";
    read_string("compat_motion_blur_scale", cfg.compat_motion_blur_scale);
    if (cfg.compat_motion_blur_scale.empty()) cfg.compat_motion_blur_scale = "auto";
    read_clamped_int("compat_sync_interval", 0, 0, 4, cfg.compat_sync_interval);
    read_enum("compat_tree_tessellation", kAllowedTriState, "auto", cfg.compat_tree_tessellation);

    read_enum("compat_async_compute", kAllowedTriState, "auto", cfg.compat_async_compute);
    read_bool("compat_large_pages", false, cfg.compat_large_pages);
    read_enum("compat_gpu_upload", kAllowedGpuUpload, "auto", cfg.compat_gpu_upload);
    read_clamped_int("compat_subrender_workers", 0, 0, 8, cfg.compat_subrender_workers);
    read_enum("compat_lazy_pipelines", kAllowedTriState, "auto", cfg.compat_lazy_pipelines);
    read_enum("compat_prepare_mode", kAllowedPrepareMode, "full", cfg.compat_prepare_mode);
    read_enum("compat_dred", kAllowedDred, "off", cfg.compat_dred);
    read_string("compat_mip_bias", cfg.compat_mip_bias);
    read_bool("compat_no_mods", false, cfg.compat_no_mods);
    read_clamped_int("compat_cache_max_gb", 0, 0, 200, cfg.compat_cache_max_gb);
    read_clamped_int("compat_stream_budget_mb", 0, 0, 65536, cfg.compat_stream_budget_mb);
    read_clamped_int("compat_card_budget_mb", 0, 0, 65536, cfg.compat_card_budget_mb);
    read_clamped_int("compat_kept_mips_mb", 0, 0, 16384, cfg.compat_kept_mips_mb);
    read_clamped_int("compat_dstorage_cache_gb", 0, 0, 200, cfg.compat_dstorage_cache_gb);
    read_enum("compat_audio_headphones", kAllowedHeadphones, "auto", cfg.compat_audio_headphones);
    read_clamped_int("compat_audio_buffer_ms", 0, 0, 200, cfg.compat_audio_buffer_ms);
    read_enum("compat_audio_mmcss", kAllowedTriState, "auto", cfg.compat_audio_mmcss);
    read_enum("compat_mnk", kAllowedTriState, "auto", cfg.compat_mnk);
    read_string("compat_bindings_path", cfg.compat_bindings_path);
    read_enum("compat_ds_haptics", kAllowedTriState, "auto", cfg.compat_ds_haptics);
    read_enum("compat_ds_triggers", kAllowedTriState, "auto", cfg.compat_ds_triggers);
    read_enum("compat_ds_trigger_strength", kAllowedTriggerStrength, "auto", cfg.compat_ds_trigger_strength);
    read_enum("compat_ds_trigger_rumble", kAllowedTriState, "auto", cfg.compat_ds_trigger_rumble);
    read_enum("compat_ds_sdl", kAllowedTriState, "auto", cfg.compat_ds_sdl);
    read_enum("compat_ds_touchpad", kAllowedTriState, "auto", cfg.compat_ds_touchpad);
    read_enum("compat_ds_speaker", kAllowedDsSpeaker, "auto", cfg.compat_ds_speaker);
    read_enum("compat_ds_bt_speaker", kAllowedTriState, "auto", cfg.compat_ds_bt_speaker);
    read_enum("compat_ds_police_radio", kAllowedTriState, "auto", cfg.compat_ds_police_radio);
    read_clamped_int("compat_ds_speaker_gain_db", 0, -12, 12, cfg.compat_ds_speaker_gain_db);
    read_enum("compat_ds_lightbar", kAllowedLightbar, "auto", cfg.compat_ds_lightbar);
    read_enum("compat_ds_ps5_feel", kAllowedTriState, "auto", cfg.compat_ds_ps5_feel);
    read_enum("compat_xbox_led", kAllowedLightbar, "auto", cfg.compat_xbox_led);
    read_enum("compat_achievements", kAllowedTriState, "auto", cfg.compat_achievements);
    read_enum("compat_achievement_toasts", kAllowedTriState, "auto", cfg.compat_achievement_toasts);
    read_string("compat_mods_dir", cfg.compat_mods_dir);
    read_string("compat_fsr_path", cfg.compat_fsr_path);
    read_string("compat_xess_path", cfg.compat_xess_path);
    read_string("compat_dlss_path", cfg.compat_dlss_path);
    read_string("compat_mfg_unlocker", cfg.compat_mfg_unlocker);
    read_string("compat_shader_replace", cfg.compat_shader_replace);
    read_string("compat_custom_env", cfg.compat_custom_env);
    read_string("preflight_dismissed", cfg.preflight_dismissed);
    read_bool("offline_mode", false, cfg.offline_mode);
    read_string("mod_sources", cfg.mod_sources);
    read_bool("mod_update_check_startup", true, cfg.mod_update_check_startup);
    read_enum("compat_ui_scale", kAllowedUiScale, "auto", cfg.compat_ui_scale);
    read_bool("compat_auto_minimize", false, cfg.compat_auto_minimize);
    read_bool("compat_remember_window", true, cfg.compat_remember_window);
    read_bool("show_playtime", true, cfg.show_playtime);
    if (const json::Value* ov = root.Find("compat_engine_overrides"); ov != nullptr && ov->IsObject()) {
        for (const auto& kv : ov->object_val) {
            if (kv.second.IsString() && !kv.first.empty()) {
                cfg.compat_engine_overrides.emplace_back(kv.first, kv.second.string_val);
            }
        }
    }

    // LC-1: Preserve unknown keys in memory.
    for (const auto& kv : root.object_val) {
        if (!IsKnownSchemaKey(kv.first)) {
            cfg.unknown_fields.push_back(kv);
        }
    }

    res.ok = true;
    res.config = std::move(cfg);
    return res;
}

std::string SerializeConfig(const LauncherConfig& cfg) {
    json::Value obj = json::Value::MakeObject();
    obj.Set("schema_version", json::Value::MakeInt(cfg.schema_version));
    obj.Set("setup_complete", json::Value::MakeBool(cfg.setup_complete));
    obj.Set("engine", json::Value::MakeString(cfg.engine));
    obj.Set("launcher_language", json::Value::MakeString(cfg.launcher_language));
    obj.Set("update_channel", json::Value::MakeString(cfg.update_channel));
    obj.Set("active_profile", json::Value::MakeString(cfg.active_profile));
    obj.Set("compat_renderer", json::Value::MakeString(cfg.compat_renderer));
    obj.Set("compat_exe_path", json::Value::MakeString(cfg.compat_exe_path));
    obj.Set("runner_path", json::Value::MakeString(cfg.runner_path));
    obj.Set("package_dir", json::Value::MakeString(cfg.package_dir));
    obj.Set("cache_root", json::Value::MakeString(cfg.cache_root));
    obj.Set("data_root", json::Value::MakeString(cfg.data_root));
    obj.Set("save_root", json::Value::MakeString(cfg.save_root));
    obj.Set("gpu_backend", json::Value::MakeString(cfg.gpu_backend));
    obj.Set("frame_cap", json::Value::MakeInt(cfg.frame_cap));
    obj.Set("pipeline_workers", json::Value::MakeInt(cfg.pipeline_workers));
    obj.Set("shader_thread_cap", json::Value::MakeInt(cfg.shader_thread_cap));
    obj.Set("shader_quiet_background", json::Value::MakeBool(cfg.shader_quiet_background));
    obj.Set("safe_mode", json::Value::MakeBool(cfg.safe_mode));
    obj.Set("auto_safe_mode_retry", json::Value::MakeBool(cfg.auto_safe_mode_retry));
    obj.Set("dred_enabled", json::Value::MakeBool(cfg.dred_enabled));
    obj.Set("dred_countdown", json::Value::MakeInt(cfg.dred_countdown));
    obj.Set("last_warmup_env_hash", json::Value::MakeString(cfg.last_warmup_env_hash));
    obj.Set("last_warmup_utc", json::Value::MakeString(cfg.last_warmup_utc));
    obj.Set("compat_console", json::Value::MakeString(cfg.compat_console));
    obj.Set("compat_resolution", json::Value::MakeString(cfg.compat_resolution));
    obj.Set("compat_display", json::Value::MakeString(cfg.compat_display));
    obj.Set("compat_display_mode", json::Value::MakeString(cfg.compat_display_mode));
    obj.Set("compat_hud_placement", json::Value::MakeString(cfg.compat_hud_placement));
    obj.Set("compat_f10_style", json::Value::MakeString(cfg.compat_f10_style));
    obj.Set("compat_vsync", json::Value::MakeString(cfg.compat_vsync));
    obj.Set("compat_allow_tearing", json::Value::MakeString(cfg.compat_allow_tearing));
    obj.Set("compat_hdr", json::Value::MakeString(cfg.compat_hdr));
    obj.Set("compat_hdr_paper_white", json::Value::MakeInt(cfg.compat_hdr_paper_white));
    obj.Set("compat_hdr_peak_nits", json::Value::MakeInt(cfg.compat_hdr_peak_nits));
    obj.Set("compat_hdr_black_level", json::Value::MakeInt(cfg.compat_hdr_black_level));
    obj.Set("compat_hdr_brightness", json::Value::MakeInt(cfg.compat_hdr_brightness));
    obj.Set("compat_gamma", json::Value::MakeInt(cfg.compat_gamma));
    obj.Set("compat_smooth_frame_pacing", json::Value::MakeString(cfg.compat_smooth_frame_pacing));
    obj.Set("compat_perf_alerts", json::Value::MakeString(cfg.compat_perf_alerts));
    obj.Set("compat_panel_scale", json::Value::MakeString(cfg.compat_panel_scale));
    obj.Set("compat_panel_opacity", json::Value::MakeString(cfg.compat_panel_opacity));
    obj.Set("compat_panel_corner", json::Value::MakeString(cfg.compat_panel_corner));
    obj.Set("compat_overlay_theme", json::Value::MakeString(cfg.compat_overlay_theme));
    obj.Set("compat_ultrawide", json::Value::MakeBool(cfg.compat_ultrawide));
    obj.Set("compat_hide_pipeline_banner", json::Value::MakeBool(cfg.compat_hide_pipeline_banner));
    obj.Set("compat_perf_overlay", json::Value::MakeBool(cfg.compat_perf_overlay));
    obj.Set("compat_game_language", json::Value::MakeString(cfg.compat_game_language));
    obj.Set("compat_upscaler", json::Value::MakeString(cfg.compat_upscaler));
    obj.Set("compat_upscaler_mode", json::Value::MakeString(cfg.compat_upscaler_mode));
    obj.Set("compat_rr_mode", json::Value::MakeString(cfg.compat_rr_mode));
    obj.Set("compat_dlss_preset", json::Value::MakeString(cfg.compat_dlss_preset));
    obj.Set("compat_rr_preset", json::Value::MakeString(cfg.compat_rr_preset));
    obj.Set("compat_dlss_int8", json::Value::MakeString(cfg.compat_dlss_int8));
    obj.Set("compat_dlss_int8_fg_engine", json::Value::MakeString(cfg.compat_dlss_int8_fg_engine));
    obj.Set("compat_sharpening", json::Value::MakeString(cfg.compat_sharpening));
    obj.Set("compat_sharpener", json::Value::MakeString(cfg.compat_sharpener));
    obj.Set("compat_frame_generation", json::Value::MakeString(cfg.compat_frame_generation));
    obj.Set("compat_frame_generator", json::Value::MakeString(cfg.compat_frame_generator));
    obj.Set("compat_reflex", json::Value::MakeString(cfg.compat_reflex));
    obj.Set("compat_frame_warp", json::Value::MakeBool(cfg.compat_frame_warp));
    obj.Set("compat_frame_warp_reach", json::Value::MakeString(cfg.compat_frame_warp_reach));
    obj.Set("compat_ray_reconstruction", json::Value::MakeString(cfg.compat_ray_reconstruction));
    obj.Set("compat_max_rt", json::Value::MakeBool(cfg.compat_max_rt));
    obj.Set("compat_neural_rendering", json::Value::MakeString(cfg.compat_neural_rendering));
    obj.Set("compat_nr_scale", json::Value::MakeString(cfg.compat_nr_scale));
    obj.Set("compat_nr_style", json::Value::MakeString(cfg.compat_nr_style));
    obj.Set("compat_nr_preset", json::Value::MakeString(cfg.compat_nr_preset));
    obj.Set("compat_nr_intensity", json::Value::MakeString(cfg.compat_nr_intensity));
    obj.Set("compat_nr_structure", json::Value::MakeString(cfg.compat_nr_structure));
    obj.Set("compat_nr_tone", json::Value::MakeString(cfg.compat_nr_tone));
    obj.Set("compat_nr_skin", json::Value::MakeString(cfg.compat_nr_skin));
    obj.Set("compat_exposure", json::Value::MakeString(cfg.compat_exposure));
    obj.Set("compat_texture_detail", json::Value::MakeString(cfg.compat_texture_detail));
    obj.Set("compat_aniso_16", json::Value::MakeBool(cfg.compat_aniso_16));
    obj.Set("compat_full_reflections", json::Value::MakeBool(cfg.compat_full_reflections));
    obj.Set("compat_draw_scale", json::Value::MakeString(cfg.compat_draw_scale));
    obj.Set("compat_crowd_density", json::Value::MakeString(cfg.compat_crowd_density));
    obj.Set("compat_traffic_density", json::Value::MakeString(cfg.compat_traffic_density));
    obj.Set("compat_depth_of_field", json::Value::MakeString(cfg.compat_depth_of_field));
    obj.Set("compat_vignette", json::Value::MakeString(cfg.compat_vignette));
    obj.Set("compat_aim_vignette", json::Value::MakeString(cfg.compat_aim_vignette));
    obj.Set("compat_dark_edges", json::Value::MakeString(cfg.compat_dark_edges));
    obj.Set("compat_heat_haze", json::Value::MakeString(cfg.compat_heat_haze));
    obj.Set("compat_yellow_filter", json::Value::MakeString(cfg.compat_yellow_filter));
    obj.Set("compat_rain_fix", json::Value::MakeString(cfg.compat_rain_fix));
    obj.Set("compat_weather_fix", json::Value::MakeString(cfg.compat_weather_fix));
    obj.Set("compat_shadow_fix", json::Value::MakeBool(cfg.compat_shadow_fix));
    obj.Set("compat_amd_foliage_fix", json::Value::MakeBool(cfg.compat_amd_foliage_fix));
    obj.Set("compat_steady_light", json::Value::MakeBool(cfg.compat_steady_light));
    obj.Set("compat_first_person", json::Value::MakeBool(cfg.compat_first_person));
    obj.Set("compat_first_person_fov", json::Value::MakeInt(cfg.compat_first_person_fov));
    obj.Set("compat_scaling_mode", json::Value::MakeString(cfg.compat_scaling_mode));
    obj.Set("compat_taa", json::Value::MakeString(cfg.compat_taa));
    obj.Set("compat_allow_taa_off", json::Value::MakeString(cfg.compat_allow_taa_off));
    obj.Set("compat_motion_blur", json::Value::MakeString(cfg.compat_motion_blur));
    obj.Set("compat_motion_blur_limit", json::Value::MakeString(cfg.compat_motion_blur_limit));
    obj.Set("compat_motion_blur_scale", json::Value::MakeString(cfg.compat_motion_blur_scale));
    obj.Set("compat_sync_interval", json::Value::MakeInt(cfg.compat_sync_interval));
    obj.Set("compat_tree_tessellation", json::Value::MakeString(cfg.compat_tree_tessellation));
    obj.Set("compat_async_compute", json::Value::MakeString(cfg.compat_async_compute));
    obj.Set("compat_large_pages", json::Value::MakeBool(cfg.compat_large_pages));
    obj.Set("compat_gpu_upload", json::Value::MakeString(cfg.compat_gpu_upload));
    obj.Set("compat_subrender_workers", json::Value::MakeInt(cfg.compat_subrender_workers));
    obj.Set("compat_lazy_pipelines", json::Value::MakeString(cfg.compat_lazy_pipelines));
    obj.Set("compat_prepare_mode", json::Value::MakeString(cfg.compat_prepare_mode));
    obj.Set("compat_dred", json::Value::MakeString(cfg.compat_dred));
    obj.Set("compat_mip_bias", json::Value::MakeString(cfg.compat_mip_bias));
    obj.Set("compat_no_mods", json::Value::MakeBool(cfg.compat_no_mods));
    obj.Set("compat_cache_max_gb", json::Value::MakeInt(cfg.compat_cache_max_gb));
    obj.Set("compat_stream_budget_mb", json::Value::MakeInt(cfg.compat_stream_budget_mb));
    obj.Set("compat_card_budget_mb", json::Value::MakeInt(cfg.compat_card_budget_mb));
    obj.Set("compat_kept_mips_mb", json::Value::MakeInt(cfg.compat_kept_mips_mb));
    obj.Set("compat_dstorage_cache_gb", json::Value::MakeInt(cfg.compat_dstorage_cache_gb));
    obj.Set("compat_audio_headphones", json::Value::MakeString(cfg.compat_audio_headphones));
    obj.Set("compat_audio_buffer_ms", json::Value::MakeInt(cfg.compat_audio_buffer_ms));
    obj.Set("compat_audio_mmcss", json::Value::MakeString(cfg.compat_audio_mmcss));
    obj.Set("compat_mnk", json::Value::MakeString(cfg.compat_mnk));
    obj.Set("compat_bindings_path", json::Value::MakeString(cfg.compat_bindings_path));
    obj.Set("compat_ds_haptics", json::Value::MakeString(cfg.compat_ds_haptics));
    obj.Set("compat_ds_triggers", json::Value::MakeString(cfg.compat_ds_triggers));
    obj.Set("compat_ds_trigger_strength", json::Value::MakeString(cfg.compat_ds_trigger_strength));
    obj.Set("compat_ds_trigger_rumble", json::Value::MakeString(cfg.compat_ds_trigger_rumble));
    obj.Set("compat_ds_sdl", json::Value::MakeString(cfg.compat_ds_sdl));
    obj.Set("compat_ds_touchpad", json::Value::MakeString(cfg.compat_ds_touchpad));
    obj.Set("compat_ds_speaker", json::Value::MakeString(cfg.compat_ds_speaker));
    obj.Set("compat_ds_bt_speaker", json::Value::MakeString(cfg.compat_ds_bt_speaker));
    obj.Set("compat_ds_police_radio", json::Value::MakeString(cfg.compat_ds_police_radio));
    obj.Set("compat_ds_speaker_gain_db", json::Value::MakeInt(cfg.compat_ds_speaker_gain_db));
    obj.Set("compat_ds_lightbar", json::Value::MakeString(cfg.compat_ds_lightbar));
    obj.Set("compat_ds_ps5_feel", json::Value::MakeString(cfg.compat_ds_ps5_feel));
    obj.Set("compat_xbox_led", json::Value::MakeString(cfg.compat_xbox_led));
    obj.Set("compat_achievements", json::Value::MakeString(cfg.compat_achievements));
    obj.Set("compat_achievement_toasts", json::Value::MakeString(cfg.compat_achievement_toasts));
    obj.Set("compat_mods_dir", json::Value::MakeString(cfg.compat_mods_dir));
    obj.Set("compat_fsr_path", json::Value::MakeString(cfg.compat_fsr_path));
    obj.Set("compat_xess_path", json::Value::MakeString(cfg.compat_xess_path));
    obj.Set("compat_dlss_path", json::Value::MakeString(cfg.compat_dlss_path));
    obj.Set("compat_mfg_unlocker", json::Value::MakeString(cfg.compat_mfg_unlocker));
    obj.Set("compat_shader_replace", json::Value::MakeString(cfg.compat_shader_replace));
    obj.Set("compat_custom_env", json::Value::MakeString(cfg.compat_custom_env));
    if (!cfg.preflight_dismissed.empty()) obj.Set("preflight_dismissed", json::Value::MakeString(cfg.preflight_dismissed));
    obj.Set("offline_mode", json::Value::MakeBool(cfg.offline_mode));
    if (!cfg.mod_sources.empty()) obj.Set("mod_sources", json::Value::MakeString(cfg.mod_sources));
    obj.Set("mod_update_check_startup", json::Value::MakeBool(cfg.mod_update_check_startup));
    obj.Set("compat_ui_scale", json::Value::MakeString(cfg.compat_ui_scale));
    obj.Set("compat_auto_minimize", json::Value::MakeBool(cfg.compat_auto_minimize));
    obj.Set("compat_remember_window", json::Value::MakeBool(cfg.compat_remember_window));
    obj.Set("show_playtime", json::Value::MakeBool(cfg.show_playtime));
    if (!cfg.compat_engine_overrides.empty()) {
        json::Value ov = json::Value::MakeObject();
        for (const auto& [k, v] : cfg.compat_engine_overrides) {
            ov.Set(k, json::Value::MakeString(v));
        }
        obj.Set("compat_engine_overrides", std::move(ov));
    }
    for (const auto& kv : cfg.unknown_fields) {
        if (!IsKnownSchemaKey(kv.first)) {
            obj.Set(kv.first, kv.second);
        }
    }
    return json::Serialize(obj, 2);
}

bool ValidateConfigForSave(
    const LauncherConfig& cfg,
    const ConfigValidationOptions& opts,
    std::vector<std::string>& errors_out) {
    errors_out.clear();

    if (cfg.schema_version < 1 || cfg.schema_version > kConfigSchemaVersion) {
        errors_out.push_back("Unsupported schema_version: " + std::to_string(cfg.schema_version));
    }
    if (!IsAllowedEngine(cfg.engine)) {
        errors_out.push_back("Invalid engine '" + cfg.engine +
                             "': Blackwall Core is not available in Lilith yet, only 'compatibility' is supported.");
    }
    if (!IsAllowedUpdateChannel(cfg.update_channel)) {
        errors_out.push_back("Invalid update_channel '" + cfg.update_channel + "' (expected 'stable' or 'nightly').");
    }
    if (!IsAllowedCompatRenderer(cfg.compat_renderer)) {
        errors_out.push_back("Invalid compat_renderer '" + cfg.compat_renderer +
                             "' (expected 'auto', 'translated', or 'native').");
    }
    if (!IsAllowedCompatResolution(cfg.compat_resolution)) {
        errors_out.push_back("Invalid compat_resolution '" + cfg.compat_resolution +
                             "': expected auto, a preset, or even WxH in 640..7680 x 360..4320.");
    }
    if (!IsInAllowedList(cfg.compat_display, kAllowedDisplayMonitors)) {
        errors_out.push_back("Invalid compat_display '" + cfg.compat_display + "' (expected auto or 1..16).");
    }
    if (!IsInAllowedList(cfg.compat_hud_placement, kAllowedHudPlacements)) {
        errors_out.push_back("Invalid compat_hud_placement '" + cfg.compat_hud_placement + "'.");
    }
    if (!IsInAllowedList(cfg.compat_f10_style, kAllowedF10Styles)) {
        errors_out.push_back("Invalid compat_f10_style '" + cfg.compat_f10_style + "'.");
    }
    if (!IsInAllowedList(cfg.compat_nr_scale, kAllowedNrScales)) {
        errors_out.push_back("Invalid compat_nr_scale '" + cfg.compat_nr_scale + "'.");
    }
    if (!IsInAllowedList(cfg.compat_nr_style, kAllowedNrStyles)) {
        errors_out.push_back("Invalid compat_nr_style '" + cfg.compat_nr_style + "'.");
    }
    if (!IsInAllowedList(cfg.compat_nr_preset, kAllowedNrPresets)) {
        errors_out.push_back("Invalid compat_nr_preset '" + cfg.compat_nr_preset + "'.");
    }
    if (!cfg.compat_exe_path.empty()) {
        const std::filesystem::path cep(cfg.compat_exe_path);
        if (!cep.is_absolute()) {
            errors_out.push_back("compat_exe_path must be an absolute path: " + cfg.compat_exe_path);
        }
#if defined(_WIN32)
        else if (ToLowerAscii(cep.extension().string()) != ".exe") {
            errors_out.push_back("compat_exe_path must have .exe extension: " + cfg.compat_exe_path);
        }
#endif
    }
    if (!IsAllowedGpuBackend(cfg.gpu_backend)) {
        errors_out.push_back("Invalid gpu_backend '" + cfg.gpu_backend + "' (expected 'd3d12' or 'vulkan').");
    }
    if (cfg.frame_cap < -1 || cfg.frame_cap > 1000) {
        errors_out.push_back("frame_cap out of range [-1, 1000]: " + std::to_string(cfg.frame_cap));
    }
    if (cfg.pipeline_workers < 0 || cfg.pipeline_workers > 128) {
        errors_out.push_back("pipeline_workers out of range [0, 128]: " + std::to_string(cfg.pipeline_workers));
    }
    if (cfg.shader_thread_cap < 0 || cfg.shader_thread_cap > 64) {
        errors_out.push_back("shader_thread_cap out of range [0, 64]: " + std::to_string(cfg.shader_thread_cap));
    }

    std::filesystem::path runner_dir;
    if (cfg.runner_path.empty()) {
        if (opts.require_runner_path) {
            errors_out.push_back("runner_path is required.");
        }
    } else {
        const std::filesystem::path rp(cfg.runner_path);
        std::error_code ec;
        if (!rp.is_absolute()) {
            errors_out.push_back("runner_path must be an absolute path: " + cfg.runner_path);
        } else if (!std::filesystem::exists(rp, ec) || !std::filesystem::is_regular_file(rp, ec)) {
            errors_out.push_back("runner_path does not exist as a file: " + cfg.runner_path);
        } else {
#if defined(_WIN32)
            if (ToLowerAscii(rp.extension().string()) != ".exe") {
                errors_out.push_back("runner_path must have .exe extension: " + cfg.runner_path);
            }
#endif
            if (!opts.launcher_exe_path.empty() && PathsEqualCanonical(rp, opts.launcher_exe_path)) {
                errors_out.push_back("runner_path must not point to the launcher executable itself.");
            }
            if (!cfg.package_dir.empty() && IsPathInsideDir(rp, std::filesystem::path(cfg.package_dir))) {
                errors_out.push_back("runner_path must not reside inside package_dir.");
            }
            runner_dir = rp.parent_path();
        }
    }

    if (cfg.package_dir.empty()) {
        if (opts.require_package_dir) {
            errors_out.push_back("package_dir is required.");
        }
    } else {
        std::string pkg_err;
        if (!ValidatePackageDirectory(std::filesystem::path(cfg.package_dir), pkg_err)) {
            errors_out.push_back(pkg_err);
        }
    }

    auto check_root = [&](const char* name, const std::string& val) {
        if (val.empty()) {
            return;
        }
        const std::filesystem::path p(val);
        std::string dir_err;
        if (!IsDirectoryWritable(p, true, dir_err)) {
            errors_out.push_back(std::string(name) + ": " + dir_err);
            return;
        }
        if (!runner_dir.empty() && PathsEqualCanonical(p, runner_dir)) {
            errors_out.push_back(std::string(name) + " must not be the runner's own program folder.");
        }
    };

    check_root("cache_root", cfg.cache_root);
    check_root("data_root", cfg.data_root);
    check_root("save_root", cfg.save_root);

    return errors_out.empty();
}

bool AtomicWriteFile(
    const std::filesystem::path& dest,
    std::string_view content,
    std::string& error_out,
    int max_retries) {
    error_out.clear();
    if (dest.empty()) {
        error_out = "Destination path is empty.";
        return false;
    }

    std::error_code ec;
    const std::filesystem::path parent = dest.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            error_out = "Cannot create parent directory '" + parent.string() + "': " + ec.message();
            return false;
        }
    }

    static std::atomic<std::uint64_t> tmp_seq{0};
    const std::string tmp_name =
        dest.filename().string() + ".tmp." + std::to_string(CurrentPid()) + "." +
        std::to_string(tmp_seq.fetch_add(1, std::memory_order_relaxed));
    const std::filesystem::path tmp_path = parent.empty() ? std::filesystem::path(tmp_name) : (parent / tmp_name);

    {
        std::FILE* fp = nullptr;
#if defined(_WIN32)
        FILE* raw_fp = nullptr;
        if (_wfopen_s(&raw_fp, tmp_path.c_str(), L"wb") == 0) {
            fp = raw_fp;
        }
#else
        fp = std::fopen(tmp_path.c_str(), "wb");
#endif
        if (fp == nullptr) {
            error_out = "Failed to open temporary file for atomic write: " + tmp_path.string();
            return false;
        }
        std::size_t written = 0;
        if (!content.empty()) {
            written = std::fwrite(content.data(), 1, content.size(), fp);
        }
        const bool write_ok = (written == content.size()) && (std::fflush(fp) == 0);
        if (write_ok) {
#if defined(_WIN32)
            _commit(_fileno(fp));
#else
            fsync(fileno(fp));
#endif
        }
        std::fclose(fp);
        if (!write_ok) {
            std::filesystem::remove(tmp_path, ec);
            error_out = "Failed to write/flush temporary file: " + tmp_path.string();
            return false;
        }
    }

    const int attempts = (std::max)(1, max_retries);
    for (int attempt = 0; attempt < attempts; ++attempt) {
#if defined(_WIN32)
        if (MoveFileExW(
                tmp_path.c_str(),
                dest.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        const DWORD last_err = GetLastError();
        if (attempt + 1 < attempts &&
            (last_err == ERROR_ACCESS_DENIED || last_err == ERROR_SHARING_VIOLATION)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15 * (attempt + 1)));
            continue;
        }
        std::filesystem::remove(tmp_path, ec);
        error_out = "Atomic replace failed (Win32 error " + std::to_string(last_err) + ") for: " + dest.string();
        return false;
#else
        std::filesystem::rename(tmp_path, dest, ec);
        if (!ec) {
            return true;
        }
        if (attempt + 1 < attempts) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15 * (attempt + 1)));
            continue;
        }
        std::filesystem::remove(tmp_path, ec);
        error_out = "Atomic rename failed: " + ec.message();
        return false;
#endif
    }
    return false;
}

ConfigLoadResult LoadConfigFromFile(
    const std::filesystem::path& path,
    const ConfigValidationOptions& opts) {
    (void)opts;
    ConfigLoadResult res;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        res.ok = true;
        res.modified_on_load = false;
        res.config = LauncherConfig{};
        return res;
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        res.error = "Cannot open config file: " + path.string();
        return res;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    res = LoadConfigFromString(ss.str());
    if (!res.ok) {
        return res;
    }

    // LC-3: Rewrite only when at least one value actually changed on load.
    if (res.modified_on_load) {
        std::string write_err;
        if (!AtomicWriteFile(path, SerializeConfig(res.config), write_err)) {
            res.warnings.push_back("Could not persist clamped config: " + write_err);
        }
    }
    return res;
}

bool SaveConfigToFile(
    const std::filesystem::path& path,
    const LauncherConfig& cfg,
    const ConfigValidationOptions& opts,
    std::vector<std::string>& errors_out) {
    if (!ValidateConfigForSave(cfg, opts, errors_out)) {
        return false;
    }
    std::string write_err;
    if (!AtomicWriteFile(path, SerializeConfig(cfg), write_err)) {
        errors_out.push_back(write_err);
        return false;
    }
    return true;
}

std::filesystem::path DefaultLauncherDataDir() {
#if defined(_WIN32)
    auto get_env = [](const char* name) -> std::string {
        DWORD len = GetEnvironmentVariableA(name, nullptr, 0);
        if (len == 0) {
            return {};
        }
        std::string buf(static_cast<std::size_t>(len), '\0');
        DWORD written = GetEnvironmentVariableA(name, buf.data(), len);
        if (written == 0 || written >= len) {
            return {};
        }
        buf.resize(written);
        return buf;
    };
    const std::string local_app_data = get_env("LOCALAPPDATA");
    if (!local_app_data.empty()) {
        return std::filesystem::path(local_app_data) / "Blackwall" / "Lilith";
    }
    const std::string user_profile = get_env("USERPROFILE");
    if (!user_profile.empty()) {
        return std::filesystem::path(user_profile) / "AppData" / "Local" / "Blackwall" / "Lilith";
    }
    return std::filesystem::current_path() / "lilith-data";
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg != nullptr && xdg[0] != '\0') {
        return std::filesystem::path(xdg) / "blackwall-lilith";
    }
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] != '\0') {
        return std::filesystem::path(home) / ".local" / "share" / "blackwall-lilith";
    }
    return std::filesystem::current_path() / "lilith-data";
#endif
}

std::filesystem::path DefaultConfigPath() {
    return DefaultLauncherDataDir() / "lilith_config.json";
}

std::filesystem::path LocationPointerPath() {
    return DefaultLauncherDataDir() / "location.json";
}

std::filesystem::path ResolveStartupConfigPath(
    const std::filesystem::path& launcher_exe_path,
    bool& is_portable_out) {
    is_portable_out = false;
    std::error_code ec;
    if (!launcher_exe_path.empty()) {
        std::filesystem::path abs_exe = launcher_exe_path;
        if (!abs_exe.is_absolute()) {
            abs_exe = std::filesystem::absolute(abs_exe, ec);
        }
        if (!ec) {
            const std::filesystem::path portable_cfg = abs_exe.parent_path() / "lilith_config.json";
            if (std::filesystem::exists(portable_cfg, ec) && std::filesystem::is_regular_file(portable_cfg, ec)) {
                is_portable_out = true;
                return portable_cfg;
            }
        }
    }
    ec.clear();
    const std::filesystem::path ptr_path = LocationPointerPath();
    if (std::filesystem::exists(ptr_path, ec) && std::filesystem::is_regular_file(ptr_path, ec)) {
        std::ifstream ifs(ptr_path, std::ios::binary);
        if (ifs.is_open()) {
            const std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            json::Value val;
            std::string perr;
            if (json::Parse(text, val, perr) && val.IsObject()) {
                if (const json::Value* dir_val = val.Find("config_dir"); dir_val != nullptr && dir_val->IsString() &&
                    !dir_val->string_val.empty()) {
                    const std::filesystem::path custom_dir(dir_val->string_val);
                    if (custom_dir.is_absolute()) {
                        return custom_dir / "lilith_config.json";
                    }
                }
            }
        }
    }
    return DefaultConfigPath();
}

bool SaveLocationPointer(const std::filesystem::path& config_dir, std::string& error_out) {
    json::Value obj = json::Value::MakeObject();
    obj.Set("config_dir", json::Value::MakeString(config_dir.string()));
    return AtomicWriteFile(LocationPointerPath(), json::Serialize(obj, 2), error_out);
}

void ClearLocationPointer() {
    std::error_code ec;
    std::filesystem::remove(LocationPointerPath(), ec);
}

std::filesystem::path EngineProfileDir(const std::filesystem::path& data_root, std::string_view engine) {
    const std::filesystem::path base = data_root.empty() ? DefaultLauncherDataDir() : data_root;
    const std::string subdir = (engine == "compatibility") ? "compatibility" : "blackwall";
    return base / "profiles" / subdir;
}

void ApplyCompatibilityPreset(LauncherConfig& cfg, std::string_view preset_id) {
    if (preset_id == "max-fps") {
        cfg.compat_upscaler = (cfg.compat_upscaler == "dlss" || cfg.compat_upscaler == "xess") ? cfg.compat_upscaler : "fsr";
        cfg.compat_upscaler_mode = "performance";
        cfg.compat_texture_detail = "1 level down";
        cfg.compat_aniso_16 = false;
        cfg.compat_full_reflections = false;
        cfg.compat_draw_scale = "50%";
        cfg.compat_crowd_density = "50%";
        cfg.compat_traffic_density = "50%";
        cfg.compat_max_rt = false;
        cfg.compat_ray_reconstruction = "off";
    } else if (preset_id == "performance") {
        cfg.compat_upscaler = (cfg.compat_upscaler == "dlss" || cfg.compat_upscaler == "xess") ? cfg.compat_upscaler : "fsr";
        cfg.compat_upscaler_mode = "balanced";
        cfg.compat_texture_detail = "full";
        cfg.compat_aniso_16 = false;
        cfg.compat_full_reflections = false;
        cfg.compat_draw_scale = "75%";
        cfg.compat_crowd_density = "50%";
        cfg.compat_traffic_density = "50%";
        cfg.compat_max_rt = false;
        cfg.compat_ray_reconstruction = "off";
    } else if (preset_id == "balanced") {
        cfg.compat_upscaler = (cfg.compat_upscaler == "dlss" || cfg.compat_upscaler == "xess") ? cfg.compat_upscaler : "fsr";
        cfg.compat_upscaler_mode = "quality";
        cfg.compat_texture_detail = "full";
        cfg.compat_aniso_16 = false;
        cfg.compat_full_reflections = false;
        cfg.compat_draw_scale = "75%";
        cfg.compat_crowd_density = "75%";
        cfg.compat_traffic_density = "75%";
        cfg.compat_max_rt = false;
    } else if (preset_id == "quality") {
        cfg.compat_upscaler = (cfg.compat_upscaler == "dlss" || cfg.compat_upscaler == "xess") ? cfg.compat_upscaler : "fsr";
        cfg.compat_upscaler_mode = "quality";
        cfg.compat_texture_detail = "full";
        cfg.compat_aniso_16 = true;
        cfg.compat_full_reflections = false;
        cfg.compat_draw_scale = "100%";
        cfg.compat_crowd_density = "100%";
        cfg.compat_traffic_density = "100%";
    } else if (preset_id == "max-quality") {
        cfg.compat_upscaler = (cfg.compat_upscaler == "dlss" || cfg.compat_upscaler == "xess") ? cfg.compat_upscaler : "fsr";
        cfg.compat_upscaler_mode = "ultra quality";
        cfg.compat_texture_detail = "full";
        cfg.compat_aniso_16 = true;
        cfg.compat_full_reflections = true;
        cfg.compat_draw_scale = "125%";
        cfg.compat_crowd_density = "125%";
        cfg.compat_traffic_density = "125%";
    } else if (preset_id == "portwatch") {
        // PortWatch report preset: 4K output from 1440p, ray tracing on, no
        // frame generation, and visible FPS. Upscaler stays DLSS/XeSS if
        // already picked, else FSR. DLSS also turns on the DLSS ray-tracing
        // path; other upscalers use full-detail reflections only.
        const bool dlss_rt = cfg.compat_upscaler == "dlss";
        cfg.compat_resolution = "3840x2160";
        cfg.compat_upscaler = (cfg.compat_upscaler == "dlss" || cfg.compat_upscaler == "xess") ? cfg.compat_upscaler : "fsr";
        cfg.compat_upscaler_mode = "quality";
        cfg.compat_texture_detail = "full";
        cfg.compat_aniso_16 = true;
        cfg.compat_full_reflections = true;
        cfg.compat_draw_scale = "100%";
        cfg.compat_crowd_density = "100%";
        cfg.compat_traffic_density = "100%";
        cfg.compat_ray_reconstruction = dlss_rt ? "on" : "off";
        cfg.compat_max_rt = dlss_rt;
        cfg.compat_frame_generation = "off";
        cfg.compat_perf_overlay = true;
    } else if (preset_id == "series-s") {
        cfg.compat_console = "series-s";
        cfg.compat_upscaler = "fsr";
        cfg.compat_upscaler_mode = "balanced";
        cfg.compat_ray_reconstruction = "off";
        cfg.compat_max_rt = false;
        cfg.compat_full_reflections = false;
        cfg.compat_texture_detail = "1 level down";
        cfg.compat_aniso_16 = false;
        cfg.compat_draw_scale = "auto";
        cfg.compat_frame_generation = "off";
        cfg.compat_reflex = "on";
        cfg.compat_async_compute = "on";
        cfg.frame_cap = 30;
    } else if (preset_id == "series-x") {
        cfg.compat_console = "series-x";
        cfg.compat_upscaler = "fsr";
        cfg.compat_upscaler_mode = "quality";
        cfg.compat_ray_reconstruction = "off";
        cfg.compat_max_rt = false;
        cfg.compat_full_reflections = false;
        cfg.compat_texture_detail = "full";
        cfg.compat_aniso_16 = true;
        cfg.compat_draw_scale = "100%";
        cfg.compat_frame_generation = "off";
        cfg.compat_reflex = "on";
        cfg.compat_async_compute = "auto";
        cfg.frame_cap = 60;
    } else if (preset_id == "ps5-pro-rt") {
        // PS5 Pro RT: ray-traced sun and local shadows replace the shadow maps.
        ApplyCompatibilityPreset(cfg, "ps5-pro");
        cfg.compat_engine_overrides = GetPs5ProRtOverrides();
    } else if (preset_id == "ps5-pro") {
        // Graphics profile inspired by high-end console RT/upscaling targets.
        // Runtime hardware console stays series-x (the runtime only supports series-x and series-s).
        cfg.compat_console = "series-x";
        cfg.compat_upscaler = "dlss";
        cfg.compat_upscaler_mode = "quality";
        cfg.compat_ray_reconstruction = "on";
        cfg.compat_max_rt = true;
        cfg.compat_full_reflections = true;
        cfg.compat_texture_detail = "full";
        cfg.compat_aniso_16 = true;
        cfg.compat_draw_scale = "100%";
        cfg.compat_frame_generation = "off";
        cfg.compat_frame_generator = "dlss";
        cfg.compat_reflex = "on";
        cfg.compat_async_compute = "off";
        cfg.compat_engine_overrides = GetProDetailOverrides();
        cfg.frame_cap = 60;
    } else if (preset_id == "default") {
        LauncherConfig def;
        cfg.compat_console = def.compat_console;
        cfg.compat_upscaler = def.compat_upscaler;
        cfg.compat_upscaler_mode = def.compat_upscaler_mode;
        cfg.compat_dlss_preset = def.compat_dlss_preset;
        cfg.compat_rr_preset = def.compat_rr_preset;
        cfg.compat_dlss_int8 = def.compat_dlss_int8;
        cfg.compat_dlss_int8_fg_engine = def.compat_dlss_int8_fg_engine;
        cfg.compat_ray_reconstruction = def.compat_ray_reconstruction;
        cfg.compat_max_rt = def.compat_max_rt;
        cfg.compat_neural_rendering = def.compat_neural_rendering;
        cfg.compat_nr_scale = def.compat_nr_scale;
        cfg.compat_nr_style = def.compat_nr_style;
        cfg.compat_nr_preset = def.compat_nr_preset;
        cfg.compat_full_reflections = def.compat_full_reflections;
        cfg.compat_texture_detail = def.compat_texture_detail;
        cfg.compat_aniso_16 = def.compat_aniso_16;
        cfg.compat_draw_scale = def.compat_draw_scale;
        cfg.compat_crowd_density = def.compat_crowd_density;
        cfg.compat_traffic_density = def.compat_traffic_density;
        cfg.compat_frame_generation = def.compat_frame_generation;
        cfg.compat_frame_generator = def.compat_frame_generator;
        cfg.compat_reflex = def.compat_reflex;
        cfg.compat_async_compute = def.compat_async_compute;
        cfg.compat_gpu_upload = def.compat_gpu_upload;
        cfg.compat_shadow_fix = def.compat_shadow_fix;
        cfg.compat_amd_foliage_fix = def.compat_amd_foliage_fix;
        cfg.compat_steady_light = def.compat_steady_light;
        cfg.compat_tree_tessellation = def.compat_tree_tessellation;
        cfg.compat_engine_overrides.clear();
        cfg.frame_cap = def.frame_cap;
    }
}

std::string DetectCompatibilityPreset(const LauncherConfig& cfg) {
    if (cfg.compat_resolution == "3840x2160" && cfg.compat_upscaler_mode == "quality" &&
        cfg.compat_texture_detail == "full" && cfg.compat_draw_scale == "100%" &&
        cfg.compat_crowd_density == "100%" && cfg.compat_traffic_density == "100%" &&
        cfg.compat_full_reflections && cfg.compat_frame_generation == "off" && cfg.compat_perf_overlay) {
        return "portwatch";
    }
    if (cfg.compat_upscaler_mode == "performance" && cfg.compat_texture_detail == "1 level down" &&
        cfg.compat_draw_scale == "50%" && cfg.compat_crowd_density == "50%" && !cfg.compat_full_reflections) {
        return "max-fps";
    }
    if (cfg.compat_upscaler_mode == "balanced" && cfg.compat_texture_detail == "full" &&
        cfg.compat_draw_scale == "75%" && cfg.compat_crowd_density == "50%" && !cfg.compat_full_reflections) {
        return "performance";
    }
    if (cfg.compat_upscaler_mode == "quality" && cfg.compat_texture_detail == "full" &&
        cfg.compat_draw_scale == "75%" && cfg.compat_crowd_density == "75%" && !cfg.compat_full_reflections) {
        return "balanced";
    }
    if (cfg.compat_upscaler_mode == "quality" && cfg.compat_texture_detail == "full" &&
        cfg.compat_draw_scale == "100%" && cfg.compat_crowd_density == "100%" && cfg.compat_aniso_16 &&
        !cfg.compat_full_reflections) {
        return "quality";
    }
    if (cfg.compat_upscaler_mode == "ultra quality" && cfg.compat_texture_detail == "full" &&
        cfg.compat_draw_scale == "125%" && cfg.compat_full_reflections && cfg.compat_aniso_16) {
        return "max-quality";
    }
    auto has_override = [&](const char* key, const char* val) {
        for (const auto& kv : cfg.compat_engine_overrides) {
            if (kv.first == key) return kv.second == val;
        }
        return false;
    };
    const bool ps5_base = cfg.compat_console == "series-x" && cfg.compat_upscaler == "dlss" &&
                          cfg.compat_upscaler_mode == "quality" && cfg.compat_ray_reconstruction == "on" &&
                          cfg.compat_max_rt && cfg.compat_full_reflections &&
                          cfg.compat_texture_detail == "full" && cfg.compat_aniso_16 &&
                          cfg.compat_draw_scale == "100%" && cfg.compat_frame_generation == "off" &&
                          cfg.frame_cap == 60;
    if (ps5_base && has_override("rt_directional_shadows", "high") &&
        has_override("rt_local_shadows", "high") && has_override("directional_shadow_quality", "low") &&
        has_override("local_shadow_quality", "low")) {
        return "ps5-pro-rt";
    }
    if (ps5_base) return "ps5-pro";
    return "custom";
}

double EstimateCompatVramGib(const LauncherConfig& cfg) {
    double gb = (cfg.compat_console == "series-s") ? 6.2 : 8.1;
    if (cfg.compat_resolution == "2560x1440") gb += 0.6;
    else if (cfg.compat_resolution == "3440x1440") gb += 0.9;
    else if (cfg.compat_resolution == "3840x2160") gb += 1.5;
    else if (cfg.compat_resolution == "1280x720" || cfg.compat_resolution == "1280x800") gb -= 0.4;
    else if (cfg.compat_resolution != "auto") {
        int rw = 0;
        int rh = 0;
        if (ParseCompatResolution(cfg.compat_resolution, rw, rh)) {
            const double scale = static_cast<double>(rw) * static_cast<double>(rh) / 2073600.0;
            gb += std::clamp((scale - 1.0) * 0.65, -0.4, 1.5);
        }
    }
    if (cfg.compat_texture_detail == "1 level down") gb -= 0.9;
    else if (cfg.compat_texture_detail == "2 levels down") gb -= 1.6;
    if (cfg.compat_max_rt) gb += 0.7;
    if (cfg.compat_full_reflections) gb += 0.4;
    if (cfg.compat_ray_reconstruction != "off") gb += 0.4;
    if (cfg.compat_frame_generation == "2x") gb += 0.5;
    else if (cfg.compat_frame_generation == "3x" || cfg.compat_frame_generation == "4x") gb += 0.8;
    if (cfg.compat_upscaler_mode == "native") gb += 0.5;
    else if (cfg.compat_upscaler_mode == "performance" || cfg.compat_upscaler_mode == "ultra performance") gb -= 0.4;
    return std::clamp(gb, 3.5, 24.0);
}

int CountNonDefaultCompatSettings(const LauncherConfig& cfg) {
    const LauncherConfig d;
    int n = 0;
    if (cfg.compat_console != d.compat_console) ++n;
    if (cfg.compat_renderer != d.compat_renderer) ++n;
    if (cfg.compat_resolution != d.compat_resolution) ++n;
    if (cfg.compat_display != d.compat_display) ++n;
    if (cfg.compat_display_mode != d.compat_display_mode) ++n;
    if (cfg.compat_hud_placement != d.compat_hud_placement) ++n;
    if (cfg.compat_f10_style != d.compat_f10_style) ++n;
    if (cfg.compat_vsync != d.compat_vsync) ++n;
    if (cfg.compat_allow_tearing != d.compat_allow_tearing) ++n;
    if (cfg.compat_hdr != d.compat_hdr) ++n;
    if (cfg.compat_hdr_paper_white != d.compat_hdr_paper_white) ++n;
    if (cfg.compat_hdr_peak_nits != d.compat_hdr_peak_nits) ++n;
    if (cfg.compat_hdr_black_level != d.compat_hdr_black_level) ++n;
    if (cfg.compat_hdr_brightness != d.compat_hdr_brightness) ++n;
    if (cfg.compat_gamma != d.compat_gamma) ++n;
    if (cfg.compat_smooth_frame_pacing != d.compat_smooth_frame_pacing) ++n;
    if (cfg.compat_perf_alerts != d.compat_perf_alerts) ++n;
    if (cfg.compat_panel_scale != d.compat_panel_scale) ++n;
    if (cfg.compat_panel_opacity != d.compat_panel_opacity) ++n;
    if (cfg.compat_panel_corner != d.compat_panel_corner) ++n;
    if (cfg.compat_overlay_theme != d.compat_overlay_theme) ++n;
    if (cfg.compat_ultrawide != d.compat_ultrawide) ++n;
    if (cfg.compat_hide_pipeline_banner != d.compat_hide_pipeline_banner) ++n;
    if (cfg.compat_perf_overlay != d.compat_perf_overlay) ++n;
    if (cfg.compat_game_language != d.compat_game_language) ++n;
    if (cfg.compat_upscaler != d.compat_upscaler) ++n;
    if (cfg.compat_upscaler_mode != d.compat_upscaler_mode) ++n;
    if (cfg.compat_rr_mode != d.compat_rr_mode) ++n;
    if (cfg.compat_dlss_preset != d.compat_dlss_preset) ++n;
    if (cfg.compat_rr_preset != d.compat_rr_preset) ++n;
    if (cfg.compat_dlss_int8 != d.compat_dlss_int8) ++n;
    if (cfg.compat_dlss_int8_fg_engine != d.compat_dlss_int8_fg_engine) ++n;
    if (cfg.compat_sharpening != d.compat_sharpening) ++n;
    if (cfg.compat_sharpener != d.compat_sharpener) ++n;
    if (cfg.compat_frame_generation != d.compat_frame_generation) ++n;
    if (cfg.compat_frame_generator != d.compat_frame_generator) ++n;
    if (cfg.compat_reflex != d.compat_reflex) ++n;
    if (cfg.compat_frame_warp != d.compat_frame_warp) ++n;
    if (cfg.compat_frame_warp_reach != d.compat_frame_warp_reach) ++n;
    if (cfg.compat_ray_reconstruction != d.compat_ray_reconstruction) ++n;
    if (cfg.compat_max_rt != d.compat_max_rt) ++n;
    if (cfg.compat_neural_rendering != d.compat_neural_rendering) ++n;
    if (cfg.compat_nr_scale != d.compat_nr_scale) ++n;
    if (cfg.compat_nr_style != d.compat_nr_style) ++n;
    if (cfg.compat_nr_preset != d.compat_nr_preset) ++n;
    if (cfg.compat_nr_intensity != d.compat_nr_intensity) ++n;
    if (cfg.compat_nr_structure != d.compat_nr_structure) ++n;
    if (cfg.compat_nr_tone != d.compat_nr_tone) ++n;
    if (cfg.compat_nr_skin != d.compat_nr_skin) ++n;
    if (cfg.compat_exposure != d.compat_exposure) ++n;
    if (cfg.compat_texture_detail != d.compat_texture_detail) ++n;
    if (cfg.compat_aniso_16 != d.compat_aniso_16) ++n;
    if (cfg.compat_full_reflections != d.compat_full_reflections) ++n;
    if (cfg.compat_draw_scale != d.compat_draw_scale) ++n;
    if (cfg.compat_crowd_density != d.compat_crowd_density) ++n;
    if (cfg.compat_traffic_density != d.compat_traffic_density) ++n;
    if (cfg.compat_depth_of_field != d.compat_depth_of_field) ++n;
    if (cfg.compat_vignette != d.compat_vignette) ++n;
    if (cfg.compat_aim_vignette != d.compat_aim_vignette) ++n;
    if (cfg.compat_dark_edges != d.compat_dark_edges) ++n;
    if (cfg.compat_heat_haze != d.compat_heat_haze) ++n;
    if (cfg.compat_yellow_filter != d.compat_yellow_filter) ++n;
    if (cfg.compat_rain_fix != d.compat_rain_fix) ++n;
    if (cfg.compat_weather_fix != d.compat_weather_fix) ++n;
    if (cfg.compat_shadow_fix != d.compat_shadow_fix) ++n;
    if (cfg.compat_amd_foliage_fix != d.compat_amd_foliage_fix) ++n;
    if (cfg.compat_steady_light != d.compat_steady_light) ++n;
    if (cfg.compat_first_person != d.compat_first_person) ++n;
    if (cfg.compat_first_person_fov != d.compat_first_person_fov) ++n;
    if (cfg.compat_scaling_mode != d.compat_scaling_mode) ++n;
    if (cfg.compat_taa != d.compat_taa) ++n;
    if (cfg.compat_allow_taa_off != d.compat_allow_taa_off) ++n;
    if (cfg.compat_motion_blur != d.compat_motion_blur) ++n;
    if (cfg.compat_motion_blur_limit != d.compat_motion_blur_limit) ++n;
    if (cfg.compat_motion_blur_scale != d.compat_motion_blur_scale) ++n;
    if (cfg.compat_sync_interval != d.compat_sync_interval) ++n;
    if (cfg.compat_tree_tessellation != d.compat_tree_tessellation) ++n;
    if (cfg.compat_async_compute != d.compat_async_compute) ++n;
    if (cfg.compat_large_pages != d.compat_large_pages) ++n;
    if (cfg.compat_gpu_upload != d.compat_gpu_upload) ++n;
    if (cfg.compat_subrender_workers != d.compat_subrender_workers) ++n;
    if (cfg.compat_lazy_pipelines != d.compat_lazy_pipelines) ++n;
    if (cfg.compat_prepare_mode != d.compat_prepare_mode) ++n;
    if (cfg.compat_dred != d.compat_dred) ++n;
    if (!cfg.compat_mip_bias.empty()) ++n;
    if (cfg.compat_no_mods) ++n;
    if (cfg.compat_cache_max_gb != d.compat_cache_max_gb) ++n;
    if (cfg.compat_stream_budget_mb != d.compat_stream_budget_mb) ++n;
    if (cfg.compat_card_budget_mb != d.compat_card_budget_mb) ++n;
    if (cfg.compat_kept_mips_mb != d.compat_kept_mips_mb) ++n;
    if (cfg.compat_dstorage_cache_gb != d.compat_dstorage_cache_gb) ++n;
    if (cfg.compat_audio_headphones != d.compat_audio_headphones) ++n;
    if (cfg.compat_audio_buffer_ms != d.compat_audio_buffer_ms) ++n;
    if (cfg.compat_audio_mmcss != d.compat_audio_mmcss) ++n;
    if (cfg.compat_mnk != d.compat_mnk) ++n;
    if (!cfg.compat_bindings_path.empty()) ++n;
    if (cfg.compat_ds_haptics != d.compat_ds_haptics) ++n;
    if (cfg.compat_ds_triggers != d.compat_ds_triggers) ++n;
    if (cfg.compat_ds_trigger_strength != d.compat_ds_trigger_strength) ++n;
    if (cfg.compat_ds_trigger_rumble != d.compat_ds_trigger_rumble) ++n;
    if (cfg.compat_ds_sdl != d.compat_ds_sdl) ++n;
    if (cfg.compat_ds_touchpad != d.compat_ds_touchpad) ++n;
    if (cfg.compat_ds_speaker != d.compat_ds_speaker) ++n;
    if (cfg.compat_ds_bt_speaker != d.compat_ds_bt_speaker) ++n;
    if (cfg.compat_ds_police_radio != d.compat_ds_police_radio) ++n;
    if (cfg.compat_ds_speaker_gain_db != d.compat_ds_speaker_gain_db) ++n;
    if (cfg.compat_ds_lightbar != d.compat_ds_lightbar) ++n;
    if (cfg.compat_ds_ps5_feel != d.compat_ds_ps5_feel) ++n;
    if (cfg.compat_xbox_led != d.compat_xbox_led) ++n;
    if (cfg.compat_achievements != d.compat_achievements) ++n;
    if (cfg.compat_achievement_toasts != d.compat_achievement_toasts) ++n;
    if (!cfg.compat_mods_dir.empty()) ++n;
    if (!cfg.compat_fsr_path.empty()) ++n;
    if (!cfg.compat_xess_path.empty()) ++n;
    if (!cfg.compat_dlss_path.empty()) ++n;
    if (!cfg.compat_mfg_unlocker.empty()) ++n;
    if (!cfg.compat_shader_replace.empty()) ++n;
    if (!cfg.compat_custom_env.empty()) ++n;
    n += static_cast<int>(cfg.compat_engine_overrides.size());
    if (cfg.frame_cap != d.frame_cap) ++n;
    return n;
}

namespace {

struct RowMetaEntry {
    const char* id;
    bool restart;
    int reset_to;
};

// Settings rows metadata (#4). Index in reset_to for combo/seg rows, the
// default value for toggle/int/slider rows, -1 when the row has no default.
constexpr RowMetaEntry kRowMetaTable[] = {
    // Graphics
    {"s_cprof", true, -1},
    {"s_up", true, 0},
    {"##s_upm", true, 0},
    {"##s_dlssp", true, 0},
    {"##s_rrp", true, 0},
    {"##s_rrm", true, 0},
    {"##s_i8", true, 0},
    {"s_i8fg", true, 0},
    {"##s_sh", true, 0},
    {"s_shp", true, 0},
    {"s_fg", true, 0},
    {"s_fgi", true, 0},
    {"s_rr", true, 0},
    {"s_mrt", true, 0},
    {"s_nr", true, 0},
    {"s_nrs", true, 9},
    {"##s_nrst", true, 0},
    {"##s_nrpre", true, 0},
    {"##s_nri", true, 10},
    {"##s_nrst", true, 10},
    {"##s_nrt", true, 0},
    {"##s_nrsk", true, 0},
    {"##s_exp", true, 4},
    {"s_fw", true, 0},
    {"##s_fwr", true, 2},
    {"s_tex", true, 0},
    {"s_aniso", true, 0},
    {"s_frefl", true, 0},
    {"s_slight", true, 0},
    {"##s_draw", true, 0},
    {"##s_crowd", true, 0},
    {"##s_traf", true, 0},
    {"s_mb", true, 0},
    {"##s_mbl", true, 0},
    {"##s_mbs", true, 0},
    {"##s_taa", true, 0},
    {"s_taaoff", true, 0},
    {"##s_scmode", true, 0},
    {"s_ttess", true, 0},
    {"s_dof", true, 0},
    {"s_vig", true, 0},
    {"s_avig", true, 0},
    {"s_dedg", true, 0},
    {"s_haze", true, 0},
    {"##s_yel", true, 0},
    {"s_sfix", true, 0},
    {"s_afol", true, 0},
    // Display
    {"##s_res", true, 0},
    {"##s_display", true, 0},
    {"s_disp", true, 0},
    {"##s_hud", true, 0},
    {"##s_f10", true, 0},
    {"s_vsync", true, 0},
    {"s_tear", true, 0},
    {"##s_fcap", false, -1},
    {"s_pace", false, 0},
    {"##s_sync", false, 0},
    {"##s_gamma", true, -1},
    {"s_hdr", true, 0},
    {"##s_hdrpw", true, 0},
    {"##s_hdrpk", true, 0},
    {"##s_hdrblk", true, -1},
    {"##s_hdrbr", true, -1},
    {"s_uw", true, 0},
    {"s_ref", true, 0},
    {"s_pov", false, 0},
    {"s_palert", false, 0},
    {"##s_pscl", false, 0},
    {"##s_pop", false, 0},
    {"##s_pcrn", false, 0},
    {"##s_ovth", false, 0},
    {"s_hban", false, 0},
    {"s_uchan", false, 0},
    // Controls and audio
    {"s_mnk", true, 0},
    {"b_naim", true, 0},
    {"b_invy", true, 0},
    {"b_mm", true, 0},
    {"b_whl", true, 0},
    {"b_prm", true, 0},
    {"b_act", true, 0},
    {"b_apl", true, 0},
    {"b_kbd", true, 0},
    {"b_ac", true, 0},
    {"##b_gas", true, 0},
    {"b_spr", true, 0},
    {"b_byaw", true, 0},
    {"b_tkl", true, 0},
    {"s_hp", true, 0},
    {"##s_abuf", true, 0},
    {"s_amm", true, 0},
    {"s_hap", true, 0},
    {"s_trg", true, 0},
    {"##s_tstr", true, 0},
    {"s_trmb", true, 0},
    {"s_dsdl", true, 0},
    {"s_tp", true, 0},
    {"##s_dspk", true, 0},
    {"s_btsp", true, 0},
    {"s_prad", true, 0},
    {"##s_dsgn", true, 0},
    {"s_dsl", true, 0},
    {"s_dsf", true, 0},
    {"s_xled", true, 0},
    // Game
    {"s_cr", true, 0},
    {"##s_lang", true, 0},
    {"s_fp", true, 0},
    {"##s_fpfov", true, 0},
    {"s_rain", true, 0},
    {"s_wfix", true, 0},
    {"s_ach", true, 0},
    {"s_acht", true, 0},
    // Launcher
    {"##s_uilang", false, 0},
    {"##s_uiscl", false, 0},
    {"s_amin", false, 0},
    {"s_rwin", false, 1},
    {"s_ptshow", false, 1},
    // Advanced
    {"##s_pw", true, 0},
    {"##s_stcap", false, 0},
    {"s_squiet", false, 1},
    {"s_prep", true, 0},
    {"##s_subw", true, 0},
    {"s_lazyp", true, 0},
    {"s_async", true, 0},
    {"s_lp", true, 0},
    {"s_gpuup", true, 0},
    {"s_dred", true, 0},
    {"s_nomod", true, 0},
    {"##s_cachegb", true, 0},
    {"##s_strb", true, 0},
    {"##s_cardb", true, 0},
    {"##s_kmips", true, 0},
    {"##s_dsgb", true, 0},
    {"s_sm", false, 0},
    {"s_asr", false, 1},
};

}  // namespace

const SettingRowMeta* FindSettingRowMeta(const char* id) {
    if (id == nullptr) return nullptr;
    for (const auto& e : kRowMetaTable) {
        if (std::strcmp(e.id, id) == 0) {
            static thread_local SettingRowMeta out;
            out.id = e.id;
            out.restart = e.restart;
            out.reset_to = e.reset_to;
            return &out;
        }
    }
    return nullptr;
}

bool IsUpscalerModeHighCost(std::string_view mode) {
    return mode == "native" || mode == "quality" || mode == "ultra quality";
}

HardwareInfo ProbeHardwareInfo() {
    HardwareInfo hw;
#if defined(_WIN32)
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    hw.cpu_threads = static_cast<int>(si.dwNumberOfProcessors);
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        hw.ram_bytes = static_cast<unsigned long long>(ms.ullTotalPhys);
    }
    DWORD build = 0;
    char buf[32] = {};
    DWORD size = sizeof(buf);
    static constexpr char kBuildKey[] = R"(SOFTWARE\Microsoft\Windows NT\CurrentVersion)";
    if (RegGetValueA(HKEY_LOCAL_MACHINE, kBuildKey, "CurrentBuildNumber", RRF_RT_REG_SZ,
                     nullptr, buf, &size) == ERROR_SUCCESS) {
        build = static_cast<DWORD>(std::strtoul(buf, nullptr, 10));
    }
    hw.os_build = static_cast<unsigned int>(build);
#else
    const unsigned threads = std::thread::hardware_concurrency();
    hw.cpu_threads = static_cast<int>(threads);
#endif
    return hw;
}

std::string RecommendPresetForHardware(const HardwareInfo& hw) {
    const double gib = 1024.0 * 1024.0 * 1024.0;
    const double ram_gb = static_cast<double>(hw.ram_bytes) / gib;
    const double vram_gb = static_cast<double>(hw.vram_bytes) / gib;
    if (hw.cpu_threads <= 0 && hw.ram_bytes == 0 && hw.vram_bytes == 0) return "balanced";
    std::string tier;
    if (hw.vram_bytes == 0) {
        // No GPU data yet: decide from CPU and RAM only.
        if (hw.cpu_threads > 0 && hw.cpu_threads < 6) return "performance";
        if (hw.ram_bytes > 0 && ram_gb < 12.0) return "performance";
        return "balanced";
    }
    if (vram_gb < 8.0 || (hw.ram_bytes > 0 && ram_gb < 12.0) || (hw.cpu_threads > 0 && hw.cpu_threads < 6)) {
        tier = "max-fps";
    } else if (vram_gb < 10.0 || (hw.ram_bytes > 0 && ram_gb < 16.0)) {
        tier = "performance";
    } else if (vram_gb < 12.0) {
        tier = "balanced";
    } else if (vram_gb < 16.0) {
        tier = "quality";
    } else {
        tier = "max-quality";
    }
    // Pre-24H2 builds (before 26100) step one tier down, never below performance.
    if (hw.os_build != 0 && hw.os_build < 26100) {
        if (tier == "max-quality") tier = "quality";
        else if (tier == "quality") tier = "balanced";
        else if (tier == "balanced") tier = "performance";
    }
    return tier;
}

void ApplyHardwareMatchedPreset(LauncherConfig& cfg, const HardwareInfo& hw) {
    if (hw.gpu_vendor_id == 0x10DE) cfg.compat_upscaler = "dlss";
    else if (hw.gpu_vendor_id == 0x8086) cfg.compat_upscaler = "xess";
    else if (hw.gpu_vendor_id == 0x1002) cfg.compat_upscaler = "fsr";
    ApplyCompatibilityPreset(cfg, RecommendPresetForHardware(hw));
}

}  // namespace lilith
