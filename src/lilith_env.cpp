// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_env.hpp"
#include "lilith_json.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
extern char** environ;
#endif

namespace lilith {

namespace {

std::string ToUpperAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

bool StartsWithCaseInsensitive(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(text[i])) !=
            std::toupper(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

bool EqualsCaseInsensitive(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(a[i])) !=
            std::toupper(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool IsManagedSwitch(std::string_view key) {
    for (const auto& row : GetEnvMappingTable()) {
        if (EqualsCaseInsensitive(key, row.runner_switch)) {
            return true;
        }
    }
    return false;
}

bool IsManagedCompatSwitch(std::string_view key) {
    static const char* const kCompatSwitches[] = {
        "BWCOMPAT_ENGINE",
        "BWCOMPAT_CONSOLE",
        "BWCOMPAT_GAME_DIR",
        "BWCOMPAT_CACHE_DIR",
        "BWCOMPAT_DATA_DIR",
        "BWCOMPAT_MODS_DIR",
        "BWCOMPAT_NO_MODS",
        "BWCOMPAT_FRAME_RATE",
        "BWCOMPAT_RESOLUTION",
        "BWCOMPAT_DISPLAY",
        "BWCOMPAT_DISPLAY_MODE",
        "BWCOMPAT_HUD_PLACEMENT",
        "BWCOMPAT_F10_STYLE",
        "BWCOMPAT_NR_STYLE",
        "BWCOMPAT_NR_PRESET",
        "BWCOMPAT_VSYNC",
        "BWCOMPAT_NO_TEARING",
        "BWCOMPAT_SMOOTH_FRAME_PACING",
        "BWCOMPAT_HDR",
        "BWCOMPAT_HDR_PAPER_WHITE",
        "BWCOMPAT_HDR_PEAK_NITS",
        "BWCOMPAT_ULTRAWIDE",
        "BWCOMPAT_HIDE_PIPELINE_BANNER",
        "BWCOMPAT_PERF_OVERLAY",
        "BWCOMPAT_PANEL_SCALE",
        "BWCOMPAT_PANEL_OPACITY",
        "BWCOMPAT_PANEL_CORNER",
        "BWCOMPAT_OVERLAY_THEME",
        "BWCOMPAT_GAME_LANGUAGE",
        "BWCOMPAT_UPSCALER",
        "BWCOMPAT_UPSCALER_SCALE",
        "BWCOMPAT_DLSS_PRESET",
        "BWCOMPAT_DLSS_RR_PRESET",
        "BWCOMPAT_DLSS_RR_SCALE",
        "BWCOMPAT_DLSS_INT8",
        "BWCOMPAT_DLSS_INT8_FG_ENGINE",
        "BWCOMPAT_DLSS_PATH",
        "BWCOMPAT_FSR_PATH",
        "BWCOMPAT_XESS_PATH",
        "BWCOMPAT_MFG_UNLOCKER",
        "BWCOMPAT_SHADER_REPLACE",
        "BWCOMPAT_SHARPENING",
        "BWCOMPAT_SHARPENER",
        "BWCOMPAT_FRAME_GENERATION",
        "BWCOMPAT_FRAME_GENERATOR",
        "BWCOMPAT_REFLEX",
        "BWCOMPAT_FRAME_WARP_MAX_DEG",
        "BWCOMPAT_RR",
        "BWCOMPAT_RR_RAW_TITLE",
        "BWCOMPAT_NEURAL_RENDERING",
        "BWCOMPAT_TEXTURE_DETAIL",
        "BWCOMPAT_ANISO_16",
        "BWCOMPAT_FULL_REFLECTIONS",
        "BWCOMPAT_DRAW_SCALE",
        "BWCOMPAT_CROWD_DENSITY",
        "BWCOMPAT_TRAFFIC_DENSITY",
        "BWCOMPAT_DEPTH_OF_FIELD",
        "BWCOMPAT_VIGNETTE",
        "BWCOMPAT_AIM_VIGNETTE",
        "BWCOMPAT_DARK_EDGES",
        "BWCOMPAT_HEAT_HAZE",
        "BWCOMPAT_YELLOW_FILTER",
        "BWCOMPAT_RAIN_FIX",
        "BWCOMPAT_WEATHER_FIX",
        "BWCOMPAT_SHADOW_FIX",
        "BWCOMPAT_KILLS_GO_ON",
        "BWCOMPAT_STEADY_INDIRECT_LIGHT",
        "BWCOMPAT_FIRST_PERSON",
        "BWCOMPAT_TREE_TESSELLATION_ALLOW",
        "BWCOMPAT_ALLOW_TAA_OFF",
        "BWCOMPAT_ASYNC_COMPUTE",
        "BWCOMPAT_LARGE_PAGES",
        "BWCOMPAT_PC_RENDER_GPU_UPLOAD",
        "BWCOMPAT_SUBRENDER_WORKERS",
        "BWCOMPAT_LAZY_PIPELINES",
        "BWCOMPAT_D3D12_DRED",
        "BWCOMPAT_MIP_BIAS",
        "BWCOMPAT_CACHE_MAX_GB",
        "BWCOMPAT_STREAM_BUDGET_MB",
        "BWCOMPAT_CARD_BUDGET_MB",
        "BWCOMPAT_KEPT_MIPS_MB",
        "BWCOMPAT_DSTORAGE_CACHE_GB",
        "BWCOMPAT_AUDIO_HEADPHONES",
        "BWCOMPAT_AUDIO_BUFFER_MS",
        "BWCOMPAT_AUDIO_MMCSS",
        "BWCOMPAT_MNK",
        "BWCOMPAT_MNK_BINDINGS",
        "BWCOMPAT_DS_HAPTICS",
        "BWCOMPAT_DS_TRIGGERS",
        "BWCOMPAT_DS_TRIGGER_STRENGTH",
        "BWCOMPAT_DS_TRIGGER_RUMBLE",
        "BWCOMPAT_DS_SDL",
        "BWCOMPAT_DS_TOUCHPAD",
        "BWCOMPAT_DS_SPEAKER",
        "BWCOMPAT_DS_BT_SPEAKER",
        "BWCOMPAT_DS_POLICE_RADIO",
        "BWCOMPAT_DS_SPEAKER_GAIN_DB",
        "BWCOMPAT_DS_LIGHTBAR",
        "BWCOMPAT_DS_PS5_FEEL",
        "BWCOMPAT_XBOX_LED",
        "BWCOMPAT_ACHIEVEMENTS",
        "BWCOMPAT_ACHIEVEMENT_TOASTS",
    };
    for (const char* name : kCompatSwitches) {
        if (EqualsCaseInsensitive(key, name)) {
            return true;
        }
    }
    return false;
}

bool IsSecretLikeKey(std::string_view key) {
    const std::string upper = ToUpperAscii(key);
    return upper.find("SECRET") != std::string::npos ||
           upper.find("TOKEN") != std::string::npos ||
           upper.find("PASSWORD") != std::string::npos ||
           upper.find("API_KEY") != std::string::npos ||
           upper.find("PRIVATE_KEY") != std::string::npos;
}

std::string ComputeFnv1a64Hex(const std::vector<std::pair<std::string, std::string>>& items) {
    std::uint64_t hash = 14695981039346656037ULL;
    constexpr std::uint64_t kPrime = 1099511628211ULL;
    auto feed = [&](std::string_view sv) {
        for (unsigned char c : sv) {
            hash ^= c;
            hash *= kPrime;
        }
    };
    for (const auto& kv : items) {
        feed(kv.first);
        feed("=");
        feed(kv.second);
        feed("\n");
    }
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
    return std::string(buf);
}

std::string ExtractExecutableAttrFromXml(const std::filesystem::path& xml_path) {
    std::ifstream in(xml_path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();
    const std::string key = "Executable=\"";
    std::size_t pos = 0;
    while ((pos = content.find(key, pos)) != std::string::npos) {
        const std::size_t start = pos + key.size();
        const std::size_t end = content.find('"', start);
        if (end == std::string::npos) break;
        const std::string val = content.substr(start, end - start);
        if (!val.empty()) return val;
        pos = end + 1;
    }
    return {};
}

std::string ResolveCompatExecutable(const std::string& package_dir, const std::string& compat_exe_path) {
    if (!compat_exe_path.empty()) return compat_exe_path;
    if (package_dir.empty()) return {};
    std::error_code ec;
    const std::filesystem::path pkg(package_dir);
    if (!std::filesystem::exists(pkg, ec) || ec) return package_dir;
    if (std::filesystem::is_regular_file(pkg, ec) && !ec) return package_dir;
    if (!std::filesystem::is_directory(pkg, ec) || ec) return package_dir;

    // 1. Prefer Executable="..." declared in appxmanifest.xml / MicrosoftGame.config.
    for (const auto& entry : std::filesystem::directory_iterator(pkg, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        std::string fname = entry.path().filename().string();
        std::transform(fname.begin(), fname.end(), fname.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (fname == "appxmanifest.xml" || fname == "microsoftgame.config") {
            const std::string exe_rel = ExtractExecutableAttrFromXml(entry.path());
            if (!exe_rel.empty()) {
                const std::filesystem::path cand = pkg / exe_rel;
                std::error_code ec2;
                if (std::filesystem::exists(cand, ec2) && std::filesystem::is_regular_file(cand, ec2)) {
                    return cand.string();
                }
            }
        }
    }

    // 2. Fallback: largest top-level game executable (skip helpers/launchers).
    std::filesystem::path best_exe;
    std::uintmax_t best_size = 0;
    ec.clear();
    for (const auto& entry : std::filesystem::directory_iterator(pkg, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        std::string ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext != ".exe") continue;
        std::string stem = entry.path().stem().string();
        std::transform(stem.begin(), stem.end(), stem.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (stem.find("crash") != std::string::npos ||
            stem.find("unins") != std::string::npos ||
            stem.find("setup") != std::string::npos ||
            stem.find("lilith") != std::string::npos ||
            stem.find("bwcompat") != std::string::npos ||
            stem.find("blackwall") != std::string::npos) {
            continue;
        }
        const std::uintmax_t sz = entry.file_size(ec);
        if (!ec && sz > best_size) {
            best_size = sz;
            best_exe = entry.path();
        }
    }
    return best_exe.empty() ? package_dir : best_exe.string();
}

std::string QuoteArg(std::string_view arg) {
    if (arg.empty()) {
        return "\"\"";
    }
    const bool needs_quotes =
        arg.find_first_of(" \t\n\v\"") != std::string_view::npos;
    if (!needs_quotes) {
        return std::string(arg);
    }
    std::string out;
    out.push_back('"');
    for (char c : arg) {
        if (c == '"') {
            out += "\\\"";
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

bool HasFsrLoader(const std::filesystem::path& dir) {
    std::error_code ec;
    return !dir.empty() &&
           std::filesystem::is_regular_file(dir / "amd_fidelityfx_loader_dx12.dll", ec) && !ec;
}

}  // namespace

// Finds the folder that holds AMD's PC FSR runtime (amd_fidelityfx_loader_dx12.dll).
// Used when the launcher's FSR path field is empty.
std::string FindFsrRuntimeDir(const LauncherConfig& cfg) {
    auto exeDir = [](const std::string& exe) {
        return exe.empty() ? std::filesystem::path{} : std::filesystem::path(exe).parent_path();
    };
    const auto runnerDir = exeDir(cfg.runner_path);
    const auto pkgDir = std::filesystem::path(cfg.package_dir);
    std::vector<std::filesystem::path> candidates;
    auto add = [&](const std::filesystem::path& p) {
        if (!p.empty()) candidates.push_back(p);
    };
    add(runnerDir);
    add(runnerDir / "fsr");
    add(pkgDir);
    add(pkgDir / "fsr");
#if defined(_WIN32)
    wchar_t mod[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, mod, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        const auto appDir = std::filesystem::path(mod).parent_path();
        add(appDir);
        add(appDir / "fsr");
    }
#endif
    for (const auto& c : candidates) {
        if (HasFsrLoader(c)) return c.string();
    }
    // One level of siblings beside the game folder or runner folder: a
    // sibling "<name>/fsr" carrying the loader is accepted.
    auto scanSiblings = [&](const std::filesystem::path& base) -> std::string {
        std::error_code ec;
        if (base.empty() || !std::filesystem::is_directory(base, ec) || ec) return {};
        for (const auto& entry : std::filesystem::directory_iterator(base, ec)) {
            if (ec) break;
            std::error_code ec2;
            if (!entry.is_directory(ec2) || ec2) continue;
            if (HasFsrLoader(entry.path() / "fsr")) return (entry.path() / "fsr").string();
            if (HasFsrLoader(entry.path())) return entry.path().string();
        }
        return {};
    };
    if (const auto d = scanSiblings(pkgDir.parent_path()); !d.empty()) return d;
    if (const auto d = scanSiblings(runnerDir.parent_path()); !d.empty()) return d;
    return {};
}

const std::vector<EnvMappingRow>& GetEnvMappingTable() {
    static const std::vector<EnvMappingRow> kTable = {
        {"gpu_backend", "BLACKWALL_GPU_BACKEND", "enum", "d3d12 (unset)", "d3d12, vulkan", "play, warm-up"},
        {"frame_cap", "BLACKWALL_FCAP", "integer", "-1 (unset)", "[-1, 1000]", "play"},
        {"pipeline_workers", "BLACKWALL_PIPELINE_WORKERS", "integer", "0 (unset)", "[0, 128]", "play, warm-up"},
        {"save_root", "BLACKWALL_SAVE_ROOT", "path", "unset", "absolute directory", "play"},
        {"safe_mode", "BLACKWALL_SAFE_MODE", "bool", "false (unset)", "1 or unset", "play"},
        {"dred_enabled", "BLACKWALL_DRED", "bool", "false (unset)", "1 or unset", "play"},
        {"unclean_end_dir", "BLACKWALL_UNCLEAN_END_DIR", "path", "unset", "absolute directory", "play"},
    };
    return kTable;
}

const char* LaunchStageName(LaunchStage stage) {
    switch (stage) {
        case LaunchStage::kPlay: return "play";
        case LaunchStage::kWarmup: return "warm-up";
        case LaunchStage::kDoctor: return "diagnostics";
    }
    return "play";
}

std::vector<std::pair<std::string, std::string>> CaptureProcessEnvironment() {
    std::vector<std::pair<std::string, std::string>> out;
#if defined(_WIN32)
    LPWCH env_block = GetEnvironmentStringsW();
    if (env_block == nullptr) {
        return out;
    }
    for (const wchar_t* cur = env_block; *cur != L'\0';) {
        const std::wstring entry(cur);
        cur += entry.size() + 1;
        const std::size_t eq = entry.find(L'=');
        if (eq == std::wstring::npos || eq == 0) {
            continue;
        }
        auto to_utf8 = [](const std::wstring& ws) -> std::string {
            if (ws.empty()) {
                return {};
            }
            const int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
            if (len <= 0) {
                return {};
            }
            std::string s(static_cast<std::size_t>(len), '\0');
            WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), s.data(), len, nullptr, nullptr);
            return s;
        };
        out.emplace_back(to_utf8(entry.substr(0, eq)), to_utf8(entry.substr(eq + 1)));
    }
    FreeEnvironmentStringsW(env_block);
#else
    if (environ != nullptr) {
        for (char** cur = environ; *cur != nullptr; ++cur) {
            const std::string_view entry(*cur);
            const std::size_t eq = entry.find('=');
            if (eq == std::string_view::npos || eq == 0) {
                continue;
            }
            out.emplace_back(std::string(entry.substr(0, eq)), std::string(entry.substr(eq + 1)));
        }
    }
#endif
    return out;
}

EnvBuildResult BuildChildEnvironment(
    const LauncherConfig& cfg,
    const std::vector<std::pair<std::string, std::string>>& inherited_env,
    const std::filesystem::path& unclean_end_dir) {
    EnvBuildResult result;

    const bool is_compat = (cfg.engine == "compatibility");

    // ENV-1, ENV-2, ENV-3: Strip LILITH_* and managed switches for the active engine,
    // while preserving user-defined switches outside the managed set.
    for (const auto& kv : inherited_env) {
        if (kv.first.empty()) {
            continue;
        }
        if (StartsWithCaseInsensitive(kv.first, kLauncherEnvPrefix)) {
            continue;
        }
        if (is_compat ? IsManagedCompatSwitch(kv.first) : IsManagedSwitch(kv.first)) {
            continue;
        }
        if (EqualsCaseInsensitive(kv.first, "NO_COLOR") ||
            EqualsCaseInsensitive(kv.first, "BWCOMPAT_PLAY_ONLINE") ||
            EqualsCaseInsensitive(kv.first, "FASTERMP_NO_ANALYTICS") ||
            EqualsCaseInsensitive(kv.first, "SIXM_LAUNCH_JOIN")) {
            continue;
        }
        result.env.push_back(kv);
    }

    if (is_compat) {
        const std::filesystem::path profile_dir =
            EngineProfileDir(std::filesystem::path(cfg.data_root), "compatibility");
        if (!cfg.package_dir.empty()) {
            result.env.emplace_back("BWCOMPAT_GAME_DIR", cfg.package_dir);
        }
        if (!cfg.cache_root.empty()) {
            result.env.emplace_back("BWCOMPAT_CACHE_DIR",
                                    (std::filesystem::path(cfg.cache_root) / "compatibility").string());
        } else if (!cfg.data_root.empty()) {
            result.env.emplace_back("BWCOMPAT_CACHE_DIR", (profile_dir / "cache").string());
        }
        if (!cfg.data_root.empty()) {
            result.env.emplace_back("BWCOMPAT_DATA_DIR", (profile_dir / "data").string());
        }
        if (cfg.compat_renderer == "native") {
            result.env.emplace_back("BWCOMPAT_ENGINE", "native");
        } else if (cfg.compat_renderer == "translated") {
            result.env.emplace_back("BWCOMPAT_ENGINE", "classic");
        }
        // F10-editable settings live in data/<TITLE_ID>/settings.ini (synced by
        // SyncCompatSettingsIni and pulled back on exit by PullCompatSettingsIni)
        // so bwcompat leaves every F10 row unlocked instead of showing `env`.
        auto emit_if_not = [&](const char* key, const std::string& val, std::string_view skip_val) {
            if (!val.empty() && val != skip_val) {
                result.env.emplace_back(key, val);
            }
        };
        auto emit_bool = [&](const char* key, bool on) {
            if (on) {
                result.env.emplace_back(key, "1");
            }
        };
        auto emit_tri_01 = [&](const char* key, const std::string& val) {
            if (val == "on") result.env.emplace_back(key, "1");
            else if (val == "off") result.env.emplace_back(key, "0");
        };
        if (cfg.compat_console == "series-s") {
            result.env.emplace_back("BWCOMPAT_CONSOLE", "series-s");
        }
        if (!cfg.compat_mods_dir.empty()) {
            result.env.emplace_back("BWCOMPAT_MODS_DIR", cfg.compat_mods_dir);
        } else if (!cfg.data_root.empty()) {
            // Keep bwcompat pointed at the same profile mods folder the Mods
            // tab manages, so user-installed mods load without extra setup.
            result.env.emplace_back("BWCOMPAT_MODS_DIR", (profile_dir / "mods").string());
        }
        emit_bool("BWCOMPAT_NO_MODS", cfg.compat_no_mods);
        if (!cfg.compat_fsr_path.empty()) {
            result.env.emplace_back("BWCOMPAT_FSR_PATH", cfg.compat_fsr_path);
        } else if (const std::string fsr_dir = FindFsrRuntimeDir(cfg); !fsr_dir.empty()) {
            result.env.emplace_back("BWCOMPAT_FSR_PATH", fsr_dir);
        }
        if (!cfg.compat_xess_path.empty()) {
            result.env.emplace_back("BWCOMPAT_XESS_PATH", cfg.compat_xess_path);
        }
        if (!cfg.compat_dlss_path.empty()) {
            result.env.emplace_back("BWCOMPAT_DLSS_PATH", cfg.compat_dlss_path);
        }
        if (!cfg.compat_mfg_unlocker.empty()) {
            result.env.emplace_back("BWCOMPAT_MFG_UNLOCKER", cfg.compat_mfg_unlocker);
        }
        if (!cfg.compat_shader_replace.empty()) {
            result.env.emplace_back("BWCOMPAT_SHADER_REPLACE", cfg.compat_shader_replace);
        }
        if (!cfg.compat_bindings_path.empty()) {
            result.env.emplace_back("BWCOMPAT_MNK_BINDINGS", cfg.compat_bindings_path);
        }
        // BWCOMPAT_RESOLUTION stays env-driven because bwcompat's output_size()
        // and unlisted-resolution ultrawide patcher read it only from env.
        emit_if_not("BWCOMPAT_RESOLUTION", cfg.compat_resolution, "auto");
        emit_if_not("BWCOMPAT_DISPLAY", cfg.compat_display, "auto");
        emit_if_not("BWCOMPAT_VSYNC", cfg.compat_vsync, "auto");
        if (cfg.compat_allow_tearing == "off") {
            result.env.emplace_back("BWCOMPAT_NO_TEARING", "1");
        } else if (cfg.compat_allow_tearing == "on") {
            result.env.emplace_back("BWCOMPAT_NO_TEARING", "0");
        }
        emit_tri_01("BWCOMPAT_SMOOTH_FRAME_PACING", cfg.compat_smooth_frame_pacing);
        if (cfg.compat_hdr_peak_nits > 0) {
            result.env.emplace_back("BWCOMPAT_HDR_PEAK_NITS", std::to_string(cfg.compat_hdr_peak_nits));
        }
        emit_bool("BWCOMPAT_ULTRAWIDE", cfg.compat_ultrawide);
        emit_bool("BWCOMPAT_HIDE_PIPELINE_BANNER", cfg.compat_hide_pipeline_banner);
        emit_bool("BWCOMPAT_PERF_OVERLAY", cfg.compat_perf_overlay);
        emit_if_not("BWCOMPAT_PANEL_CORNER", cfg.compat_panel_corner, "auto");
        emit_if_not("BWCOMPAT_OVERLAY_THEME", cfg.compat_overlay_theme, "blackwall");
        emit_if_not("BWCOMPAT_GAME_LANGUAGE", cfg.compat_game_language, "auto");
        emit_if_not("BWCOMPAT_DLSS_PRESET", cfg.compat_dlss_preset, "default");
        emit_if_not("BWCOMPAT_DLSS_INT8", cfg.compat_dlss_int8, "off");
        if (cfg.compat_dlss_int8 != "off" && cfg.compat_dlss_int8_fg_engine == "xess") {
            result.env.emplace_back("BWCOMPAT_DLSS_INT8_FG_ENGINE", "xess");
        }
        emit_bool("BWCOMPAT_ANISO_16", cfg.compat_aniso_16);
        emit_tri_01("BWCOMPAT_WEATHER_FIX", cfg.compat_weather_fix);
        emit_bool("BWCOMPAT_SHADOW_FIX", cfg.compat_shadow_fix);
        if (cfg.compat_amd_foliage_fix) {
            result.env.emplace_back("BWCOMPAT_KILLS_GO_ON", "all");
        }
        emit_bool("BWCOMPAT_STEADY_INDIRECT_LIGHT", cfg.compat_steady_light);
        if (cfg.compat_tree_tessellation == "on") {
            result.env.emplace_back("BWCOMPAT_TREE_TESSELLATION_ALLOW", "1");
        }
        emit_tri_01("BWCOMPAT_ALLOW_TAA_OFF", cfg.compat_allow_taa_off);
        emit_if_not("BWCOMPAT_ASYNC_COMPUTE", cfg.compat_async_compute, "auto");
        emit_bool("BWCOMPAT_LARGE_PAGES", cfg.compat_large_pages);
        if (cfg.compat_gpu_upload == "off") {
            result.env.emplace_back("BWCOMPAT_PC_RENDER_GPU_UPLOAD", "0");
        }
        if (cfg.compat_subrender_workers >= 5) {
            result.env.emplace_back("BWCOMPAT_SUBRENDER_WORKERS", std::to_string(cfg.compat_subrender_workers));
        }
        emit_tri_01("BWCOMPAT_LAZY_PIPELINES", cfg.compat_lazy_pipelines);
        if (cfg.compat_dred != "off" && !cfg.compat_dred.empty()) {
            result.env.emplace_back("BWCOMPAT_D3D12_DRED", cfg.compat_dred);
        }
        if (!cfg.compat_mip_bias.empty()) {
            result.env.emplace_back("BWCOMPAT_MIP_BIAS", cfg.compat_mip_bias);
        }
        if (cfg.compat_cache_max_gb > 0) {
            result.env.emplace_back("BWCOMPAT_CACHE_MAX_GB", std::to_string(cfg.compat_cache_max_gb));
        }
        if (cfg.compat_stream_budget_mb > 0) {
            result.env.emplace_back("BWCOMPAT_STREAM_BUDGET_MB", std::to_string(cfg.compat_stream_budget_mb));
        }
        if (cfg.compat_card_budget_mb > 0) {
            result.env.emplace_back("BWCOMPAT_CARD_BUDGET_MB", std::to_string(cfg.compat_card_budget_mb));
        }
        if (cfg.compat_kept_mips_mb > 0) {
            result.env.emplace_back("BWCOMPAT_KEPT_MIPS_MB", std::to_string(cfg.compat_kept_mips_mb));
        }
        if (cfg.compat_dstorage_cache_gb > 0) {
            result.env.emplace_back("BWCOMPAT_DSTORAGE_CACHE_GB", std::to_string(cfg.compat_dstorage_cache_gb));
        }
        emit_if_not("BWCOMPAT_AUDIO_HEADPHONES", cfg.compat_audio_headphones, "auto");
        if (cfg.compat_audio_buffer_ms >= 10) {
            result.env.emplace_back("BWCOMPAT_AUDIO_BUFFER_MS", std::to_string(cfg.compat_audio_buffer_ms));
        }
        emit_tri_01("BWCOMPAT_AUDIO_MMCSS", cfg.compat_audio_mmcss);
        emit_tri_01("BWCOMPAT_MNK", cfg.compat_mnk);
        emit_if_not("BWCOMPAT_DS_HAPTICS", cfg.compat_ds_haptics, "auto");
        emit_if_not("BWCOMPAT_DS_TRIGGERS", cfg.compat_ds_triggers, "auto");
        emit_if_not("BWCOMPAT_DS_TRIGGER_STRENGTH", cfg.compat_ds_trigger_strength, "auto");
        emit_tri_01("BWCOMPAT_DS_TRIGGER_RUMBLE", cfg.compat_ds_trigger_rumble);
        emit_tri_01("BWCOMPAT_DS_SDL", cfg.compat_ds_sdl);
        emit_if_not("BWCOMPAT_DS_TOUCHPAD", cfg.compat_ds_touchpad, "auto");
        emit_if_not("BWCOMPAT_DS_SPEAKER", cfg.compat_ds_speaker, "auto");
        emit_tri_01("BWCOMPAT_DS_BT_SPEAKER", cfg.compat_ds_bt_speaker);
        emit_tri_01("BWCOMPAT_DS_POLICE_RADIO", cfg.compat_ds_police_radio);
        if (cfg.compat_ds_speaker_gain_db != 0) {
            result.env.emplace_back("BWCOMPAT_DS_SPEAKER_GAIN_DB", std::to_string(cfg.compat_ds_speaker_gain_db));
        }
        emit_if_not("BWCOMPAT_DS_LIGHTBAR", cfg.compat_ds_lightbar, "auto");
        emit_if_not("BWCOMPAT_DS_PS5_FEEL", cfg.compat_ds_ps5_feel, "auto");
        emit_if_not("BWCOMPAT_XBOX_LED", cfg.compat_xbox_led, "auto");
        emit_tri_01("BWCOMPAT_ACHIEVEMENTS", cfg.compat_achievements);
        emit_tri_01("BWCOMPAT_ACHIEVEMENT_TOASTS", cfg.compat_achievement_toasts);
        // Custom user BWCOMPAT_* overrides separated by semicolons.
        if (!cfg.compat_custom_env.empty()) {
            std::size_t pos = 0;
            while (pos < cfg.compat_custom_env.size()) {
                const std::size_t semi = cfg.compat_custom_env.find(';', pos);
                std::string_view part = (semi == std::string::npos)
                    ? std::string_view(cfg.compat_custom_env).substr(pos)
                    : std::string_view(cfg.compat_custom_env).substr(pos, semi - pos);
                while (!part.empty() && std::isspace(static_cast<unsigned char>(part.front()))) part.remove_prefix(1);
                while (!part.empty() && std::isspace(static_cast<unsigned char>(part.back()))) part.remove_suffix(1);
                const std::size_t eq = part.find('=');
                if (eq != std::string_view::npos && eq > 0) {
                    std::string k = ToUpperAscii(part.substr(0, eq));
                    while (!k.empty() && std::isspace(static_cast<unsigned char>(k.back()))) k.pop_back();
                    std::string_view v = part.substr(eq + 1);
                    while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front()))) v.remove_prefix(1);
                    if (StartsWithCaseInsensitive(k, "BWCOMPAT_") && !k.empty()) {
                        result.env.emplace_back(std::move(k), std::string(v));
                    }
                }
                if (semi == std::string::npos) break;
                pos = semi + 1;
            }
        }
        (void)unclean_end_dir;
    } else {
        // Write back non-default managed switches only (ENV-2).
        if (cfg.gpu_backend == "vulkan") {
            result.env.emplace_back("BLACKWALL_GPU_BACKEND", "vulkan");
        }
        if (cfg.frame_cap >= 0) {
            result.env.emplace_back("BLACKWALL_FCAP", std::to_string(cfg.frame_cap));
        }
        if (cfg.pipeline_workers > 0) {
            result.env.emplace_back("BLACKWALL_PIPELINE_WORKERS", std::to_string(cfg.pipeline_workers));
        }
        if (!cfg.save_root.empty()) {
            result.env.emplace_back("BLACKWALL_SAVE_ROOT", cfg.save_root);
        }
        if (cfg.safe_mode) {
            result.env.emplace_back("BLACKWALL_SAFE_MODE", "1");
        }
        if (cfg.dred_enabled) {
            result.env.emplace_back("BLACKWALL_DRED", "1");
        }
        if (!unclean_end_dir.empty()) {
            result.env.emplace_back("BLACKWALL_UNCLEAN_END_DIR", unclean_end_dir.string());
        }
    }

    // ENV-5: Colour is turned off.
    result.env.emplace_back("NO_COLOR", "1");

    std::sort(result.env.begin(), result.env.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    for (const auto& kv : result.env) {
        if (is_compat ? StartsWithCaseInsensitive(kv.first, "BWCOMPAT_")
                      : StartsWithCaseInsensitive(kv.first, "BLACKWALL_")) {
            result.blackwall_switches.push_back(kv);
        }
    }
    result.env_hash = ComputeFnv1a64Hex(result.blackwall_switches);
    return result;
}

StageCommand BuildStageCommand(
    LaunchStage stage,
    const LauncherConfig& cfg,
    const std::filesystem::path& book_dir,
    bool dry_run,
    const std::filesystem::path& run_dir) {
    StageCommand cmd;
    cmd.stage = stage;
    const bool is_compat = (cfg.engine == "compatibility");
    cmd.executable = cfg.runner_path.empty() ? (is_compat ? "bwcompat" : "blackwall") : cfg.runner_path;

    if (is_compat) {
        switch (stage) {
            case LaunchStage::kPlay: {
                const std::string target = ResolveCompatExecutable(cfg.package_dir, cfg.compat_exe_path);
                cmd.args.push_back("run");
                cmd.args.push_back(target);
                cmd.args.push_back("--execute");
                cmd.args.push_back("--unimplemented");
                cmd.args.push_back("trap");
                cmd.args.push_back("--console");
                cmd.args.push_back(cfg.compat_console == "series-s" ? "series-s" : "series-x");
                if (cfg.compat_stream_budget_mb > 0) {
                    cmd.args.push_back("--stream-budget");
                    cmd.args.push_back(std::to_string(cfg.compat_stream_budget_mb));
                }
                if (cfg.compat_card_budget_mb > 0) {
                    cmd.args.push_back("--card-budget");
                    cmd.args.push_back(std::to_string(cfg.compat_card_budget_mb));
                }
                cmd.below_normal_priority = false;
                break;
            }
            case LaunchStage::kWarmup: {
                cmd.args.push_back("prepare-shaders");
                if (!book_dir.empty()) {
                    cmd.args.push_back(book_dir.string());
                } else if (!cfg.package_dir.empty()) {
                    cmd.args.push_back(cfg.package_dir);
                }
                cmd.args.push_back("--prepare-mode");
                cmd.args.push_back(dry_run ? "fast"
                                           : (cfg.compat_prepare_mode.empty() ? "full" : cfg.compat_prepare_mode));
                if (cfg.compat_renderer == "native") {
                    cmd.args.push_back("--native");
                }
                const int warmup_jobs = cfg.shader_thread_cap > 0 ? cfg.shader_thread_cap : cfg.pipeline_workers;
                if (warmup_jobs > 0) {
                    cmd.args.push_back("--jobs");
                    cmd.args.push_back(std::to_string(warmup_jobs));
                }
                cmd.below_normal_priority = true;
                break;
            }
            case LaunchStage::kDoctor:
                cmd.args.push_back("config");
                cmd.below_normal_priority = false;
                break;
        }
    } else {
        switch (stage) {
            case LaunchStage::kPlay:
                cmd.args.push_back("boot");
                cmd.args.push_back(cfg.package_dir);
                if (!run_dir.empty()) {
                    cmd.args.push_back("--run-dir");
                    cmd.args.push_back(run_dir.string());
                }
                if (cfg.safe_mode) {
                    cmd.args.push_back("--safe-mode");
                }
                cmd.below_normal_priority = false;
                break;
            case LaunchStage::kWarmup:
                cmd.args.push_back("warm-pipeline-cache");
                cmd.args.push_back(book_dir.string());
                if (cfg.pipeline_workers > 0) {
                    cmd.args.push_back("--workers");
                    cmd.args.push_back(std::to_string(cfg.pipeline_workers));
                }
                if (dry_run) {
                    cmd.args.push_back("--dry-run");
                }
                cmd.below_normal_priority = true;
                break;
            case LaunchStage::kDoctor:
                cmd.args.push_back("--doctor");
                cmd.args.push_back("--json");
                cmd.below_normal_priority = false;
                break;
        }
    }

    cmd.command_line = QuoteArg(cmd.executable);
    for (const auto& a : cmd.args) {
        cmd.command_line.push_back(' ');
        cmd.command_line += QuoteArg(a);
    }
    return cmd;
}

void ApplyOnlinePlayEnv(EnvBuildResult& env_res, bool has_launch_join) {
    auto set_var = [&](std::string_view key, std::string value) {
        for (auto& kv : env_res.env) {
            if (EqualsCaseInsensitive(kv.first, key)) {
                kv.second = std::move(value);
                return;
            }
        }
        env_res.env.emplace_back(std::string(key), std::move(value));
    };
    set_var("BWCOMPAT_PLAY_ONLINE", "1");
    set_var("FASTERMP_NO_ANALYTICS", "1");
    if (has_launch_join) {
        set_var("SIXM_LAUNCH_JOIN", "1");
    }
}

std::string FormatDryRunPlanJson(
    const LauncherConfig& cfg,
    const StageCommand& cmd,
    const EnvBuildResult& env_res) {
    json::Value root = json::Value::MakeObject();
    root.Set("schema", json::Value::MakeString("lilith.dry-run-plan/1"));
    root.Set("engine", json::Value::MakeString(cfg.engine));
    if (cfg.engine == "compatibility") {
        root.Set("compat_renderer", json::Value::MakeString(cfg.compat_renderer));
    }
    root.Set("stage", json::Value::MakeString(LaunchStageName(cmd.stage)));
    root.Set("executable", json::Value::MakeString(cmd.executable));
    root.Set("command_line", json::Value::MakeString(cmd.command_line));
    root.Set("below_normal_priority", json::Value::MakeBool(cmd.below_normal_priority));
    root.Set("package_dir", json::Value::MakeString(cfg.package_dir));
    root.Set("env_hash", json::Value::MakeString(env_res.env_hash));

    json::Value switches = json::Value::MakeObject();
    for (const auto& kv : env_res.blackwall_switches) {
        if (IsSecretLikeKey(kv.first)) {
            switches.Set(kv.first, json::Value::MakeString("[REDACTED]"));
        } else {
            switches.Set(kv.first, json::Value::MakeString(kv.second));
        }
    }
    root.Set("environment", std::move(switches));
    return json::Serialize(root, 2);
}

}  // namespace lilith
