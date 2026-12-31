// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_compat_ini.hpp"
#include "lilith_json.hpp"
#include "lilith_multiplayer.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")
#endif

namespace lilith {

namespace {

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

bool EndsWithCaseInsensitive(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    return ToLower(s.substr(s.size() - suffix.size())) == ToLower(suffix);
}

std::string SanitizeProfileName(std::string_view name) {
    std::string out;
    for (char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == ' ') {
            out.push_back(c);
        }
    }
    return Trim(out);
}

std::pair<int, int> ParseResolution(std::string_view res) {
    int width = 0;
    int height = 0;
    if (ParseCompatResolution(res, width, height)) return {width, height};
    return {1920, 1080};
}

std::pair<double, double> UpscalerScaleRatio(std::string_view mode) {
    if (mode == "ultra performance") return {1.0, 3.0};
    if (mode == "performance") return {1.0, 2.0};
    if (mode == "balanced") return {58.0, 100.0};
    if (mode == "quality") return {2.0, 3.0};
    if (mode == "ultra quality") return {77.0, 100.0};
    if (mode == "native") return {1.0, 1.0};
    return {2.0, 3.0};
}

#if defined(_WIN32)
std::vector<int> ParseSemver(std::string_view tag) {
    if (!tag.empty() && (tag.front() == 'v' || tag.front() == 'V')) {
        tag.remove_prefix(1);
    }
    std::vector<int> parts;
    std::size_t pos = 0;
    while (pos < tag.size() && parts.size() < 4) {
        int val = 0;
        bool any = false;
        while (pos < tag.size() && std::isdigit(static_cast<unsigned char>(tag[pos]))) {
            val = val * 10 + (tag[pos] - '0');
            ++pos;
            any = true;
        }
        if (!any) break;
        parts.push_back(val);
        if (pos < tag.size() && tag[pos] == '.') ++pos;
        else break;
    }
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

bool IsVersionNewer(std::string_view candidate, std::string_view current) {
    const auto a = ParseSemver(candidate);
    const auto b = ParseSemver(current);
    for (std::size_t i = 0; i < 3; ++i) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return false;
}
#endif

std::string MakeTimestampSlug() {
    const std::time_t now = std::time(nullptr);
    std::tm tm_buf{};
#if defined(_WIN32)
    gmtime_s(&tm_buf, &now);
#else
    gmtime_r(&now, &tm_buf);
#endif
    char out[80];
    std::snprintf(out, sizeof(out), "%04d%02d%02dT%02d%02d%02dZ",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
    return out;
}

}  // namespace

std::vector<IniEntry> ReadIniFile(const std::filesystem::path& path) {
    std::vector<IniEntry> out;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return out;
    std::string line;
    std::string section;
    bool first = true;
    while (std::getline(ifs, line)) {
        if (first && line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        first = false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = Trim(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            section = ToLower(Trim(std::string_view(t).substr(1, t.size() - 2)));
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = Trim(std::string_view(t).substr(0, eq));
        std::string val = t.substr(eq + 1);
        const std::size_t semi = val.find(';');
        if (semi != std::string::npos) val.resize(semi);
        out.push_back({section, key, Trim(val)});
    }
    return out;
}

bool UpdateIniFileAtomic(
    const std::filesystem::path& path,
    const std::vector<IniEntry>& updates,
    std::string& error_out) {
    std::vector<std::string> lines;
    {
        std::ifstream ifs(path, std::ios::binary);
        if (ifs.is_open()) {
            std::string line;
            bool first = true;
            while (std::getline(ifs, line)) {
                if (first && line.size() >= 3 &&
                    static_cast<unsigned char>(line[0]) == 0xEF &&
                    static_cast<unsigned char>(line[1]) == 0xBB &&
                    static_cast<unsigned char>(line[2]) == 0xBF) {
                    line.erase(0, 3);
                }
                first = false;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                lines.push_back(std::move(line));
            }
        }
    }

    std::vector<bool> applied(updates.size(), false);
    std::string cur_section;
    for (std::string& line : lines) {
        const std::string t = Trim(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            cur_section = ToLower(Trim(std::string_view(t).substr(1, t.size() - 2)));
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string key_low = ToLower(Trim(std::string_view(t).substr(0, eq)));
        for (std::size_t i = 0; i < updates.size(); ++i) {
            if (applied[i]) continue;
            if (ToLower(updates[i].section) == cur_section && ToLower(updates[i].key) == key_low) {
                if (updates[i].value.empty()) {
                    line = "; " + updates[i].key + " = default";
                } else {
                    line = updates[i].key + " = " + updates[i].value;
                }
                applied[i] = true;
            }
        }
    }

    // Append missing keys grouped by section.
    std::map<std::string, std::vector<std::size_t>> missing_by_sec;
    for (std::size_t i = 0; i < updates.size(); ++i) {
        if (!applied[i] && !updates[i].value.empty()) {
            missing_by_sec[ToLower(updates[i].section)].push_back(i);
        }
    }
    for (const auto& [sec, idxs] : missing_by_sec) {
        if (!sec.empty()) {
            std::size_t insert_at = lines.size();
            bool found_sec = false;
            for (std::size_t li = 0; li < lines.size(); ++li) {
                const std::string t = Trim(lines[li]);
                if (t.size() >= 2 && t.front() == '[' && t.back() == ']') {
                    const std::string name = ToLower(Trim(std::string_view(t).substr(1, t.size() - 2)));
                    if (found_sec) {
                        insert_at = li;
                        break;
                    }
                    if (name == sec) {
                        found_sec = true;
                        insert_at = lines.size();
                    }
                }
            }
            if (!found_sec) {
                if (!lines.empty() && !lines.back().empty()) lines.push_back("");
                lines.push_back("[" + sec + "]");
                for (std::size_t i : idxs) {
                    lines.push_back(updates[i].key + " = " + updates[i].value);
                }
            } else {
                std::vector<std::string> to_add;
                for (std::size_t i : idxs) {
                    to_add.push_back(updates[i].key + " = " + updates[i].value);
                }
                lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insert_at), to_add.begin(), to_add.end());
            }
        } else {
            for (std::size_t i : idxs) {
                lines.push_back(updates[i].key + " = " + updates[i].value);
            }
        }
    }

    std::ostringstream oss;
    for (const std::string& l : lines) oss << l << "\n";
    return AtomicWriteFile(path, oss.str(), error_out);
}

const std::vector<std::pair<std::string, std::string>>& GetProDetailOverrides() {
    static const std::vector<std::pair<std::string, std::string>> kPro = {
        {"bvh_quality", "ultra"},
        {"rt_directional_shadows", "low"},
        {"rt_lod_light_shadows", "on"},
        {"rt_dynamic_shadows", "on"},
        {"global_illumination_quality", "high"},
        {"reflection_quality", "high"},
        {"mirror_quality", "high"},
        {"directional_shadow_quality", "high"},
        {"local_shadow_quality", "high"},
        {"shadow_soft_shadows", "high"},
        {"directional_screen_space_shadow_quality", "2"},
        {"lighting_quality", "high"},
        {"particle_quality", "high"},
        {"subsurface_scatter_quality", "high"},
        {"tessellation", "high"},
        {"texture_quality", "high"},
        {"volumetrics_quality", "medium"},
        {"water_quality", "high"},
        {"async_compute_enabled", "on"},
        {"damage_models_enabled", "on"},
        {"decal_quality", "high"},
        {"deepsurface_quality", "high"},
        {"fur_display_quality", "high"},
        {"hair_gpu_memory_budget", "high"},
        {"hair_simulation_quality", "high"},
        {"texture_streaming_quality", "medium"},
        {"ped_max_texture_quality", "high"},
        {"ped_prop_max_texture_quality", "high"},
        {"pom_quality", "high"},
        {"shadow_alpha_shadow_quality", "high"},
        {"shadow_alpha_tinted_shadows", "on"},
        {"shadow_grass_shadows", "high"},
        {"shadow_long_shadows", "on"},
        {"shadow_particle_shadows", "on"},
        {"tree_tessellation_enabled", "off"},
        {"vehicle_max_texture_quality", "ultra"},
        {"vehicle_hd_count", "2"},
        {"volumetrics_lighting_quality", "medium"},
        {"water_lighting_quality", "high"},
        {"water_simulation_quality", "high"},
        {"water_surface_wave_sim_quality", "high"},
        {"weapon_max_texture_quality", "medium"},
        {"map_msaa", "on"},
        {"vrs_enabled", "on"},
        {"timecycle_quality", "medium"},
    };
    return kPro;
}

const std::vector<std::pair<std::string, std::string>>& GetPs5ProRtOverrides() {
    static const std::vector<std::pair<std::string, std::string>> kRt = [] {
        auto overrides = GetProDetailOverrides();
        auto set = [&](const char* key, const char* value) {
            for (auto& kv : overrides) {
                if (kv.first == key) {
                    kv.second = value;
                    return;
                }
            }
            overrides.emplace_back(key, value);
        };
        set("rt_directional_shadows", "high");
        set("rt_local_shadows", "high");
        set("directional_shadow_quality", "low");
        set("local_shadow_quality", "low");
        return overrides;
    }();
    return kRt;
}

namespace {

std::string ToUpperAsciiLocal(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

bool IsHex8String(std::string_view name) {
    if (name.size() != 8) return false;
    for (char c : name) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

std::string ExtractTitleIdFromManifest(const std::filesystem::path& package_dir) {
    if (package_dir.empty()) return {};
    const std::filesystem::path manifest = package_dir / "MicrosoftGame.config";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(manifest, ec) || ec) return {};
    std::ifstream in(manifest, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string xml = ss.str();
    const std::string open_tag = "<TitleId>";
    const std::string close_tag = "</TitleId>";
    const std::size_t a = xml.find(open_tag);
    if (a == std::string::npos) return {};
    const std::size_t start = a + open_tag.size();
    const std::size_t b = xml.find(close_tag, start);
    if (b == std::string::npos) return {};
    const std::string tid = Trim(std::string_view(xml).substr(start, b - start));
    if (!IsHex8String(tid)) return {};
    return ToUpperAsciiLocal(tid);
}

bool ParseStrictInt(std::string_view sv, int& out) {
    const std::string t = Trim(sv);
    if (t.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0') return false;
    out = static_cast<int>(v);
    return true;
}

bool IsIniDefault(std::string_view v) {
    const std::string low = ToLower(Trim(v));
    return low.empty() || low == "default";
}

}  // namespace

std::filesystem::path ResolveCompatSettingsIniPath(
    const std::filesystem::path& compat_data_dir,
    const std::filesystem::path& package_dir) {
    if (compat_data_dir.empty()) return {};
    const std::string manifest_tid = ExtractTitleIdFromManifest(package_dir);
    if (!manifest_tid.empty()) {
        return compat_data_dir / manifest_tid / "settings.ini";
    }
    std::error_code ec;
    if (std::filesystem::is_directory(compat_data_dir, ec) && !ec) {
        std::filesystem::path fallback_hex_dir;
        for (const auto& ent : std::filesystem::directory_iterator(compat_data_dir, ec)) {
            if (ec) break;
            if (!ent.is_directory(ec)) { ec.clear(); continue; }
            const std::string nm = ent.path().filename().string();
            if (!IsHex8String(nm)) continue;
            const auto ini = ent.path() / "settings.ini";
            if (std::filesystem::is_regular_file(ini, ec) && !ec) {
                return ini;
            }
            ec.clear();
            if (fallback_hex_dir.empty() &&
                (std::filesystem::is_directory(ent.path() / "saves", ec) ||
                 std::filesystem::is_directory(ent.path() / "storage", ec))) {
                fallback_hex_dir = ent.path();
            }
            ec.clear();
        }
        if (!fallback_hex_dir.empty()) {
            return fallback_hex_dir / "settings.ini";
        }
    }
    return compat_data_dir / "settings.ini";
}

bool SyncCompatSettingsIni(
    const std::filesystem::path& compat_data_dir,
    const LauncherConfig& cfg,
    std::string& error_out,
    const std::filesystem::path& package_dir) {
    if (compat_data_dir.empty()) {
        error_out = "Compatibility data directory is empty.";
        return false;
    }
    const std::filesystem::path ini_path = ResolveCompatSettingsIniPath(compat_data_dir, package_dir);
    std::vector<IniEntry> up;
    auto put_pic = [&](const char* k, const std::string& v) {
        up.push_back({"picture", k, v});
    };
    auto opt_or_default = [](const std::string& v, std::string_view sentinel) -> std::string {
        return (v.empty() || v == sentinel) ? "default" : v;
    };
    auto tri_or_default = [](const std::string& v) -> std::string {
        return (v == "on" || v == "off") ? v : "default";
    };

    put_pic("display_mode", opt_or_default(cfg.compat_display_mode, "auto"));
    put_pic("hdr", cfg.compat_hdr.empty() ? "off" : cfg.compat_hdr);
    put_pic("hdr_peak_brightness", cfg.compat_hdr_peak_nits >= 400 ? std::to_string(cfg.compat_hdr_peak_nits) : "default");
    put_pic("hdr_black_level", cfg.compat_hdr_black_level >= 0 ? std::to_string(cfg.compat_hdr_black_level) : "default");
    put_pic("hdr_brightness", cfg.compat_hdr_brightness >= 0 ? std::to_string(cfg.compat_hdr_brightness) : "default");
    put_pic("hdr_paper_white", cfg.compat_hdr_paper_white >= 80 ? std::to_string(cfg.compat_hdr_paper_white) : "default");
    put_pic("frame_rate", cfg.frame_cap >= 20 ? std::to_string(cfg.frame_cap) : "default");
    put_pic("upscaler", cfg.compat_upscaler.empty() ? "off" : cfg.compat_upscaler);
    put_pic("upscaler_mode", opt_or_default(cfg.compat_upscaler_mode, "auto"));
    put_pic("upscaler_sharpening", opt_or_default(cfg.compat_sharpening, "auto"));
    put_pic("upscaler_sharpener", cfg.compat_sharpener.empty() ? "rcas" : cfg.compat_sharpener);
    put_pic("ray_reconstruction", cfg.compat_ray_reconstruction.empty() ? "off" : cfg.compat_ray_reconstruction);
    put_pic("beer_rr", cfg.compat_max_rt ? "on" : "off");
    put_pic("neural_rendering", cfg.compat_neural_rendering.empty() ? "off" : cfg.compat_neural_rendering);
    put_pic("neural_rendering_scale", cfg.compat_nr_scale.empty() ? "70%" : cfg.compat_nr_scale);
    put_pic("nr_style", cfg.compat_nr_style.empty() ? "standard" : cfg.compat_nr_style);
    put_pic("nr_preset", cfg.compat_nr_preset.empty() ? "0" : cfg.compat_nr_preset);
    put_pic("nr_intensity", cfg.compat_nr_intensity.empty() ? "100%" : cfg.compat_nr_intensity);
    put_pic("nr_structure", cfg.compat_nr_structure.empty() ? "100%" : cfg.compat_nr_structure);
    put_pic("nr_tone", cfg.compat_nr_tone.empty() ? "0%" : cfg.compat_nr_tone);
    put_pic("nr_skin", cfg.compat_nr_skin.empty() ? "auto" : cfg.compat_nr_skin);
    put_pic("rr_mode", opt_or_default(cfg.compat_rr_mode, "auto"));
    put_pic("rr_preset", opt_or_default(cfg.compat_rr_preset, "default"));
    put_pic("exposure", opt_or_default(cfg.compat_exposure, "0.0"));
    put_pic("frame_generation", cfg.compat_frame_generation.empty() ? "off" : cfg.compat_frame_generation);
    put_pic("frame_generator", opt_or_default(cfg.compat_frame_generator, "auto"));
    put_pic("reflex", opt_or_default(cfg.compat_reflex, "auto"));
    put_pic("frame_warp", cfg.compat_frame_warp ? "on" : "off");
    put_pic("frame_warp_reach", cfg.compat_frame_warp_reach.empty() ? "default" : cfg.compat_frame_warp_reach);
    put_pic("texture_detail", cfg.compat_texture_detail.empty() ? "full" : cfg.compat_texture_detail);
    put_pic("full_reflections", cfg.compat_full_reflections ? "on" : "off");
    put_pic("depth_of_field", tri_or_default(cfg.compat_depth_of_field));
    put_pic("vignette", tri_or_default(cfg.compat_vignette));
    put_pic("aim_vignette", tri_or_default(cfg.compat_aim_vignette));
    put_pic("dark_edges", tri_or_default(cfg.compat_dark_edges));
    put_pic("heat_haze", tri_or_default(cfg.compat_heat_haze));
    put_pic("yellow_filter", opt_or_default(cfg.compat_yellow_filter, "auto"));
    put_pic("draw_scale", opt_or_default(cfg.compat_draw_scale, "auto"));
    put_pic("crowd_density", opt_or_default(cfg.compat_crowd_density, "auto"));
    put_pic("traffic_density", opt_or_default(cfg.compat_traffic_density, "auto"));
    put_pic("first_person", cfg.compat_first_person ? "on" : "off");
    put_pic("first_person_fov", cfg.compat_first_person_fov >= 70 ? std::to_string(cfg.compat_first_person_fov) : "default");
    put_pic("scaling_mode", opt_or_default(cfg.compat_scaling_mode, "auto"));
    put_pic("taa", opt_or_default(cfg.compat_taa, "auto"));
    put_pic("motion_blur", tri_or_default(cfg.compat_motion_blur));
    put_pic("motion_blur_limit", opt_or_default(cfg.compat_motion_blur_limit, "auto"));
    put_pic("motion_blur_scale", opt_or_default(cfg.compat_motion_blur_scale, "auto"));
    put_pic("gamma", cfg.compat_gamma >= 0 ? std::to_string(cfg.compat_gamma) : "default");
    put_pic("sync_interval", cfg.compat_sync_interval > 0 ? std::to_string(cfg.compat_sync_interval) : "default");
    put_pic("rain_fix", tri_or_default(cfg.compat_rain_fix));
    put_pic("panel_scale", opt_or_default(cfg.compat_panel_scale, "auto"));
    put_pic("panel_opacity", opt_or_default(cfg.compat_panel_opacity, "auto"));
    put_pic("hud_placement", cfg.compat_hud_placement.empty() ? "centered" : cfg.compat_hud_placement);
    put_pic("f10_style", cfg.compat_f10_style.empty() ? "bwcompat" : cfg.compat_f10_style);
    put_pic("perf_alerts", cfg.compat_perf_alerts.empty() ? "auto" : cfg.compat_perf_alerts);

    if (cfg.compat_tree_tessellation != "auto") {
        up.push_back({"untested", "tree_tessellation_enabled", cfg.compat_tree_tessellation});
    }
    for (const auto& [k, v] : cfg.compat_engine_overrides) {
        up.push_back({"untested", k, v});
    }

    return UpdateIniFileAtomic(ini_path, up, error_out);
}

bool PullCompatSettingsIni(
    const std::filesystem::path& compat_data_dir,
    LauncherConfig& cfg,
    const std::filesystem::path& package_dir) {
    const std::filesystem::path ini_path = ResolveCompatSettingsIniPath(compat_data_dir, package_dir);
    const auto entries = ReadIniFile(ini_path);
    if (entries.empty()) return false;
    bool changed = false;
    auto set_str = [&](std::string& dst, const std::string& val) {
        if (dst != val) { dst = val; changed = true; }
    };
    auto set_bool = [&](bool& dst, bool val) {
        if (dst != val) { dst = val; changed = true; }
    };
    auto set_int = [&](int& dst, int val) {
        if (dst != val) { dst = val; changed = true; }
    };
    auto parse_tri = [&](std::string& dst, const std::string& v) {
        if (IsIniDefault(v)) set_str(dst, "auto");
        else if (v == "on" || v == "1" || v == "true") set_str(dst, "on");
        else if (v == "off" || v == "0" || v == "false") set_str(dst, "off");
    };
    auto parse_on_off_bool = [&](bool& dst, const std::string& v) {
        if (v == "on" || v == "1" || v == "true") set_bool(dst, true);
        else if (v == "off" || v == "0" || v == "false" || IsIniDefault(v)) set_bool(dst, false);
    };
    auto has_in = [](const std::string& v, std::initializer_list<const char*> allowed) {
        for (const char* a : allowed) {
            if (v == a) return true;
        }
        return false;
    };

    for (const auto& e : entries) {
        const std::string sec = ToLower(e.section);
        const std::string k = ToLower(e.key);
        const std::string v = ToLower(Trim(e.value));
        if (k == "display_mode") {
            if (IsIniDefault(v)) set_str(cfg.compat_display_mode, "auto");
            else if (has_in(v, {"windowed", "borderless", "fullscreen"})) set_str(cfg.compat_display_mode, v);
        } else if (k == "hdr") {
            if (IsIniDefault(v) || v == "off" || v == "0") set_str(cfg.compat_hdr, "off");
            else if (v == "on" || v == "hdr10" || v == "1") set_str(cfg.compat_hdr, "on");
            else if (v == "renodx" || v == "2") set_str(cfg.compat_hdr, "renodx");
        } else if (k == "hdr_peak_brightness") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.compat_hdr_peak_nits, 0);
            else if (ParseStrictInt(v, iv) && iv >= 400 && iv <= 4000) set_int(cfg.compat_hdr_peak_nits, iv);
        } else if (k == "hdr_black_level") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.compat_hdr_black_level, -1);
            else if (ParseStrictInt(v, iv)) set_int(cfg.compat_hdr_black_level, std::clamp(iv, 0, 100));
        } else if (k == "hdr_brightness") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.compat_hdr_brightness, -1);
            else if (ParseStrictInt(v, iv)) set_int(cfg.compat_hdr_brightness, std::clamp(iv, 0, 100));
        } else if (k == "hdr_paper_white") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.compat_hdr_paper_white, 0);
            else if (ParseStrictInt(v, iv) && iv >= 80 && iv <= 500) set_int(cfg.compat_hdr_paper_white, iv);
        } else if (k == "frame_rate") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.frame_cap, -1);
            else if (ParseStrictInt(v, iv) && iv >= 1 && iv <= 1000) set_int(cfg.frame_cap, iv);
        } else if (k == "upscaler") {
            if (IsIniDefault(v) || v == "off" || v == "0") set_str(cfg.compat_upscaler, "off");
            else if (has_in(v, {"dlss", "fsr", "xess"})) set_str(cfg.compat_upscaler, v);
        } else if (k == "upscaler_mode") {
            if (IsIniDefault(v) || v == "auto") set_str(cfg.compat_upscaler_mode, "auto");
            else if (has_in(v, {"native", "ultra quality", "quality", "balanced", "performance", "ultra performance"}))
                set_str(cfg.compat_upscaler_mode, v);
        } else if (k == "upscaler_sharpening") {
            if (IsIniDefault(v)) set_str(cfg.compat_sharpening, "auto");
            else if (v == "1.0") set_str(cfg.compat_sharpening, "1");
            else set_str(cfg.compat_sharpening, v);
        } else if (k == "upscaler_sharpener") {
            if (IsIniDefault(v) || v == "rcas") set_str(cfg.compat_sharpener, "rcas");
            else if (v == "cas") set_str(cfg.compat_sharpener, "cas");
        } else if (k == "ray_reconstruction") {
            if (IsIniDefault(v) || v == "off") set_str(cfg.compat_ray_reconstruction, "off");
            else if (v == "on" || v == "force on") set_str(cfg.compat_ray_reconstruction, v);
        } else if (k == "beer_rr") {
            parse_on_off_bool(cfg.compat_max_rt, v);
        } else if (k == "neural_rendering") {
            if (IsIniDefault(v) || v == "off") set_str(cfg.compat_neural_rendering, "off");
            else if (v == "on" || v == "force on") set_str(cfg.compat_neural_rendering, v);
        } else if (k == "neural_rendering_scale") {
            if (IsIniDefault(v)) {
                set_str(cfg.compat_nr_scale, "70%");
            } else {
                int pct = 0;
                if (v.find('%') != std::string::npos) {
                    pct = std::atoi(v.c_str());
                } else {
                    pct = static_cast<int>(std::lround(std::atof(v.c_str()) * 100.0));
                }
                if (pct >= 25 && pct <= 100 && pct % 5 == 0) {
                    set_str(cfg.compat_nr_scale, std::to_string(pct) + "%");
                }
            }
        } else if (k == "nr_style") {
            if (IsIniDefault(v) || v == "standard" || v == "0") set_str(cfg.compat_nr_style, "standard");
            else if (has_in(v, {"natural", "cinematic", "3"})) set_str(cfg.compat_nr_style, v);
        } else if (k == "nr_preset") {
            if (IsIniDefault(v) || v == "0") set_str(cfg.compat_nr_preset, "0");
            else if (has_in(v, {"1", "2", "3"})) set_str(cfg.compat_nr_preset, v);
        } else if (k == "nr_intensity") {
            set_str(cfg.compat_nr_intensity, IsIniDefault(v) ? "100%" : v);
        } else if (k == "nr_structure") {
            set_str(cfg.compat_nr_structure, IsIniDefault(v) ? "100%" : v);
        } else if (k == "nr_tone") {
            set_str(cfg.compat_nr_tone, IsIniDefault(v) ? "0%" : v);
        } else if (k == "nr_skin") {
            set_str(cfg.compat_nr_skin, IsIniDefault(v) ? "auto" : v);
        } else if (k == "rr_mode") {
            if (IsIniDefault(v) || v == "auto") set_str(cfg.compat_rr_mode, "auto");
            else if (has_in(v, {"native", "ultra quality", "quality", "balanced", "performance", "ultra performance"}))
                set_str(cfg.compat_rr_mode, v);
        } else if (k == "rr_preset") {
            if (IsIniDefault(v) || v == "auto") set_str(cfg.compat_rr_preset, "default");
            else set_str(cfg.compat_rr_preset, v);
        } else if (k == "exposure") {
            set_str(cfg.compat_exposure, IsIniDefault(v) ? "0.0" : v);
        } else if (k == "frame_generation") {
            if (IsIniDefault(v) || v == "off") set_str(cfg.compat_frame_generation, "off");
            else if (has_in(v, {"2x", "3x", "4x"})) set_str(cfg.compat_frame_generation, v);
        } else if (k == "frame_generator") {
            if (IsIniDefault(v) || v == "auto") set_str(cfg.compat_frame_generator, "auto");
            else if (has_in(v, {"dlss", "fsr", "xess"})) set_str(cfg.compat_frame_generator, v);
        } else if (k == "reflex") {
            if (IsIniDefault(v) || v == "auto") set_str(cfg.compat_reflex, "auto");
            else if (has_in(v, {"off", "on", "boost"})) set_str(cfg.compat_reflex, v);
        } else if (k == "frame_warp") {
            parse_on_off_bool(cfg.compat_frame_warp, v);
        } else if (k == "frame_warp_reach") {
            set_str(cfg.compat_frame_warp_reach, IsIniDefault(v) ? "1.9" : v);
        } else if (k == "texture_detail") {
            if (IsIniDefault(v) || v == "full") set_str(cfg.compat_texture_detail, "full");
            else set_str(cfg.compat_texture_detail, v);
        } else if (k == "full_reflections") {
            parse_on_off_bool(cfg.compat_full_reflections, v);
        } else if (k == "depth_of_field") {
            parse_tri(cfg.compat_depth_of_field, v);
        } else if (k == "vignette") {
            parse_tri(cfg.compat_vignette, v);
        } else if (k == "aim_vignette") {
            parse_tri(cfg.compat_aim_vignette, v);
        } else if (k == "dark_edges") {
            parse_tri(cfg.compat_dark_edges, v);
        } else if (k == "heat_haze") {
            parse_tri(cfg.compat_heat_haze, v);
        } else if (k == "yellow_filter") {
            set_str(cfg.compat_yellow_filter, IsIniDefault(v) ? "auto" : v);
        } else if (k == "draw_scale") {
            set_str(cfg.compat_draw_scale, IsIniDefault(v) ? "auto" : v);
        } else if (k == "crowd_density") {
            set_str(cfg.compat_crowd_density, IsIniDefault(v) ? "auto" : v);
        } else if (k == "traffic_density") {
            set_str(cfg.compat_traffic_density, IsIniDefault(v) ? "auto" : v);
        } else if (k == "first_person") {
            parse_on_off_bool(cfg.compat_first_person, v);
        } else if (k == "first_person_fov") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.compat_first_person_fov, 0);
            else if (ParseStrictInt(v, iv) && iv >= 70 && iv <= 120) set_int(cfg.compat_first_person_fov, iv);
        } else if (k == "scaling_mode") {
            set_str(cfg.compat_scaling_mode, IsIniDefault(v) ? "auto" : v);
        } else if (k == "taa") {
            set_str(cfg.compat_taa, IsIniDefault(v) ? "auto" : v);
        } else if (k == "motion_blur") {
            parse_tri(cfg.compat_motion_blur, v);
        } else if (k == "motion_blur_limit") {
            set_str(cfg.compat_motion_blur_limit, IsIniDefault(v) ? "auto" : v);
        } else if (k == "motion_blur_scale") {
            set_str(cfg.compat_motion_blur_scale, IsIniDefault(v) ? "auto" : v);
        } else if (k == "gamma") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.compat_gamma, -1);
            else if (ParseStrictInt(v, iv)) set_int(cfg.compat_gamma, std::clamp(iv, 0, 30));
        } else if (k == "sync_interval") {
            int iv = 0;
            if (IsIniDefault(v)) set_int(cfg.compat_sync_interval, 0);
            else if (ParseStrictInt(v, iv) && iv >= 1 && iv <= 4) set_int(cfg.compat_sync_interval, iv);
        } else if (k == "rain_fix") {
            parse_tri(cfg.compat_rain_fix, v);
        } else if (k == "panel_scale") {
            set_str(cfg.compat_panel_scale, IsIniDefault(v) ? "auto" : v);
        } else if (k == "panel_opacity") {
            set_str(cfg.compat_panel_opacity, IsIniDefault(v) ? "auto" : v);
        } else if (k == "hud_placement") {
            if (IsIniDefault(v) || v == "centered") set_str(cfg.compat_hud_placement, "centered");
            else if (v == "screen edges") set_str(cfg.compat_hud_placement, v);
        } else if (k == "f10_style") {
            if (IsIniDefault(v) || v == "bwcompat") set_str(cfg.compat_f10_style, "bwcompat");
            else if (v == "game") set_str(cfg.compat_f10_style, v);
        } else if (k == "perf_alerts" && (v == "auto" || v == "always" || v == "off")) {
            set_str(cfg.compat_perf_alerts, v);
        } else if (sec == "untested" && k == "tree_tessellation_enabled") {
            parse_tri(cfg.compat_tree_tessellation, v);
        }
    }
    return changed;
}

CompatBindingsConfig LoadCompatBindings(const std::filesystem::path& bindings_path) {
    CompatBindingsConfig b;
    const auto entries = ReadIniFile(bindings_path);
    auto as_bool = [](const std::string& v) {
        const std::string l = ToLower(v);
        return l == "1" || l == "true" || l == "on" || l == "yes";
    };
    for (const auto& e : entries) {
        const std::string k = ToLower(e.key);
        if (k == "enabled") b.enabled = as_bool(e.value);
        else if (k == "nativeaim") b.native_aim = as_bool(e.value);
        else if (k == "aimsensitivity") b.aim_sensitivity = e.value;
        else if (k == "sensitivity") b.wheel_sensitivity = e.value;
        else if (k == "inverty") b.invert_y = as_bool(e.value);
        else if (k == "menumouse") b.menu_mouse = as_bool(e.value);
        else if (k == "wheelweaponswitch") b.wheel_weapon_switch = as_bool(e.value);
        else if (k == "prompts") b.prompts = ToLower(e.value);
        else if (k == "nativeactions") b.native_actions = as_bool(e.value);
        else if (k == "autopadlayout") b.auto_pad_layout = as_bool(e.value);
        else if (k == "keyboarddriving") b.keyboard_driving = as_bool(e.value);
        else if (k == "vehicleautocenter") b.vehicle_auto_center = ToLower(e.value);
        else if (k == "gasrisems") b.gas_rise_ms = std::clamp(std::atoi(e.value.c_str()), 0, 2000);
        else if (k == "sprintmode") b.sprint_mode = ToLower(e.value);
        else if (k == "aircraftbumperyaw") b.aircraft_bumper_yaw = as_bool(e.value);
        else if (k == "aircrafttenkeyless") b.aircraft_tenkeyless = as_bool(e.value);
    }
    return b;
}

bool SaveCompatBindings(
    const std::filesystem::path& bindings_path,
    const CompatBindingsConfig& b,
    std::string& error_out) {
    std::vector<IniEntry> up = {
        {"", "Enabled", b.enabled ? "1" : "0"},
        {"", "NativeAim", b.native_aim ? "1" : "0"},
        {"", "AimSensitivity", b.aim_sensitivity},
        {"", "Sensitivity", b.wheel_sensitivity},
        {"", "InvertY", b.invert_y ? "1" : "0"},
        {"", "MenuMouse", b.menu_mouse ? "1" : "0"},
        {"", "WheelWeaponSwitch", b.wheel_weapon_switch ? "1" : "0"},
        {"", "Prompts", b.prompts},
        {"", "NativeActions", b.native_actions ? "1" : "0"},
        {"", "AutoPadLayout", b.auto_pad_layout ? "1" : "0"},
        {"", "KeyboardDriving", b.keyboard_driving ? "1" : "0"},
        {"", "VehicleAutoCenter", b.vehicle_auto_center},
        {"", "GasRiseMs", std::to_string(b.gas_rise_ms)},
        {"", "SprintMode", b.sprint_mode},
        {"", "AircraftBumperYaw", b.aircraft_bumper_yaw ? "1" : "0"},
        {"", "AircraftTenkeyless", b.aircraft_tenkeyless ? "1" : "0"},
    };
    return UpdateIniFileAtomic(bindings_path, up, error_out);
}

std::filesystem::path ProfilesDir(const std::filesystem::path& data_root) {
    return (data_root.empty() ? DefaultLauncherDataDir() : data_root) / "profiles" / "lilith-profiles";
}

std::vector<std::string> ListNamedProfiles(const std::filesystem::path& data_root) {
    std::vector<std::string> out = {"Default"};
    std::error_code ec;
    const std::filesystem::path dir = ProfilesDir(data_root);
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) return out;
    std::vector<std::string> extras;
    for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!ent.is_regular_file(ec)) continue;
        if (ToLower(ent.path().extension().string()) != ".json") continue;
        const std::string stem = ent.path().stem().string();
        if (!stem.empty() && ToLower(stem) != "default") {
            extras.push_back(stem);
        }
    }
    std::sort(extras.begin(), extras.end());
    out.insert(out.end(), extras.begin(), extras.end());
    return out;
}

bool SaveNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view name,
    const LauncherConfig& cfg,
    std::string& error_out) {
    const std::string clean = SanitizeProfileName(name);
    if (clean.empty() || clean.size() > 40) {
        error_out = "Use a profile name of 1 to 40 alphanumeric characters.";
        return false;
    }
    LauncherConfig copy = cfg;
    copy.active_profile = clean;
    const std::filesystem::path p = ProfilesDir(data_root) / (clean + ".json");
    return AtomicWriteFile(p, SerializeConfig(copy), error_out);
}

bool LoadNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view name,
    LauncherConfig& cfg_out,
    std::string& error_out) {
    const std::string clean = SanitizeProfileName(name);
    if (clean.empty()) {
        error_out = "Profile name is empty.";
        return false;
    }
    const std::filesystem::path p = ProfilesDir(data_root) / (clean + ".json");
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) {
        error_out = "Profile not found: " + clean;
        return false;
    }
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) {
        error_out = "Cannot open profile file.";
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    const ConfigLoadResult lr = LoadConfigFromString(text);
    if (!lr.ok) {
        error_out = lr.error;
        return false;
    }
    cfg_out = lr.config;
    cfg_out.active_profile = clean;
    return true;
}

bool DeleteNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view name,
    std::string& error_out) {
    const std::string clean = SanitizeProfileName(name);
    if (clean.empty() || ToLower(clean) == "default") {
        error_out = "The Default profile cannot be deleted.";
        return false;
    }
    const std::filesystem::path p = ProfilesDir(data_root) / (clean + ".json");
    std::error_code ec;
    if (!std::filesystem::remove(p, ec) || ec) {
        error_out = "Could not delete profile: " + clean;
        return false;
    }
    return true;
}

bool RenameNamedProfile(
    const std::filesystem::path& data_root,
    std::string_view old_name,
    std::string_view new_name,
    std::string& error_out) {
    const std::string old_c = SanitizeProfileName(old_name);
    const std::string new_c = SanitizeProfileName(new_name);
    if (old_c.empty() || ToLower(old_c) == "default" || new_c.empty() || ToLower(new_c) == "default") {
        error_out = "Invalid profile name.";
        return false;
    }
    LauncherConfig loaded;
    if (!LoadNamedProfile(data_root, old_c, loaded, error_out)) return false;
    if (!SaveNamedProfile(data_root, new_c, loaded, error_out)) return false;
    std::string del_err;
    DeleteNamedProfile(data_root, old_c, del_err);
    return true;
}

VramBreakdown EstimateCompatVramBreakdown(
    const LauncherConfig& cfg,
    double total_vram_gb,
    bool is_amd_gpu) {
    VramBreakdown b;
    b.total_vram_gb = total_vram_gb;
    if (total_vram_gb > 0.5) {
        const double total_mib = total_vram_gb * 1024.0;
        const double reserve_mib = std::clamp(total_mib * 0.12, 960.0, 1600.0);
        b.budget_gb = (std::max)(1.0, (total_mib - reserve_mib) / 1024.0);
    }

    const bool high_tier = (total_vram_gb <= 0.5 || total_vram_gb >= 10.0);
    const int ti = high_tier ? 1 : 0;

    // Base console memory footprint (MiB), matching measured tiers.
    const double base_s[2] = {5650.0, 6150.0};
    const double base_x[2] = {6100.0, 7200.0};
    const bool is_s = (cfg.compat_console == "series-s");
    double console_mib = is_s ? base_s[ti] : base_x[ti];
    b.segments.push_back({"console", is_s ? "Series S Base" : "Series X Base", console_mib / 1024.0});

    if (!is_s && cfg.compat_max_rt && cfg.compat_ray_reconstruction != "off") {
        const double pro_mib = high_tier ? 1100.0 : 950.0;
        b.segments.push_back({"pro", "Max RT / High Detail", pro_mib / 1024.0});
    }
    if (is_amd_gpu) {
        const double amd_mib = high_tier ? 120.0 : 260.0;
        b.segments.push_back({"amd", "Driver Overhead", amd_mib / 1024.0});
    }

    // Resolution scaling delta.
    const auto [ow, oh] = ParseResolution(cfg.compat_resolution);
    const double out_px = static_cast<double>(ow) * static_cast<double>(oh);
    const double out_delta = std::clamp((out_px / 2073600.0 - 1.0) * 105.0 * 4.0, -120.0, 2000.0);
    const auto [sr_num, sr_den] = UpscalerScaleRatio(
        cfg.compat_upscaler == "off" ? "quality" : cfg.compat_upscaler_mode);
    const double int_px = out_px * (sr_num / sr_den) * (sr_num / sr_den);
    const double int_delta = std::clamp((int_px / 921600.0 - 1.0) * 260.0 * 2.0, -180.0, 3000.0);
    const double res_mib = out_delta + int_delta;
    if (std::fabs(res_mib) > 20.0) {
        b.segments.push_back({"resolution", "Render Resolution", res_mib / 1024.0});
    }

    // Texture drop saving.
    if (cfg.compat_texture_detail == "1 level down") {
        const double drop = high_tier ? -320.0 : -150.0;
        b.segments.push_back({"textures", "Texture Drop (1)", drop / 1024.0});
    } else if (cfg.compat_texture_detail == "2 levels down") {
        const double drop = high_tier ? -560.0 : -250.0;
        b.segments.push_back({"textures", "Texture Drop (2)", drop / 1024.0});
    }

    // Ray Reconstruction, Frame Gen, Neural Rendering, Frame Warp.
    if (cfg.compat_ray_reconstruction != "off") {
        double rr = high_tier ? 490.0 : 310.0;
        if (cfg.compat_dlss_int8 != "off") rr -= 30.0;
        b.segments.push_back({"rr", "Ray Reconstruction", rr / 1024.0});
    }
    if (cfg.compat_frame_generation != "off") {
        double fg = 290.0;
        if (cfg.compat_frame_generation == "3x") fg = 340.0;
        else if (cfg.compat_frame_generation == "4x") fg = 390.0;
        if (cfg.compat_frame_generator == "fsr" || cfg.compat_frame_generator == "xess") fg += 45.0;
        b.segments.push_back({"fg", "Frame Generation", fg / 1024.0});
    }
    if (cfg.compat_neural_rendering != "off") {
        const int pct = std::clamp(std::atoi(cfg.compat_nr_scale.c_str()), 25, 100);
        const double sc = static_cast<double>(pct) / 100.0;
        const double nr = 260.0 + 160.0 * sc * sc * (out_px / 2073600.0);
        b.segments.push_back({"nr", "Neural Rendering", nr / 1024.0});
    }
    if (cfg.compat_frame_warp) {
        const double fw = (cfg.compat_frame_generation != "off") ? 90.0 : 310.0;
        b.segments.push_back({"warp", "Frame Warp", fw / 1024.0});
    }
    if (cfg.compat_full_reflections) {
        b.segments.push_back({"refl", "Full Reflections", 0.35});
    }
    if (cfg.compat_kept_mips_mb > 0) {
        b.segments.push_back({"kept", "Kept Mips Cache", static_cast<double>(cfg.compat_kept_mips_mb) / 1024.0});
    }

    double sum = 0.0;
    for (const auto& seg : b.segments) sum += seg.gb;
    b.estimated_gb = std::clamp(sum, 3.0, 28.0);

    // Ordered trim actions (lowest visual loss first).
    if (cfg.compat_neural_rendering != "off") b.trim_actions.push_back({"neural_rendering", "off"});
    if (cfg.compat_frame_warp) b.trim_actions.push_back({"frame_warp", "off"});
    if (cfg.compat_max_rt) b.trim_actions.push_back({"max_rt", "off"});
    if (cfg.compat_ray_reconstruction != "off") b.trim_actions.push_back({"ray_reconstruction", "off"});
    if (cfg.compat_full_reflections) b.trim_actions.push_back({"full_reflections", "off"});
    if (cfg.compat_frame_generation != "off") b.trim_actions.push_back({"frame_generation", "off"});
    if (cfg.compat_texture_detail == "full") b.trim_actions.push_back({"texture_detail", "1 level down"});
    else if (cfg.compat_texture_detail == "1 level down") b.trim_actions.push_back({"texture_detail", "2 levels down"});
    if (cfg.compat_console == "series-x") b.trim_actions.push_back({"console", "series-s"});

    if (b.budget_gb <= 0.5) {
        b.verdict = "unknown";
    } else if (b.estimated_gb > b.budget_gb + 0.15) {
        b.verdict = "over";
        b.reasons.push_back("Estimated peak VRAM exceeds your adapter budget.");
    } else if (b.estimated_gb > b.budget_gb - 0.38) {
        b.verdict = "tight";
        b.reasons.push_back("Close to VRAM limit; heavy scenes may swap textures.");
    } else {
        b.verdict = "fits";
    }
    return b;
}

bool ApplyVramTrim(LauncherConfig& cfg, double total_vram_gb, bool is_amd_gpu) {
    bool changed = false;
    for (int step = 0; step < 8; ++step) {
        const auto br = EstimateCompatVramBreakdown(cfg, total_vram_gb, is_amd_gpu);
        if (br.verdict != "over" || br.trim_actions.empty()) break;
        const auto& a = br.trim_actions.front();
        if (a.key == "neural_rendering") cfg.compat_neural_rendering = "off";
        else if (a.key == "frame_warp") cfg.compat_frame_warp = false;
        else if (a.key == "max_rt") cfg.compat_max_rt = false;
        else if (a.key == "ray_reconstruction") cfg.compat_ray_reconstruction = "off";
        else if (a.key == "full_reflections") cfg.compat_full_reflections = false;
        else if (a.key == "frame_generation") cfg.compat_frame_generation = "off";
        else if (a.key == "texture_detail") cfg.compat_texture_detail = a.value;
        else if (a.key == "console") cfg.compat_console = "series-s";
        else break;
        changed = true;
    }
    return changed;
}

std::vector<ModEntry> ListCompatMods(const std::filesystem::path& mods_dir) {
    std::vector<ModEntry> out;
    std::error_code ec;
    if (mods_dir.empty() || !std::filesystem::exists(mods_dir, ec) || !std::filesystem::is_directory(mods_dir, ec)) {
        return out;
    }
    for (const auto& ent : std::filesystem::directory_iterator(mods_dir, ec)) {
        if (ec) break;
        const std::string fname = ent.path().filename().string();
        if (fname.empty() || fname[0] == '.' || ToLower(fname) == "all-off.txt") continue;
        const bool is_dir = ent.is_directory(ec);
        const bool disabled = EndsWithCaseInsensitive(fname, ".disabled");
        std::string disp = disabled ? fname.substr(0, fname.size() - 9) : fname;
        if (IsFasterMpFileName(disp)) continue;
        std::uint64_t bytes = 0;
        if (!is_dir) {
            std::error_code sec;
            bytes = static_cast<std::uint64_t>(ent.file_size(sec));
        }
        out.push_back({std::move(disp), fname, ent.path(), is_dir, !disabled, bytes});
    }
    std::sort(out.begin(), out.end(), [](const ModEntry& a, const ModEntry& b) {
        if (a.is_dir != b.is_dir) return a.is_dir > b.is_dir;
        return ToLower(a.name) < ToLower(b.name);
    });
    return out;
}

bool ToggleCompatMod(const ModEntry& mod, bool enable, std::string& error_out) {
    if (mod.enabled == enable) return true;
    const std::string cur = mod.full_path.filename().string();
    std::string target_name;
    if (enable) {
        target_name = EndsWithCaseInsensitive(cur, ".disabled") ? cur.substr(0, cur.size() - 9) : cur;
    } else {
        target_name = EndsWithCaseInsensitive(cur, ".disabled") ? cur : (cur + ".disabled");
    }
    const std::filesystem::path dst = mod.full_path.parent_path() / target_name;
    std::error_code ec;
    std::filesystem::rename(mod.full_path, dst, ec);
    if (ec) {
        error_out = "Could not toggle mod: " + ec.message();
        return false;
    }
    return true;
}

bool DeleteCompatMod(const ModEntry& mod, std::string& error_out) {
    std::error_code ec;
    std::filesystem::remove_all(mod.full_path, ec);
    if (ec) {
        error_out = "Could not delete mod: " + ec.message();
        return false;
    }
    return true;
}

bool AreAllModsDisabledByMarker(const std::filesystem::path& mods_dir) {
    std::error_code ec;
    return !mods_dir.empty() && std::filesystem::exists(mods_dir / "all-off.txt", ec);
}

bool SetAllModsDisabledMarker(const std::filesystem::path& mods_dir, bool disabled, std::string& error_out) {
    if (mods_dir.empty()) {
        error_out = "Mods directory is empty.";
        return false;
    }
    const std::filesystem::path marker = mods_dir / "all-off.txt";
    std::error_code ec;
    if (disabled) {
        return AtomicWriteFile(marker, "disabled by Lilith launcher\n", error_out);
    }
    std::filesystem::remove(marker, ec);
    if (ec) {
        error_out = ec.message();
        return false;
    }
    return true;
}

namespace {

bool IsHex8DirName(std::string_view name) {
    if (name.size() != 8) return false;
    for (char c : name) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

std::string FormatFileTimeUtc(const std::filesystem::file_time_type& ft) {
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t tt = std::chrono::system_clock::to_time_t(sctp);
    std::tm tm_buf{};
#if defined(_WIN32)
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    char out[64] = {};
    std::snprintf(out, sizeof(out), "%04d-%02d-%02d %02d:%02d",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min);
    return out;
}

std::string StripContainerHash(std::string_view name) {
    const std::size_t tilde = name.find('~');
    return std::string(tilde == std::string_view::npos ? name : name.substr(0, tilde));
}

bool IsStorySlotName(std::string_view name) {
    if (name.size() < 4) return false;
    return name.rfind("SARC", 0) == 0 || name.rfind("sarc", 0) == 0;
}

std::string InferBackupReason(const std::string& id) {
    if (id.rfind("before-restore-", 0) == 0) return "Before restore";
    if (id.rfind("before-delete-", 0) == 0) return "Before delete";
    if (id.rfind("before-import-", 0) == 0) return "Before import";
    if (id.rfind("saves-", 0) == 0) return "Manual backup";
    return id;
}

}  // namespace

std::filesystem::path ResolveCompatSavesDir(const std::filesystem::path& compat_data_dir) {
    std::error_code ec;
    if (compat_data_dir.empty() || !std::filesystem::exists(compat_data_dir, ec) ||
        !std::filesystem::is_directory(compat_data_dir, ec)) {
        return compat_data_dir;
    }
    for (const auto& ent : std::filesystem::directory_iterator(compat_data_dir, ec)) {
        if (ec) break;
        if (!ent.is_directory(ec)) continue;
        const std::string nm = ent.path().filename().string();
        if (IsHex8DirName(nm)) {
            const auto candidate = ent.path() / "saves";
            if (std::filesystem::exists(candidate, ec) && std::filesystem::is_directory(candidate, ec)) {
                return candidate;
            }
        }
    }
    return compat_data_dir;
}

SaveOverview ScanCompatSaveOverview(const std::filesystem::path& saves_dir) {
    SaveOverview ov;
    ov.saves_dir = saves_dir;
    std::error_code ec;
    if (saves_dir.empty() || !std::filesystem::exists(saves_dir, ec) ||
        !std::filesystem::is_directory(saves_dir, ec)) {
        return ov;
    }

    // Look up to 3 levels deep for container folders (e.g. saves/<xuid>/<title-guid>/SARC0015~hash).
    std::filesystem::file_time_type newest_time{};
    bool has_newest = false;
    std::vector<SaveSlotEntry> story_slots;
    for (auto it = std::filesystem::recursive_directory_iterator(
             saves_dir, std::filesystem::directory_options::skip_permission_denied, ec);
         it != std::filesystem::recursive_directory_iterator(); ++it) {
        if (ec) { ec.clear(); continue; }
        if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
        if (!it->is_directory(ec)) continue;
        const std::string fn = it->path().filename().string();
        if (!IsStorySlotName(fn)) continue;
        it.disable_recursion_pending();
        const CacheStats st = MeasureDirectoryStats(it->path(), 200);
        std::filesystem::file_time_type mt = it->last_write_time(ec);
        if (ec) { ec.clear(); mt = {}; }
        // Check inner files for most accurate save timestamp.
        for (const auto& inner : std::filesystem::recursive_directory_iterator(
                 it->path(), std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (ec) { ec.clear(); continue; }
            if (!inner.is_regular_file(ec)) continue;
            const auto fmt = inner.last_write_time(ec);
            if (!ec && fmt > mt) mt = fmt;
            ec.clear();
        }
        SaveSlotEntry slot;
        slot.display_name = StripContainerHash(fn);
        slot.folder_name = fn;
        slot.full_path = it->path();
        slot.time_str = FormatFileTimeUtc(mt);
        slot.bytes = st.total_bytes;
        slot.is_dir = true;
        slot.is_story_slot = true;
        story_slots.push_back(slot);
        if (!has_newest || mt > newest_time) {
            has_newest = true;
            newest_time = mt;
            ov.latest_slot_name = slot.display_name;
            ov.latest_time_str = slot.time_str;
        }
    }

    if (!story_slots.empty()) {
        std::sort(story_slots.begin(), story_slots.end(), [](const SaveSlotEntry& a, const SaveSlotEntry& b) {
            return a.time_str > b.time_str;
        });
        ov.slot_count = static_cast<int>(story_slots.size());
        ov.slots = std::move(story_slots);
        return ov;
    }

    // Fallback: list top-level entries for generic save folders.
    for (const auto& ent : std::filesystem::directory_iterator(saves_dir, ec)) {
        if (ec) break;
        SaveSlotEntry slot;
        slot.folder_name = ent.path().filename().string();
        slot.display_name = slot.folder_name;
        slot.full_path = ent.path();
        slot.is_dir = ent.is_directory(ec);
        std::filesystem::file_time_type mt = ent.last_write_time(ec);
        if (ec) { ec.clear(); mt = {}; }
        slot.time_str = FormatFileTimeUtc(mt);
        if (slot.is_dir) {
            slot.bytes = MeasureDirectoryStats(ent.path(), 200).total_bytes;
        } else if (ent.is_regular_file(ec)) {
            slot.bytes = static_cast<std::uint64_t>(ent.file_size(ec));
        }
        if (!has_newest || mt > newest_time) {
            has_newest = true;
            newest_time = mt;
            ov.latest_slot_name = slot.display_name;
            ov.latest_time_str = slot.time_str;
        }
        ov.slots.push_back(std::move(slot));
    }
    ov.slot_count = static_cast<int>(ov.slots.size());
    std::sort(ov.slots.begin(), ov.slots.end(), [](const SaveSlotEntry& a, const SaveSlotEntry& b) {
        return a.time_str > b.time_str;
    });
    return ov;
}

std::vector<SaveBackupEntry> ListSaveBackups(const std::filesystem::path& backups_dir) {
    std::vector<SaveBackupEntry> out;
    std::error_code ec;
    if (backups_dir.empty() || !std::filesystem::exists(backups_dir, ec) || !std::filesystem::is_directory(backups_dir, ec)) {
        return out;
    }
    for (const auto& ent : std::filesystem::directory_iterator(backups_dir, ec)) {
        if (ec) break;
        if (!ent.is_directory(ec)) continue;
        const std::string id = ent.path().filename().string();
        const CacheStats st = MeasureDirectoryStats(ent.path(), 5000);
        const SaveOverview ov = ScanCompatSaveOverview(ent.path());
        std::filesystem::file_time_type mt = ent.last_write_time(ec);
        if (ec) { ec.clear(); mt = {}; }
        SaveBackupEntry entry;
        entry.id = id;
        entry.reason = InferBackupReason(id);
        entry.created_str = FormatFileTimeUtc(mt);
        entry.path = ent.path();
        entry.file_count = st.file_count;
        entry.slot_count = ov.slot_count;
        entry.bytes = st.total_bytes;
        out.push_back(std::move(entry));
    }
    std::sort(out.begin(), out.end(), [](const SaveBackupEntry& a, const SaveBackupEntry& b) {
        return a.id > b.id;
    });
    return out;
}

bool RestoreSaveBackup(
    const std::filesystem::path& backup_dir,
    const std::filesystem::path& saves_dir,
    const std::filesystem::path& backups_dir,
    std::filesystem::path& safety_backup_out,
    std::string& error_out) {
    std::error_code ec;
    if (!std::filesystem::exists(backup_dir, ec) || !std::filesystem::is_directory(backup_dir, ec)) {
        error_out = "Backup folder not found.";
        return false;
    }
    // Safety backup of current saves before restoring.
    if (std::filesystem::exists(saves_dir, ec) && std::filesystem::is_directory(saves_dir, ec)) {
        const auto cur_stats = MeasureDirectoryStats(saves_dir, 100);
        if (cur_stats.file_count > 0) {
            safety_backup_out = backups_dir / ("before-restore-" + MakeTimestampSlug());
            std::filesystem::create_directories(safety_backup_out, ec);
            std::filesystem::copy(saves_dir, safety_backup_out,
                                  std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                error_out = "Failed creating safety backup before restore: " + ec.message();
                return false;
            }
        }
    }
    std::filesystem::remove_all(saves_dir, ec);
    ec.clear();
    std::filesystem::create_directories(saves_dir, ec);
    std::filesystem::copy(backup_dir, saves_dir,
                          std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        error_out = "Failed restoring backup: " + ec.message();
        return false;
    }
    return true;
}

CacheStats MeasureDirectoryStats(const std::filesystem::path& dir, std::size_t max_files) {
    CacheStats st;
    std::error_code ec;
    if (dir.empty() || !std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        return st;
    }
    for (const auto& ent : std::filesystem::recursive_directory_iterator(
             dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) { ec.clear(); continue; }
        if (!ent.is_regular_file(ec)) { ec.clear(); continue; }
        std::error_code sec;
        st.total_bytes += static_cast<std::uint64_t>(ent.file_size(sec));
        ++st.file_count;
        if (st.file_count >= max_files) break;
    }
    return st;
}

bool ClearDirectoryContents(const std::filesystem::path& dir, std::uint64_t& freed_bytes_out, std::string& error_out) {
    freed_bytes_out = 0;
    std::error_code ec;
    if (dir.empty() || !std::filesystem::exists(dir, ec)) return true;
    const CacheStats before = MeasureDirectoryStats(dir, 200000);
    for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) break;
        std::error_code rec;
        std::filesystem::remove_all(ent.path(), rec);
        if (rec) {
            error_out = "Some cache files are in use: " + rec.message();
        }
    }
    const CacheStats after = MeasureDirectoryStats(dir, 200000);
    freed_bytes_out = before.total_bytes > after.total_bytes ? (before.total_bytes - after.total_bytes) : 0;
    return error_out.empty();
}

std::uint64_t ReadPlaytimeSeconds(const std::filesystem::path& data_root) {
    const std::filesystem::path p = (data_root.empty() ? DefaultLauncherDataDir() : data_root) / "playtime.txt";
    std::ifstream ifs(p);
    if (!ifs.is_open()) return 0;
    std::uint64_t val = 0;
    ifs >> val;
    return val;
}

void AddPlaytimeSeconds(const std::filesystem::path& data_root, std::uint64_t delta_seconds) {
    if (delta_seconds == 0) return;
    const std::uint64_t total = ReadPlaytimeSeconds(data_root) + delta_seconds;
    const std::filesystem::path p = (data_root.empty() ? DefaultLauncherDataDir() : data_root) / "playtime.txt";
    std::string err;
    AtomicWriteFile(p, std::to_string(total) + "\n", err);
}

void ResetPlaytimeSeconds(const std::filesystem::path& data_root) {
    const std::filesystem::path p = (data_root.empty() ? DefaultLauncherDataDir() : data_root) / "playtime.txt";
    std::string err;
    AtomicWriteFile(p, "0\n", err);
}

UpdateCheckResult CheckGitHubLatestRelease(
    std::string_view repo_slug,
    std::string_view current_version) {
    UpdateCheckResult res;
    res.current_version = std::string(current_version);
    res.release_url = "https://github.com/" + std::string(repo_slug) + "/releases";
#if defined(_WIN32)
    HINTERNET hSession = WinHttpOpen(L"LilithLauncher/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        res.error = "WinHttpOpen failed.";
        return res;
    }
    WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 5000);
    HINTERNET hConnect = WinHttpConnect(hSession, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        res.error = "Could not connect to api.github.com.";
        return res;
    }
    const std::string path_utf8 = "/repos/" + std::string(repo_slug) + "/releases/latest";
    std::wstring path_w(path_utf8.begin(), path_utf8.end());
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path_w.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        WINHTTP_FLAG_SECURE);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        res.error = "Could not open HTTP request.";
        return res;
    }
    const wchar_t* hdr = L"Accept: application/vnd.github+json\r\n";
    BOOL sent = WinHttpSendRequest(hReq, hdr, static_cast<DWORD>(-1L),
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hReq, nullptr);
    std::string body;
    DWORD status = 0;
    if (sent) {
        DWORD sz = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0 && body.size() < 262144) {
            std::string chunk(avail, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) break;
            chunk.resize(read);
            body += chunk;
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (!sent) {
        res.error = "Network request failed.";
        return res;
    }
    if (status == 404) {
        res.ok = true;
        res.update_available = false;
        res.latest_version = std::string(current_version);
        return res;
    }
    if (status != 200) {
        res.error = "HTTP " + std::to_string(status);
        return res;
    }
    json::Value val;
    std::string perr;
    if (!json::Parse(body, val, perr) || !val.IsObject()) {
        res.error = "Malformed release JSON.";
        return res;
    }
    if (const json::Value* tag = val.Find("tag_name"); tag && tag->IsString()) {
        res.latest_version = tag->string_val;
    }
    if (const json::Value* url = val.Find("html_url"); url && url->IsString()) {
        res.release_url = url->string_val;
    }
    res.ok = true;
    res.update_available = !res.latest_version.empty() && IsVersionNewer(res.latest_version, current_version);
    return res;
#else
    (void)repo_slug;
    res.ok = false;
    res.error = "Open releases page to check for updates.";
    return res;
#endif
}

bool CreateLauncherDesktopShortcut(
    const std::filesystem::path& launcher_exe,
    std::string& message_out) {
#if defined(_WIN32)
    wchar_t desktop[MAX_PATH] = {};
    if (SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, desktop) != S_OK) {
        message_out = "Could not locate Desktop folder.";
        return false;
    }
    const std::filesystem::path lnk = std::filesystem::path(desktop) / "Blackwall Launcher.lnk";
    const std::wstring exe_w = launcher_exe.wstring();
    const std::wstring dir_w = launcher_exe.parent_path().wstring();
    const std::wstring lnk_w = lnk.wstring();
    auto esc_ps = [](std::wstring_view ws) {
        std::wstring out;
        for (wchar_t c : ws) {
            if (c == L'\'') out += L"''";
            else out.push_back(c);
        }
        return out;
    };
    const std::wstring cmd =
        L"powershell.exe -NoProfile -WindowStyle Hidden -Command \""
        L"$s=(New-Object -ComObject WScript.Shell).CreateShortcut('" + esc_ps(lnk_w) + L"');"
        L"$s.TargetPath='" + esc_ps(exe_w) + L"';"
        L"$s.WorkingDirectory='" + esc_ps(dir_w) + L"';"
        L"$s.IconLocation='" + esc_ps(exe_w) + L",0';"
        L"$s.Save()\"";
    std::vector<wchar_t> cmd_buf(cmd.begin(), cmd.end());
    cmd_buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd_buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        message_out = "Could not create shortcut.";
        return false;
    }
    WaitForSingleObject(pi.hProcess, 8000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (exit_code != 0) {
        message_out = "Shortcut creation failed.";
        return false;
    }
    message_out = "Desktop shortcut created.";
    return true;
#else
    (void)launcher_exe;
    message_out = "Desktop shortcuts are supported on Windows.";
    return false;
#endif
}

bool RemoveLauncherDesktopShortcut(std::string& message_out) {
#if defined(_WIN32)
    wchar_t desktop[MAX_PATH] = {};
    if (SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, desktop) != S_OK) {
        message_out = "Could not locate Desktop folder.";
        return false;
    }
    const std::filesystem::path lnk = std::filesystem::path(desktop) / "Blackwall Launcher.lnk";
    std::error_code ec;
    if (!std::filesystem::exists(lnk, ec)) {
        message_out = "No desktop shortcut found.";
        return true;
    }
    if (!std::filesystem::remove(lnk, ec) || ec) {
        message_out = "Could not remove desktop shortcut.";
        return false;
    }
    message_out = "Desktop shortcut removed.";
    return true;
#else
    message_out = "Desktop shortcuts are supported on Windows.";
    return false;
#endif
}

}  // namespace lilith
