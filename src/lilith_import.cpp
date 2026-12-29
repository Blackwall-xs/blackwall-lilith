// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_import.hpp"
#include "lilith_compat_ini.hpp"
#include "lilith_json.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace lilith {

namespace {

constexpr std::uintmax_t kMaxConfigBytes = 2ULL * 1024ULL * 1024ULL;
constexpr std::uintmax_t kMaxSaveFileBytes = 64ULL * 1024ULL * 1024ULL;

std::string Trim(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    return std::string(sv);
}

std::string ToLower(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string NormalizeKey(std::string_view key) {
    std::string out;
    out.reserve(key.size());
    for (char c : key) {
        if (c == '-' || c == ' ') out.push_back('_');
        else out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string StripQuotes(std::string_view sv) {
    std::string s = Trim(sv);
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

bool ParseBoolWord(std::string_view sv, bool& out) {
    const std::string l = ToLower(Trim(sv));
    if (l == "1" || l == "true" || l == "on" || l == "yes" || l == "enabled") {
        out = true;
        return true;
    }
    if (l == "0" || l == "false" || l == "off" || l == "no" || l == "disabled") {
        out = false;
        return true;
    }
    return false;
}

bool ParseIntStrict(std::string_view sv, int& out) {
    const std::string s = Trim(sv);
    if (s.empty()) return false;
    try {
        std::size_t idx = 0;
        const int v = std::stoi(s, &idx);
        if (idx != s.size()) return false;
        out = v;
        return true;
    } catch (...) {
        return false;
    }
}

bool ReadTextBounded(const std::filesystem::path& path, std::string& out) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    if (ec || sz > kMaxConfigBytes) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    out.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return out.find('\0') == std::string::npos;
}

bool IsForbiddenCopyExt(std::string_view ext_low) {
    return ext_low == ".exe" || ext_low == ".dll" || ext_low == ".so" || ext_low == ".dylib" ||
           ext_low == ".pdb" || ext_low == ".sys" || ext_low == ".bat" || ext_low == ".cmd" ||
           ext_low == ".ps1" || ext_low == ".sh" || ext_low == ".rpf" || ext_low == ".xvd" ||
           ext_low == ".iso" || ext_low == ".msixvc" || ext_low == ".zip" || ext_low == ".7z" ||
           ext_low == ".dxil" || ext_low == ".dxbc";
}

bool IsHexTitleDir(std::string_view name) {
    if (name.size() != 8) return false;
    for (char c : name) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

bool IsSafeSymlinkFree(const std::filesystem::path& p) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(p, ec);
    if (ec) return false;
    return !std::filesystem::is_symlink(st);
}

void ApplyKeyValue(
    const std::string& raw_key,
    const std::string& raw_val,
    LauncherConfig& cfg,
    int& count) {
    const std::string k = NormalizeKey(Trim(raw_key));
    const std::string v = StripQuotes(raw_val);
    const std::string vl = ToLower(v);
    if (v.empty()) return;

    auto set_str = [&](std::string& dst, const std::string& next) {
        if (!next.empty()) {
            dst = next;
            ++count;
        }
    };
    auto set_bool = [&](bool& dst) {
        bool b = false;
        if (ParseBoolWord(v, b)) {
            dst = b;
            ++count;
        }
    };
    auto set_tri = [&](std::string& dst) {
        if (vl == "auto" || vl == "default") { dst = "auto"; ++count; return; }
        bool b = false;
        if (ParseBoolWord(v, b)) {
            dst = b ? "on" : "off";
            ++count;
        }
    };
    auto set_int = [&](int& dst, int lo, int hi) {
        int iv = 0;
        if (ParseIntStrict(v, iv)) {
            dst = std::clamp(iv, lo, hi);
            ++count;
        }
    };

    if (k == "game_dir" || k == "gamedir" || k == "package_dir" || k == "packagedir" || k == "bwcompat_game_dir") {
        std::filesystem::path gp(v);
        if (gp.is_absolute()) {
            std::string perr;
            if (ValidatePackageDirectory(gp, perr)) set_str(cfg.package_dir, v);
        }
    } else if (k == "save_root" || k == "saveroot") {
        if (std::filesystem::path(v).is_absolute()) set_str(cfg.save_root, v);
    } else if (k == "engine" || k == "bwcompat_engine") {
        if (vl == "native") set_str(cfg.compat_renderer, "native");
        else if (vl == "classic" || vl == "translated") set_str(cfg.compat_renderer, "translated");
        else if (vl == "auto") set_str(cfg.compat_renderer, "auto");
    } else if (k == "compat_renderer") {
        if (vl == "native" || vl == "translated" || vl == "auto") set_str(cfg.compat_renderer, vl);
    } else if (k == "frame_rate" || k == "framerate" || k == "frame_cap" || k == "framecap" ||
               k == "bwcompat_frame_rate" || k == "bwcompat_frame_cap" || k == "blackwall_fcap") {
        if (vl == "off" || vl == "uncapped" || vl == "none") { cfg.frame_cap = -1; ++count; }
        else set_int(cfg.frame_cap, -1, 1000);
    } else if (k == "pipeline_workers" || k == "subrender_workers" || k == "subrenderworkers" ||
               k == "workers" || k == "blackwall_pipeline_workers") {
        set_int(cfg.pipeline_workers, 0, 128);
    } else if (k == "resolution" || k == "bwcompat_resolution" || k == "compat_resolution") {
        if (vl == "auto" || vl == "default") set_str(cfg.compat_resolution, "auto");
        else if (vl.find('x') != std::string::npos) set_str(cfg.compat_resolution, vl);
    } else if (k == "display_mode" || k == "displaymode" || k == "bwcompat_display_mode" || k == "compat_display_mode") {
        if (vl == "borderless" || vl == "fullscreen" || vl == "1") set_str(cfg.compat_display_mode, "borderless");
        else if (vl == "windowed" || vl == "0") set_str(cfg.compat_display_mode, "windowed");
        else if (vl == "auto") set_str(cfg.compat_display_mode, "auto");
    } else if (k == "vsync" || k == "bwcompat_vsync" || k == "compat_vsync") {
        if (vl == "auto") set_str(cfg.compat_vsync, "auto");
        else {
            bool b = false;
            if (ParseBoolWord(v, b)) set_str(cfg.compat_vsync, b ? "1" : "0");
        }
    } else if (k == "hdr" || k == "bwcompat_hdr" || k == "compat_hdr") {
        if (vl == "renodx" || vl == "2") set_str(cfg.compat_hdr, "renodx");
        else if (vl == "on" || vl == "hdr10" || vl == "true" || vl == "1") set_str(cfg.compat_hdr, "on");
        else if (vl == "off" || vl == "false" || vl == "0" || vl == "sdr") set_str(cfg.compat_hdr, "off");
    } else if (k == "hdr_paper_white" || k == "hdrpaperwhite" || k == "bwcompat_hdr_paper_white") {
        set_int(cfg.compat_hdr_paper_white, 0, 500);
    } else if (k == "hdr_peak_nits" || k == "hdrpeaknits" || k == "bwcompat_hdr_peak_nits" || k == "hdr_peak_brightness") {
        set_int(cfg.compat_hdr_peak_nits, 0, 4000);
    } else if (k == "ultrawide" || k == "bwcompat_ultrawide" || k == "compat_ultrawide") {
        set_bool(cfg.compat_ultrawide);
    } else if (k == "upscaler" || k == "bwcompat_upscaler" || k == "compat_upscaler") {
        if (vl == "dlss" || vl == "1") set_str(cfg.compat_upscaler, "dlss");
        else if (vl == "fsr" || vl == "2") set_str(cfg.compat_upscaler, "fsr");
        else if (vl == "xess" || vl == "3") set_str(cfg.compat_upscaler, "xess");
        else if (vl == "off" || vl == "0" || vl == "none" || vl == "taau") set_str(cfg.compat_upscaler, "off");
    } else if (k == "upscaler_mode" || k == "upscalermode" || k == "bwcompat_upscaler_scale" || k == "compat_upscaler_mode") {
        if (vl == "ultra_quality" || vl == "ultra quality") set_str(cfg.compat_upscaler_mode, "ultra quality");
        else if (vl == "ultra_performance" || vl == "ultra performance") set_str(cfg.compat_upscaler_mode, "ultra performance");
        else if (vl == "native" || vl == "dlaa" || vl == "quality" || vl == "balanced" || vl == "performance" || vl == "auto") {
            set_str(cfg.compat_upscaler_mode, vl == "dlaa" ? "native" : vl);
        }
    } else if (k == "upscaler_sharpening" || k == "sharpening" || k == "bwcompat_sharpening" || k == "compat_sharpening") {
        set_str(cfg.compat_sharpening, vl == "1.0" ? "1" : vl);
    } else if (k == "upscaler_sharpener" || k == "sharpener" || k == "bwcompat_sharpener" || k == "compat_sharpener") {
        if (vl == "rcas" || vl == "cas") set_str(cfg.compat_sharpener, vl);
    } else if (k == "frame_generation" || k == "framegeneration" || k == "bwcompat_frame_generation" || k == "compat_frame_generation") {
        if (vl == "off" || vl == "0") set_str(cfg.compat_frame_generation, "off");
        else if (vl == "2x" || vl == "1") set_str(cfg.compat_frame_generation, "2x");
        else if (vl == "3x" || vl == "2") set_str(cfg.compat_frame_generation, "3x");
        else if (vl == "4x" || vl == "3") set_str(cfg.compat_frame_generation, "4x");
    } else if (k == "frame_generator" || k == "framegenerator" || k == "bwcompat_frame_generator" || k == "compat_frame_generator") {
        if (vl == "dlss" || vl == "1") set_str(cfg.compat_frame_generator, "dlss");
        else if (vl == "fsr" || vl == "2") set_str(cfg.compat_frame_generator, "fsr");
        else if (vl == "xess" || vl == "3") set_str(cfg.compat_frame_generator, "xess");
        else if (vl == "auto") set_str(cfg.compat_frame_generator, "auto");
    } else if (k == "reflex" || k == "bwcompat_reflex" || k == "compat_reflex") {
        if (vl == "boost" || vl == "2") set_str(cfg.compat_reflex, "boost");
        else if (vl == "on" || vl == "1" || vl == "true") set_str(cfg.compat_reflex, "on");
        else if (vl == "off" || vl == "0" || vl == "false") set_str(cfg.compat_reflex, "off");
        else if (vl == "auto") set_str(cfg.compat_reflex, "auto");
    } else if (k == "ray_reconstruction" || k == "rayreconstruction" || k == "bwcompat_rr" || k == "compat_ray_reconstruction") {
        if (vl == "force on" || vl == "force_on" || vl == "2") set_str(cfg.compat_ray_reconstruction, "force on");
        else if (vl == "on" || vl == "1" || vl == "true") set_str(cfg.compat_ray_reconstruction, "on");
        else if (vl == "off" || vl == "0" || vl == "false") set_str(cfg.compat_ray_reconstruction, "off");
    } else if (k == "beer_rr" || k == "max_rt" || k == "bwcompat_rr_raw_title" || k == "compat_max_rt") {
        set_bool(cfg.compat_max_rt);
    } else if (k == "texture_detail" || k == "texturedetail" || k == "bwcompat_texture_detail" || k == "compat_texture_detail") {
        if (vl == "full" || vl == "0") set_str(cfg.compat_texture_detail, "full");
        else if (vl == "1" || vl == "1 level down" || vl == "1_level_down") set_str(cfg.compat_texture_detail, "1 level down");
        else if (vl == "2" || vl == "2 levels down" || vl == "2_levels_down") set_str(cfg.compat_texture_detail, "2 levels down");
    } else if (k == "aniso_16" || k == "bwcompat_aniso_16" || k == "compat_aniso_16") {
        set_bool(cfg.compat_aniso_16);
    } else if (k == "full_reflections" || k == "fullreflections" || k == "bwcompat_full_reflections" || k == "compat_full_reflections") {
        set_bool(cfg.compat_full_reflections);
    } else if (k == "draw_scale" || k == "drawscale" || k == "bwcompat_draw_scale" || k == "compat_draw_scale") {
        set_str(cfg.compat_draw_scale, vl);
    } else if (k == "crowd_density" || k == "crowddensity" || k == "bwcompat_crowd_density" || k == "compat_crowd_density") {
        set_str(cfg.compat_crowd_density, vl);
    } else if (k == "traffic_density" || k == "trafficdensity" || k == "bwcompat_traffic_density" || k == "compat_traffic_density") {
        set_str(cfg.compat_traffic_density, vl);
    } else if (k == "depth_of_field" || k == "depthoffield" || k == "bwcompat_depth_of_field" || k == "compat_depth_of_field") {
        set_tri(cfg.compat_depth_of_field);
    } else if (k == "vignette" || k == "bwcompat_vignette" || k == "compat_vignette") {
        set_tri(cfg.compat_vignette);
    } else if (k == "heat_haze" || k == "heathaze" || k == "bwcompat_heat_haze" || k == "compat_heat_haze") {
        set_tri(cfg.compat_heat_haze);
    } else if (k == "yellow_filter" || k == "yellowfilter" || k == "bwcompat_yellow_filter" || k == "compat_yellow_filter") {
        set_str(cfg.compat_yellow_filter, vl);
    } else if (k == "rain_fix" || k == "rainfix" || k == "bwcompat_rain_fix" || k == "compat_rain_fix") {
        set_tri(cfg.compat_rain_fix);
    } else if (k == "first_person" || k == "firstperson" || k == "bwcompat_first_person" || k == "compat_first_person") {
        set_bool(cfg.compat_first_person);
    } else if (k == "async_compute" || k == "asynccompute" || k == "bwcompat_async_compute" || k == "compat_async_compute") {
        set_tri(cfg.compat_async_compute);
    } else if (k == "large_pages" || k == "largepages" || k == "bwcompat_large_pages" || k == "compat_large_pages") {
        set_bool(cfg.compat_large_pages);
    } else if (k == "cache_max_gb" || k == "cachemaxgb" || k == "bwcompat_cache_max_gb" || k == "compat_cache_max_gb") {
        set_int(cfg.compat_cache_max_gb, 0, 200);
    } else if (k == "audio_headphones" || k == "bwcompat_audio_headphones" || k == "compat_audio_headphones") {
        if (vl == "auto") set_str(cfg.compat_audio_headphones, "auto");
        else if (vl == "1" || vl == "headphones" || vl == "true") set_str(cfg.compat_audio_headphones, "1");
        else if (vl == "0" || vl == "speakers" || vl == "false") set_str(cfg.compat_audio_headphones, "0");
    } else if (k == "ds_haptics" || k == "dshaptics" || k == "bwcompat_ds_haptics" || k == "compat_ds_haptics") {
        set_tri(cfg.compat_ds_haptics);
    } else if (k == "ds_triggers" || k == "dstriggers" || k == "bwcompat_ds_triggers" || k == "compat_ds_triggers") {
        set_tri(cfg.compat_ds_triggers);
    } else if (k == "ds_touchpad" || k == "dstouchpad" || k == "bwcompat_ds_touchpad" || k == "compat_ds_touchpad") {
        set_tri(cfg.compat_ds_touchpad);
    } else if (k == "console" || k == "console_profile" || k == "bwcompat_console" || k == "compat_console") {
        if (vl == "series-s" || vl == "series s" || vl == "seriess" || vl == "s") set_str(cfg.compat_console, "series-s");
        else if (vl == "series-x" || vl == "series x" || vl == "seriesx" || vl == "x") set_str(cfg.compat_console, "series-x");
    } else if (k == "allow_tearing" || k == "tearing" || k == "bwcompat_no_tearing" || k == "compat_allow_tearing") {
        set_tri(cfg.compat_allow_tearing);
    } else if (k == "hdr_black_level" || k == "hdrblacklevel" || k == "black_level" || k == "compat_hdr_black_level") {
        set_int(cfg.compat_hdr_black_level, -1, 100);
    } else if (k == "hdr_brightness" || k == "hdrbrightness" || k == "compat_hdr_brightness") {
        set_int(cfg.compat_hdr_brightness, -1, 100);
    } else if (k == "gamma" || k == "compat_gamma") {
        set_int(cfg.compat_gamma, -1, 30);
    } else if (k == "smooth_frame_pacing" || k == "frame_pacing" || k == "bwcompat_smooth_frame_pacing" || k == "compat_smooth_frame_pacing") {
        set_tri(cfg.compat_smooth_frame_pacing);
    } else if (k == "perf_alerts" || k == "perfalerts" || k == "compat_perf_alerts") {
        if (vl == "always" || vl == "on" || vl == "1") set_str(cfg.compat_perf_alerts, "always");
        else if (vl == "off" || vl == "0") set_str(cfg.compat_perf_alerts, "off");
        else if (vl == "auto") set_str(cfg.compat_perf_alerts, "auto");
    } else if (k == "panel_scale" || k == "overlay_scale" || k == "bwcompat_panel_scale" || k == "compat_panel_scale") {
        set_str(cfg.compat_panel_scale, vl);
    } else if (k == "panel_opacity" || k == "overlay_opacity" || k == "bwcompat_panel_opacity" || k == "compat_panel_opacity") {
        set_str(cfg.compat_panel_opacity, vl);
    } else if (k == "panel_corner" || k == "overlay_corner" || k == "overlay_position" || k == "bwcompat_panel_corner" || k == "compat_panel_corner") {
        set_str(cfg.compat_panel_corner, vl);
    } else if (k == "overlay_theme" || k == "theme" || k == "menu_theme" || k == "bwcompat_overlay_theme" || k == "compat_overlay_theme") {
        if (vl == "blackwall" || vl == "ember" || vl == "obsidian" || vl == "paper" ||
            vl == "zinc" || vl == "chalk" || vl == "ink" || vl == "dusk") {
            set_str(cfg.compat_overlay_theme, vl == "dusk" ? "sunset" : vl);
        }
    } else if (k == "hide_pipeline_banner" || k == "bwcompat_hide_pipeline_banner" || k == "compat_hide_pipeline_banner") {
        set_bool(cfg.compat_hide_pipeline_banner);
    } else if (k == "perf_overlay" || k == "show_fps" || k == "bwcompat_perf_overlay" || k == "compat_perf_overlay") {
        set_bool(cfg.compat_perf_overlay);
    } else if (k == "game_language" || k == "bwcompat_game_language" || k == "compat_game_language") {
        set_str(cfg.compat_game_language, v);
    } else if (k == "dlss_preset" || k == "bwcompat_dlss_preset" || k == "compat_dlss_preset") {
        set_str(cfg.compat_dlss_preset, vl);
    } else if (k == "rr_preset" || k == "bwcompat_dlss_rr_preset" || k == "compat_rr_preset") {
        set_str(cfg.compat_rr_preset, vl);
    } else if (k == "rr_mode" || k == "rr_scale" || k == "bwcompat_dlss_rr_scale" || k == "compat_rr_mode") {
        set_str(cfg.compat_rr_mode, vl);
    } else if (k == "dlss_int8" || k == "bwcompat_dlss_int8" || k == "compat_dlss_int8") {
        set_str(cfg.compat_dlss_int8, vl);
    } else if (k == "dlss_int8_fg_engine" || k == "bwcompat_dlss_int8_fg_engine" || k == "compat_dlss_int8_fg_engine") {
        if (vl == "dlss" || vl == "xess") set_str(cfg.compat_dlss_int8_fg_engine, vl);
    } else if (k == "frame_warp" || k == "framewarp" || k == "compat_frame_warp") {
        set_bool(cfg.compat_frame_warp);
    } else if (k == "frame_warp_reach" || k == "bwcompat_frame_warp_max_deg" || k == "compat_frame_warp_reach") {
        set_str(cfg.compat_frame_warp_reach, v);
    } else if (k == "neural_rendering" || k == "bwcompat_neural_rendering" || k == "compat_neural_rendering") {
        if (vl == "force on" || vl == "force_on" || vl == "2") set_str(cfg.compat_neural_rendering, "force on");
        else if (vl == "on" || vl == "1" || vl == "true") set_str(cfg.compat_neural_rendering, "on");
        else if (vl == "off" || vl == "0" || vl == "false") set_str(cfg.compat_neural_rendering, "off");
    } else if (k == "nr_scale" || k == "compat_nr_scale") {
        set_str(cfg.compat_nr_scale, v);
    } else if (k == "nr_intensity" || k == "compat_nr_intensity") {
        set_str(cfg.compat_nr_intensity, v);
    } else if (k == "nr_structure" || k == "compat_nr_structure") {
        set_str(cfg.compat_nr_structure, v);
    } else if (k == "nr_tone" || k == "compat_nr_tone") {
        set_str(cfg.compat_nr_tone, v);
    } else if (k == "nr_skin" || k == "compat_nr_skin") {
        set_str(cfg.compat_nr_skin, vl);
    } else if (k == "exposure" || k == "compat_exposure") {
        set_str(cfg.compat_exposure, v);
    } else if (k == "aim_vignette" || k == "compat_aim_vignette") {
        set_tri(cfg.compat_aim_vignette);
    } else if (k == "dark_edges" || k == "compat_dark_edges") {
        set_tri(cfg.compat_dark_edges);
    } else if (k == "weather_fix" || k == "bwcompat_weather_fix" || k == "compat_weather_fix") {
        set_tri(cfg.compat_weather_fix);
    } else if (k == "shadow_fix" || k == "compat_shadow_fix") {
        set_bool(cfg.compat_shadow_fix);
    } else if (k == "amd_foliage_fix" || k == "compat_amd_foliage_fix") {
        set_bool(cfg.compat_amd_foliage_fix);
    } else if (k == "steady_light" || k == "compat_steady_light") {
        set_bool(cfg.compat_steady_light);
    } else if (k == "first_person_fov" || k == "fp_fov" || k == "compat_first_person_fov") {
        set_int(cfg.compat_first_person_fov, 0, 120);
    } else if (k == "scaling_mode" || k == "compat_scaling_mode") {
        set_str(cfg.compat_scaling_mode, vl);
    } else if (k == "taa" || k == "compat_taa") {
        set_str(cfg.compat_taa, vl);
    } else if (k == "allow_taa_off" || k == "bwcompat_allow_taa_off" || k == "compat_allow_taa_off") {
        set_tri(cfg.compat_allow_taa_off);
    } else if (k == "motion_blur" || k == "compat_motion_blur") {
        set_tri(cfg.compat_motion_blur);
    } else if (k == "motion_blur_limit" || k == "compat_motion_blur_limit") {
        set_str(cfg.compat_motion_blur_limit, v);
    } else if (k == "motion_blur_scale" || k == "compat_motion_blur_scale") {
        set_str(cfg.compat_motion_blur_scale, v);
    } else if (k == "sync_interval" || k == "compat_sync_interval") {
        set_int(cfg.compat_sync_interval, 0, 4);
    } else if (k == "tree_tessellation" || k == "bwcompat_tree_tessellation_allow" || k == "compat_tree_tessellation") {
        set_tri(cfg.compat_tree_tessellation);
    } else if (k == "lazy_pipelines" || k == "bwcompat_lazy_pipelines" || k == "compat_lazy_pipelines") {
        set_tri(cfg.compat_lazy_pipelines);
    } else if (k == "prepare_mode" || k == "compat_prepare_mode") {
        if (vl == "full" || vl == "balanced" || vl == "fast") set_str(cfg.compat_prepare_mode, vl);
    } else if (k == "dred" || k == "bwcompat_d3d12_dred" || k == "compat_dred") {
        if (vl == "hw" || vl == "hardware") set_str(cfg.compat_dred, "hw");
        else if (vl == "1" || vl == "on" || vl == "true" || vl == "standard") set_str(cfg.compat_dred, "1");
        else if (vl == "off" || vl == "0" || vl == "false") set_str(cfg.compat_dred, "off");
    } else if (k == "mip_bias" || k == "bwcompat_mip_bias" || k == "compat_mip_bias") {
        set_str(cfg.compat_mip_bias, v);
    } else if (k == "no_mods" || k == "bwcompat_no_mods" || k == "compat_no_mods") {
        set_bool(cfg.compat_no_mods);
    } else if (k == "stream_budget_mb" || k == "compat_stream_budget_mb") {
        set_int(cfg.compat_stream_budget_mb, 0, 65536);
    } else if (k == "card_budget_mb" || k == "compat_card_budget_mb") {
        set_int(cfg.compat_card_budget_mb, 0, 65536);
    } else if (k == "kept_mips_mb" || k == "bwcompat_kept_mips_mb" || k == "compat_kept_mips_mb") {
        set_int(cfg.compat_kept_mips_mb, 0, 16384);
    } else if (k == "dstorage_cache_gb" || k == "bwcompat_dstorage_cache_gb" || k == "compat_dstorage_cache_gb") {
        set_int(cfg.compat_dstorage_cache_gb, 0, 200);
    } else if (k == "audio_buffer_ms" || k == "bwcompat_audio_buffer_ms" || k == "compat_audio_buffer_ms") {
        set_int(cfg.compat_audio_buffer_ms, 0, 200);
    } else if (k == "audio_mmcss" || k == "bwcompat_audio_mmcss" || k == "compat_audio_mmcss") {
        set_tri(cfg.compat_audio_mmcss);
    } else if (k == "mnk" || k == "bwcompat_mnk" || k == "compat_mnk") {
        set_tri(cfg.compat_mnk);
    } else if (k == "ds_trigger_strength" || k == "bwcompat_ds_trigger_strength" || k == "compat_ds_trigger_strength") {
        set_str(cfg.compat_ds_trigger_strength, vl);
    } else if (k == "ds_trigger_rumble" || k == "bwcompat_ds_trigger_rumble" || k == "compat_ds_trigger_rumble") {
        set_tri(cfg.compat_ds_trigger_rumble);
    } else if (k == "ds_sdl" || k == "bwcompat_ds_sdl" || k == "compat_ds_sdl") {
        set_tri(cfg.compat_ds_sdl);
    } else if (k == "ds_speaker" || k == "bwcompat_ds_speaker" || k == "compat_ds_speaker") {
        set_str(cfg.compat_ds_speaker, vl);
    } else if (k == "ds_bt_speaker" || k == "bwcompat_ds_bt_speaker" || k == "compat_ds_bt_speaker") {
        set_tri(cfg.compat_ds_bt_speaker);
    } else if (k == "ds_police_radio" || k == "bwcompat_ds_police_radio" || k == "compat_ds_police_radio") {
        set_tri(cfg.compat_ds_police_radio);
    } else if (k == "ds_speaker_gain_db" || k == "bwcompat_ds_speaker_gain_db" || k == "compat_ds_speaker_gain_db") {
        set_int(cfg.compat_ds_speaker_gain_db, -12, 12);
    } else if (k == "ds_lightbar" || k == "bwcompat_ds_lightbar" || k == "compat_ds_lightbar") {
        set_str(cfg.compat_ds_lightbar, vl);
    } else if (k == "ds_ps5_feel" || k == "compat_ds_ps5_feel") {
        set_tri(cfg.compat_ds_ps5_feel);
    } else if (k == "xbox_led" || k == "bwcompat_xbox_led" || k == "compat_xbox_led") {
        set_str(cfg.compat_xbox_led, vl);
    } else if (k == "achievements" || k == "bwcompat_achievements" || k == "compat_achievements") {
        set_tri(cfg.compat_achievements);
    } else if (k == "achievement_toasts" || k == "bwcompat_achievement_toasts" || k == "compat_achievement_toasts") {
        set_tri(cfg.compat_achievement_toasts);
    } else if (k == "fsr_path" || k == "bwcompat_fsr_path" || k == "compat_fsr_path") {
        if (std::filesystem::path(v).is_absolute()) set_str(cfg.compat_fsr_path, v);
    } else if (k == "xess_path" || k == "bwcompat_xess_path" || k == "compat_xess_path") {
        if (std::filesystem::path(v).is_absolute()) set_str(cfg.compat_xess_path, v);
    } else if (k == "dlss_path" || k == "bwcompat_dlss_path" || k == "compat_dlss_path") {
        if (std::filesystem::path(v).is_absolute()) set_str(cfg.compat_dlss_path, v);
    } else if (k == "mfg_unlocker" || k == "bwcompat_mfg_unlocker" || k == "compat_mfg_unlocker") {
        if (std::filesystem::path(v).is_absolute()) set_str(cfg.compat_mfg_unlocker, v);
    } else if (k == "shader_replace" || k == "bwcompat_shader_replace" || k == "compat_shader_replace") {
        if (std::filesystem::path(v).is_absolute()) set_str(cfg.compat_shader_replace, v);
    } else if (k == "ui_scale" || k == "compat_ui_scale") {
        set_str(cfg.compat_ui_scale, vl);
    } else if (k == "auto_minimize" || k == "compat_auto_minimize") {
        set_bool(cfg.compat_auto_minimize);
    } else if (k == "remember_window" || k == "compat_remember_window") {
        set_bool(cfg.compat_remember_window);
    }
}

void ParseIniContent(const std::string& text, LauncherConfig& cfg, int& count) {
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string t = Trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';' || t[0] == '[') continue;
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        ApplyKeyValue(t.substr(0, eq), t.substr(eq + 1), cfg, count);
    }
}

std::string JsonScalarToString(const json::Value& v) {
    if (v.IsString()) return v.string_val;
    if (v.IsBool()) return v.bool_val ? "true" : "false";
    if (v.IsInt()) return std::to_string(v.int_val);
    if (v.type == json::Type::kDouble) {
        std::ostringstream oss;
        oss << v.double_val;
        return oss.str();
    }
    return {};
}

void ParseJsonObject(const json::Value& obj, LauncherConfig& cfg, int& count, int depth = 0) {
    if (!obj.IsObject() || depth > 3) return;
    for (const auto& kv : obj.object_val) {
        const std::string nk = NormalizeKey(kv.first);
        if (kv.second.IsObject()) {
            if (nk == "paths" || nk == "options" || nk == "settings" || nk == "launch" ||
                nk == "env" || nk == "environment" || nk == "graphics" || nk == "display" ||
                nk == "video" || nk == "rendering" || nk == "overlay" || nk == "ui" ||
                nk == "audio" || nk == "input" || nk == "controls" || nk == "controller" ||
                nk == "advanced" || nk == "compat" || nk == "compatibility" || nk == "launcher") {
                ParseJsonObject(kv.second, cfg, count, depth + 1);
            }
        } else if (kv.second.IsArray() && nk == "profiles") {
            // Handled separately when saving named profile snapshots.
        } else {
            const std::string sval = JsonScalarToString(kv.second);
            if (!sval.empty()) ApplyKeyValue(kv.first, sval, cfg, count);
        }
    }
}

void CopySafeDataTree(
    const std::filesystem::path& src_root,
    const std::filesystem::path& dst_root,
    int& copied,
    int& skipped,
    int depth = 0) {
    if (depth > 5 || !IsSafeSymlinkFree(src_root)) return;
    std::error_code ec;
    std::filesystem::create_directories(dst_root, ec);
    for (const auto& entry : std::filesystem::directory_iterator(src_root, ec)) {
        if (ec) break;
        const auto ep = entry.path();
        if (!IsSafeSymlinkFree(ep)) {
            ++skipped;
            continue;
        }
        const std::string name = ep.filename().string();
        if (entry.is_directory(ec)) {
            if (ToLower(name) == "cache" || ToLower(name) == "logs" || ToLower(name) == "shader-replace" ||
                ToLower(name) == "d3d12" || ToLower(name) == "target" || ToLower(name) == "node_modules") {
                continue;
            }
            CopySafeDataTree(ep, dst_root / name, copied, skipped, depth + 1);
        } else if (entry.is_regular_file(ec)) {
            const std::string ext_low = ToLower(ep.extension().string());
            if (IsForbiddenCopyExt(ext_low)) {
                ++skipped;
                continue;
            }
            const auto fsz = std::filesystem::file_size(ep, ec);
            if (ec || fsz > kMaxSaveFileBytes) {
                ++skipped;
                continue;
            }
            const auto dst_file = dst_root / name;
            if (std::filesystem::exists(dst_file, ec)) {
                ++skipped;
                continue;
            }
            std::filesystem::copy_file(ep, dst_file, std::filesystem::copy_options::skip_existing, ec);
            if (!ec) ++copied;
            else ++skipped;
        }
    }
}

void SaveImportedProfileSnapshot(
    const std::filesystem::path& target_data_root,
    const std::string& raw_name,
    const std::string& content,
    int& profiles_imported) {
    std::string safe;
    for (char c : raw_name) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') safe.push_back(c);
        else if (c == ' ') safe.push_back('-');
    }
    if (safe.empty()) safe = "imported-" + std::to_string(profiles_imported + 1);
    std::string werr;
    const auto dst = target_data_root / "profiles" / "imported" / (safe + ".json");
    if (AtomicWriteFile(dst, content, werr)) {
        ++profiles_imported;
    }
}

}  // namespace

ImportSummary ImportFromLauncherDirectory(
    const std::filesystem::path& source_dir,
    LauncherConfig& cfg_inout,
    const std::filesystem::path& target_data_root) {
    ImportSummary sum;
    if (source_dir.empty() || !source_dir.is_absolute()) {
        sum.error = "Source folder must be an absolute path.";
        return sum;
    }
    std::error_code ec;
    if (!std::filesystem::exists(source_dir, ec) || !std::filesystem::is_directory(source_dir, ec)) {
        sum.error = "Source folder does not exist: " + source_dir.string();
        return sum;
    }
    if (!IsSafeSymlinkFree(source_dir)) {
        sum.error = "Source folder cannot be a symlink.";
        return sum;
    }

    LauncherConfig working = cfg_inout;
    const std::filesystem::path compat_data_dst =
        EngineProfileDir(target_data_root, "compatibility") / "data";

    auto scan_dir = [&](const std::filesystem::path& dir, auto&& self, int depth) -> void {
        if (depth > 3 || !IsSafeSymlinkFree(dir)) return;
        std::error_code dec;
        for (const auto& entry : std::filesystem::directory_iterator(dir, dec)) {
            if (dec) break;
            const auto ep = entry.path();
            if (!IsSafeSymlinkFree(ep)) {
                ++sum.files_skipped;
                continue;
            }
            const std::string name_low = ToLower(ep.filename().string());
            if (entry.is_directory(dec)) {
                if (name_low == "cache" || name_low == "logs" || name_low == "shader-replace" ||
                    name_low == "d3d12" || name_low == "dlss" || name_low == "fsr" ||
                    name_low == "streamline" || name_low == "target" || name_low == "node_modules") {
                    continue;
                }
                if (name_low == "data" || name_low == "saves" || name_low == "save" ||
                    name_low == "savegames" || name_low == "userdata" || name_low == "xgs") {
                    CopySafeDataTree(ep, compat_data_dst, sum.files_copied, sum.files_skipped);
                } else if (IsHexTitleDir(name_low)) {
                    CopySafeDataTree(ep, compat_data_dst / ep.filename(), sum.files_copied, sum.files_skipped);
                }
                self(ep, self, depth + 1);
            } else if (entry.is_regular_file(dec)) {
                const std::string ext_low = ToLower(ep.extension().string());
                if (name_low == "bindings.ini") {
                    std::filesystem::create_directories(compat_data_dst, dec);
                    const auto dst_b = compat_data_dst / "bindings.ini";
                    if (!std::filesystem::exists(dst_b, dec)) {
                        std::filesystem::copy_file(ep, dst_b, std::filesystem::copy_options::skip_existing, dec);
                        if (!dec) {
                            ++sum.files_copied;
                            sum.sources_read.push_back(ep.string());
                        }
                    }
                } else if (name_low == "settings.ini" || name_low == "menu_style.ini" || name_low == "overlay.ini") {
                    std::string text;
                    if (ReadTextBounded(ep, text)) {
                        ParseIniContent(text, working, sum.settings_imported);
                        sum.sources_read.push_back(ep.string());
                    }
                } else if (ext_low == ".sav") {
                    std::filesystem::create_directories(compat_data_dst, dec);
                    const auto dst_s = compat_data_dst / ep.filename();
                    if (!std::filesystem::exists(dst_s, dec)) {
                        std::filesystem::copy_file(ep, dst_s, std::filesystem::copy_options::skip_existing, dec);
                        if (!dec) ++sum.files_copied;
                        else ++sum.files_skipped;
                    } else {
                        ++sum.files_skipped;
                    }
                } else if (ext_low == ".json" &&
                           (name_low == "config.json" || name_low == "settings.json" ||
                            name_low == "launcher.json" || name_low == "profile.json" ||
                            name_low == "state.json" || name_low == "preferences.json" ||
                            name_low == "lilith_config.json" ||
                            ToLower(dir.filename().string()) == "profiles" ||
                            ToLower(dir.filename().string()) == "compat-profiles")) {
                    std::string text;
                    if (ReadTextBounded(ep, text)) {
                        json::Value val;
                        std::string perr;
                        if (json::Parse(text, val, perr) && val.IsObject()) {
                            LauncherConfig prof_cfg = working;
                            int prof_set = 0;
                            ParseJsonObject(val, prof_cfg, prof_set);
                            sum.settings_imported += prof_set;
                            working = prof_cfg;
                            sum.sources_read.push_back(ep.string());
                            const std::string pdir_low = ToLower(dir.filename().string());
                            if (pdir_low == "profiles" || pdir_low == "compat-profiles") {
                                std::string perr_s;
                                SaveNamedProfile(target_data_root, ep.stem().string(), prof_cfg, perr_s);
                                SaveImportedProfileSnapshot(
                                    target_data_root, ep.stem().string(), text, sum.profiles_imported);
                            }
                            if (const json::Value* arr = val.Find("profiles"); arr != nullptr && arr->IsArray()) {
                                for (std::size_t i = 0; i < arr->array_val.size(); ++i) {
                                    const auto& pval = arr->array_val[i];
                                    if (!pval.IsObject()) continue;
                                    std::string pname = "profile-" + std::to_string(i + 1);
                                    if (const json::Value* nv = pval.Find("name"); nv != nullptr && nv->IsString()) {
                                        pname = nv->string_val;
                                    }
                                    LauncherConfig item_cfg = working;
                                    int item_set = 0;
                                    ParseJsonObject(pval, item_cfg, item_set);
                                    std::string perr_s;
                                    SaveNamedProfile(target_data_root, pname, item_cfg, perr_s);
                                    SaveImportedProfileSnapshot(
                                        target_data_root, pname, json::Serialize(pval, 2), sum.profiles_imported);
                                }
                            }
                        }
                    }
                }
            }
        }
    };

    scan_dir(source_dir, scan_dir, 0);

    // Clamp and validate everything we parsed via the canonical schema loader.
    const ConfigLoadResult normalized = LoadConfigFromString(SerializeConfig(working));
    if (!normalized.ok) {
        sum.error = "Imported settings failed validation: " + normalized.error;
        return sum;
    }

    if (sum.sources_read.empty() && sum.files_copied == 0) {
        sum.ok = false;
        sum.error = "No compatible config, profile, or save files found in selected folder.";
        return sum;
    }

    cfg_inout = normalized.config;
    sum.ok = true;
    std::ostringstream oss;
    oss << "Imported " << sum.settings_imported << " settings, "
        << sum.profiles_imported << " profile(s), "
        << sum.files_copied << " data file(s)";
    if (sum.files_skipped > 0) oss << " (" << sum.files_skipped << " skipped)";
    oss << ".";
    sum.message = oss.str();
    return sum;
}

}  // namespace lilith
