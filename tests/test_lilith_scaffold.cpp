// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "lilith_compat_ini.hpp"
#include "lilith_config.hpp"
#include "lilith_diag.hpp"
#include "lilith_env.hpp"
#include "lilith_i18n.hpp"
#include "lilith_import.hpp"
#include "lilith_json.hpp"
#include "lilith_multiplayer.hpp"
#include "lilith_preflight.hpp"
#include "lilith_mods.hpp"
#include "lilith_market.hpp"
#include "lilith_shaders.hpp"
#include "lilith_benchmark.hpp"
#include "lilith_selftest.hpp"
#include "lilith_runner.hpp"
#include "lilith_scaffold.hpp"
#include "lilith_update.hpp"
#include "sx_check.h"

namespace {

struct TempDirGuard {
    std::filesystem::path path;
    explicit TempDirGuard(const char* suffix) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("lilith_test_" + std::string(suffix) + "_" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~TempDirGuard() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void WriteTextFile(const std::filesystem::path& p, std::string_view text) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    SX_REQUIRE(ofs.is_open());
    ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
    SX_REQUIRE(ofs.good());
}

std::string ReadTextFile(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    SX_REQUIRE(ifs.is_open());
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

}  // namespace

int main() {
    // Single-source SemVer alignment from root VERSION into lilith_core defines.
    static_assert(lilith::kVersionMajor == LILITH_VERSION_MAJOR);
    static_assert(lilith::kVersionMinor == LILITH_VERSION_MINOR);
    static_assert(lilith::kVersionPatch == LILITH_VERSION_PATCH);
    SX_REQUIRE(std::strcmp(lilith::kVersionString, LILITH_VERSION_STRING) == 0);
    SX_REQUIRE(std::strcmp(lilith::kLicenseId, "GPL-3.0-or-later") == 0);

    const std::string banner = lilith::kVersionBanner;
    SX_REQUIRE(banner.find("Lilith ") != std::string::npos);
    SX_REQUIRE(banner.find(lilith::kVersionString) != std::string::npos);
    SX_REQUIRE(banner.find("GPL-3.0-or-later") != std::string::npos);

    // CLI argument parsing including --dry-run / --print-plan.
    {
        std::string err;
        const char* argv_default[] = {"lilith"};
        SX_REQUIRE(lilith::ParseCliArgs(1, argv_default, err) == lilith::CliAction::kRunGui);
        SX_REQUIRE(err.empty());

        const char* argv_ver[] = {"lilith", "--version"};
        SX_REQUIRE(lilith::ParseCliArgs(2, argv_ver, err) == lilith::CliAction::kPrintVersion);
        SX_REQUIRE(err.empty());

        const char* argv_help[] = {"lilith", "--help"};
        SX_REQUIRE(lilith::ParseCliArgs(2, argv_help, err) == lilith::CliAction::kPrintHelp);
        SX_REQUIRE(err.empty());

        lilith::CliOptions opts;
        const char* argv_plan[] = {"lilith", "--print-plan", "--stage", "warmup"};
        SX_REQUIRE(lilith::ParseCliArgs(4, argv_plan, opts, err) == lilith::CliAction::kDryRunPlan);
        SX_REQUIRE(opts.stage == "warmup");
        SX_REQUIRE(err.empty());

        const char* argv_bad[] = {"lilith", "--unknown-flag"};
        SX_REQUIRE(lilith::ParseCliArgs(2, argv_bad, err) == lilith::CliAction::kError);
        SX_REQUIRE(!err.empty());

        const std::string help = lilith::FormatHelpText();
        SX_REQUIRE(help.find("--version") != std::string::npos);
        SX_REQUIRE(help.find("--dry-run") != std::string::npos);
        SX_REQUIRE(help.find("--print-plan") != std::string::npos);
    }

    // Blackwall Design System v1.3.0 palette tokens and RGBA conversion.
    {
        static_assert(lilith::Palette::kBackground == 0x080808FFU);
        static_assert(lilith::Palette::kPanel == 0x121212FFU);
        static_assert(lilith::Palette::kCardGradientTop == 0x161618FFU);
        static_assert(lilith::Palette::kCardGradientBottom == 0x121213FFU);
        static_assert(lilith::Palette::kProgressTrack == 0x26262AFFU);
        static_assert(lilith::Palette::kAccentPrimary == 0xE50914FFU);
        static_assert(lilith::Palette::kAccentHover == 0xFF1F29FFU);
        static_assert(lilith::Palette::kSignalInfo == 0x22D3EEFFU);
        static_assert(lilith::Palette::kSignalWarn == 0xFBBF24FFU);
        static_assert(lilith::Palette::kSignalStage == 0xE879F9FFU);
        static_assert(lilith::Palette::kSignalPass == 0x4ADE80FFU);
        static_assert(lilith::Palette::kSignalFail == 0xF87171FFU);
        static_assert(lilith::Palette::kRadiusPill == 999.0f);
        static_assert(lilith::Palette::kAccentBarWidth == 3.0f);

        float rgba[4] = {};
        lilith::RgbaToFloat4(lilith::Palette::kAccentPrimary, rgba);
        SX_REQUIRE(std::fabs(rgba[0] - (229.0f / 255.0f)) < 1e-4f);
        SX_REQUIRE(std::fabs(rgba[1] - (9.0f / 255.0f)) < 1e-4f);
        SX_REQUIRE(std::fabs(rgba[2] - (20.0f / 255.0f)) < 1e-4f);
        SX_REQUIRE(std::fabs(rgba[3] - 1.0f) < 1e-4f);
    }

    // DPI scale clamping.
    {
        SX_REQUIRE(lilith::ClampDpiScale(std::numeric_limits<float>::quiet_NaN()) == 1.0f);
        SX_REQUIRE(lilith::ClampDpiScale(0.5f) == 1.0f);
        SX_REQUIRE(lilith::ClampDpiScale(1.0f) == 1.0f);
        SX_REQUIRE(lilith::ClampDpiScale(1.5f) == 1.5f);
        SX_REQUIRE(lilith::ClampDpiScale(2.5f) == 2.5f);
        SX_REQUIRE(lilith::ClampDpiScale(6.0f) == 4.0f);
    }

    // LC-1..LC-7: Config BOM strip, unknown-key preservation, clamping, migration, validation, atomic save.
    {
        SX_REQUIRE(lilith::GetConfigSchemaTable().size() >= 10);

        const std::string bom_json =
            "\xEF\xBB\xBF{\n"
            "  \"schema_version\": 1,\n"
            "  \"gpu_backend\": \"invalid_backend\",\n"
            "  \"frame_cap\": 9999,\n"
            "  \"pipeline_workers\": -5,\n"
            "  \"future_feature_flag\": true,\n"
            "  \"future_nested\": {\"k\": 42}\n"
            "}\n";
        const lilith::ConfigLoadResult loaded = lilith::LoadConfigFromString(bom_json);
        SX_REQUIRE(loaded.ok);
        SX_REQUIRE(loaded.modified_on_load);
        SX_REQUIRE(loaded.config.gpu_backend == "d3d12");
        SX_REQUIRE(loaded.config.frame_cap == 1000);
        SX_REQUIRE(loaded.config.pipeline_workers == 0);
        SX_REQUIRE(loaded.config.unknown_fields.size() == 2);

        const std::string roundtrip = lilith::SerializeConfig(loaded.config);
        const lilith::ConfigLoadResult clean_reload = lilith::LoadConfigFromString(roundtrip);
        SX_REQUIRE(clean_reload.ok);
        SX_REQUIRE(!clean_reload.modified_on_load);
        SX_REQUIRE(clean_reload.config.unknown_fields.size() == 2);
        SX_REQUIRE(clean_reload.config.unknown_fields[0].first == "future_feature_flag");
        SX_REQUIRE(clean_reload.config.unknown_fields[1].first == "future_nested");

        // LC-7: Legacy migration shim.
        const std::string legacy_json = R"({
            "version": 0,
            "runner_exe": "C:\\Games\\blackwall.exe",
            "package_path": "C:\\Games\\Title",
            "renderer": "vulkan"
        })";
        const lilith::ConfigLoadResult migrated = lilith::LoadConfigFromString(legacy_json);
        SX_REQUIRE(migrated.ok);
        SX_REQUIRE(migrated.migrated);
        SX_REQUIRE(migrated.modified_on_load);
        SX_REQUIRE(migrated.config.schema_version == 1);
        SX_REQUIRE(migrated.config.runner_path == "C:\\Games\\blackwall.exe");
        SX_REQUIRE(migrated.config.package_dir == "C:\\Games\\Title");
        SX_REQUIRE(migrated.config.gpu_backend == "vulkan");
    }

    // LC-4 & LC-5: Validation before save and atomic write.
    {
        TempDirGuard tmp("cfg");
        const std::filesystem::path runner_dir = tmp.path / "runner";
        const std::filesystem::path pkg_dir = tmp.path / "pkg";
        const std::filesystem::path cache_dir = tmp.path / "cache";
        const std::filesystem::path data_dir = tmp.path / "data";
        const std::filesystem::path launcher_exe = tmp.path / "lilith-launcher.exe";
#if defined(_WIN32)
        const std::filesystem::path runner_exe = runner_dir / "blackwall.exe";
#else
        const std::filesystem::path runner_exe = runner_dir / "blackwall";
#endif
        WriteTextFile(runner_exe, "stub");
        WriteTextFile(launcher_exe, "stub");
        WriteTextFile(pkg_dir / "MicrosoftGame.Config", "<Game></Game>");

        lilith::LauncherConfig cfg;
        cfg.runner_path = runner_exe.string();
        cfg.package_dir = pkg_dir.string();
        cfg.cache_root = cache_dir.string();
        cfg.data_root = data_dir.string();
        cfg.gpu_backend = "vulkan";
        cfg.frame_cap = 60;

        lilith::ConfigValidationOptions vopts;
        vopts.require_runner_path = true;
        vopts.require_package_dir = true;
        vopts.launcher_exe_path = launcher_exe;

        const std::filesystem::path cfg_path = data_dir / "lilith_config.json";
        std::vector<std::string> errs;
        SX_REQUIRE(lilith::SaveConfigToFile(cfg_path, cfg, vopts, errs));
        SX_REQUIRE(errs.empty());
        SX_REQUIRE(std::filesystem::exists(cfg_path));

        // Reject cache_root == runner_dir and leave existing file intact.
        const std::string before_content = ReadTextFile(cfg_path);
        lilith::LauncherConfig bad_cfg = cfg;
        bad_cfg.cache_root = runner_dir.string();
        SX_REQUIRE(!lilith::SaveConfigToFile(cfg_path, bad_cfg, vopts, errs));
        SX_REQUIRE(!errs.empty());
        SX_REQUIRE(ReadTextFile(cfg_path) == before_content);

        // Reject runner_path == launcher_exe.
        bad_cfg = cfg;
        bad_cfg.runner_path = launcher_exe.string();
        SX_REQUIRE(!lilith::SaveConfigToFile(cfg_path, bad_cfg, vopts, errs));
        SX_REQUIRE(!errs.empty());

        // Reject package_dir without MicrosoftGame.Config.
        const std::filesystem::path empty_pkg = tmp.path / "empty_pkg";
        std::filesystem::create_directories(empty_pkg);
        bad_cfg = cfg;
        bad_cfg.package_dir = empty_pkg.string();
        SX_REQUIRE(!lilith::SaveConfigToFile(cfg_path, bad_cfg, vopts, errs));
        SX_REQUIRE(!errs.empty());
    }

    // ENV-1..ENV-7: Unified environment builder, prefix stripping, preservation, and dry-run plan.
    {
        lilith::LauncherConfig cfg;
        cfg.engine = "blackwall";
        cfg.runner_path = "C:\\Blackwall\\blackwall.exe";
        cfg.package_dir = "C:\\Games\\HelloScarlett";
        cfg.gpu_backend = "d3d12";  // default -> must be left UNSET
        cfg.frame_cap = 120;        // non-default -> BLACKWALL_FCAP=120
        cfg.safe_mode = true;       // non-default -> BLACKWALL_SAFE_MODE=1

        const std::vector<std::pair<std::string, std::string>> inherited = {
            {"LILITH_INTERNAL_TOKEN", "secret123"},
            {"LILITH_STAGE", "old"},
            {"BLACKWALL_GPU_BACKEND", "vulkan"},        // stale managed switch -> cleared!
            {"BLACKWALL_USER_CUSTOM", "keep_me"},       // unmanaged BLACKWALL_* -> preserved!
            {"PATH", "C:\\Windows\\System32"},
        };

        const lilith::EnvBuildResult env_play = lilith::BuildChildEnvironment(cfg, inherited);
        const lilith::EnvBuildResult env_warm = lilith::BuildChildEnvironment(cfg, inherited);
        SX_REQUIRE(env_play.env_hash == env_warm.env_hash);

        auto find_env = [&](const std::string& k) -> std::string {
            for (const auto& kv : env_play.env) {
                if (kv.first == k) {
                    return kv.second;
                }
            }
            return "__UNSET__";
        };

        SX_REQUIRE(find_env("LILITH_INTERNAL_TOKEN") == "__UNSET__");
        SX_REQUIRE(find_env("LILITH_STAGE") == "__UNSET__");
        SX_REQUIRE(find_env("BLACKWALL_GPU_BACKEND") == "__UNSET__");
        SX_REQUIRE(find_env("BLACKWALL_FCAP") == "120");
        SX_REQUIRE(find_env("BLACKWALL_SAFE_MODE") == "1");
        SX_REQUIRE(find_env("BLACKWALL_USER_CUSTOM") == "keep_me");
        SX_REQUIRE(find_env("NO_COLOR") == "1");

        const lilith::StageCommand play_cmd = lilith::BuildStageCommand(
            lilith::LaunchStage::kPlay, cfg, {}, false, "C:\\Logs\\run");
        SX_REQUIRE(!play_cmd.below_normal_priority);
        SX_REQUIRE(play_cmd.command_line.find("boot") != std::string::npos);
        SX_REQUIRE(play_cmd.command_line.find("--run-dir") != std::string::npos);
        SX_REQUIRE(play_cmd.command_line.find("--safe-mode") != std::string::npos);

        const lilith::StageCommand warm_cmd =
            lilith::BuildStageCommand(lilith::LaunchStage::kWarmup, cfg, "C:\\Cache\\book", true);
        SX_REQUIRE(warm_cmd.below_normal_priority);
        SX_REQUIRE(warm_cmd.command_line.find("warm-pipeline-cache") != std::string::npos);
        SX_REQUIRE(warm_cmd.command_line.find("--dry-run") != std::string::npos);

        const std::string plan_json = lilith::FormatDryRunPlanJson(cfg, play_cmd, env_play);
        lilith::json::Value plan_val;
        std::string parse_err;
        SX_REQUIRE(lilith::json::Parse(plan_json, plan_val, parse_err));
        SX_REQUIRE(plan_val.Find("schema")->AsStringOr() == "lilith.dry-run-plan/1");
        SX_REQUIRE(plan_val.Find("env_hash")->AsStringOr() == env_play.env_hash);
    }

    // FAC-1..FAC-3: Doctor JSON parsing.
    {
        const std::string doc_ok = R"({
            "schema": "blackwall.doctor/1",
            "gpu": {
                "vendor_id": 4098,
                "dedicated_vram_bytes": 8589934592,
                "shared_system_memory_bytes": 17179869184,
                "is_uma": false,
                "gpu_upload_heap_supported": true,
                "adapter_description": "AMD Radeon RX",
                "recommended_profile": "high",
                "warnings": [],
                "errors": [],
                "future_additive_member": 123
            },
            "agility_sdk": { "feature_tier": "1.614", "warnings": [], "errors": [] },
            "os_memory": { "commit_headroom_bytes": 1000000, "pagefile_warning": false, "warnings": [], "errors": [] },
            "tdr": { "tdr_warning": false, "warnings": [], "errors": [] },
            "summary": { "overall_pass": true, "has_warnings": false, "has_errors": false }
        })";
        lilith::DoctorReport dr;
        std::string err;
        SX_REQUIRE(lilith::ParseDoctorReportJson(doc_ok, dr, err));
        SX_REQUIRE(dr.valid);
        SX_REQUIRE(dr.vendor_id == 4098);
        SX_REQUIRE(dr.dedicated_vram_bytes == 8589934592ULL);
        SX_REQUIRE(dr.overall_pass);

        const std::string doc_bad_schema = R"({"schema": "blackwall.doctor/99"})";
        SX_REQUIRE(!lilith::ParseDoctorReportJson(doc_bad_schema, dr, err));
        SX_REQUIRE(err.find("doctor-unknown-schema") != std::string::npos);

        SX_REQUIRE(!lilith::ParseDoctorReportJson("{not json", dr, err));
        SX_REQUIRE(err.find("doctor-malformed") != std::string::npos);
    }

    // STG-2..STG-3: Warmup summary parsing.
    {
        lilith::WarmupSummary ws;
        std::string fail_name;
        const std::string line_ok =
            "[warmup] dir=C:\\book shard=0/1 entries=10 unique=8 warmed=8 failed=0 skipped_bad=0 "
            "deferred=0 deferred_bytes=0 memory_refused=0 preload_stop=none no_blob=0 shaders=16 bytes=4096 slow=0 elapsed_ms=25";
        SX_REQUIRE(lilith::ParseWarmupSummaryLine(line_ok, false, ws, fail_name));
        SX_REQUIRE(ws.warmed == 8);
        SX_REQUIRE(ws.elapsed_ms == 25);

        const std::string line_failed =
            "[warmup] dir=C:\\book shard=0/1 entries=10 unique=8 warmed=7 failed=1 skipped_bad=0 "
            "deferred=0 deferred_bytes=0 preload_stop=none no_blob=0 shaders=14 bytes=2048 slow=0 elapsed_ms=25";
        SX_REQUIRE(!lilith::ParseWarmupSummaryLine(line_failed, false, ws, fail_name));
        SX_REQUIRE(fail_name == "warmup-failed");

        const std::string line_no_prog =
            "[warmup] dir=C:\\book shard=0/1 entries=5 unique=5 warmed=0 failed=0 skipped_bad=0 "
            "deferred=0 deferred_bytes=0 preload_stop=none no_blob=0 shaders=0 bytes=0 slow=0 elapsed_ms=5";
        SX_REQUIRE(!lilith::ParseWarmupSummaryLine(line_no_prog, false, ws, fail_name));
        SX_REQUIRE(fail_name == "warmup-no-progress");
    }

    // LOG-2..LOG-4: Bounded log buffer & redaction.
    {
        lilith::BoundedLogBuffer buf(3);
        buf.Push(lilith::LogSignal::kInfo, "t", "one");
        buf.Push(lilith::LogSignal::kInfo, "t", "two");
        buf.Push(lilith::LogSignal::kInfo, "t", "three");
        buf.Push(lilith::LogSignal::kInfo, "t", std::string(lilith::kMaxLogLineBytes + 100, 'x'));
        const auto snap = buf.Snapshot();
        SX_REQUIRE(snap.size() == 3);
        SX_REQUIRE(buf.TruncatedCount() == 1);
        SX_REQUIRE(snap.back().text.find("[truncated]") != std::string::npos);

        lilith::RedactionContext rctx;
        rctx.user_name = "Alice";
        rctx.machine_name = "WORKSTATION01";
        rctx.profile_dir = "C:\\Profiles\\Alice";
        const std::string redacted = lilith::RedactSensitiveText(
            "User Alice on WORKSTATION01 at C:\\Profiles\\Alice\\Documents", rctx);
        SX_REQUIRE(redacted.find("Alice") == std::string::npos);
        SX_REQUIRE(redacted.find("WORKSTATION01") == std::string::npos);
        SX_REQUIRE(redacted.find("<USERPROFILE>") != std::string::npos);
    }

    // SAFE-1..SAFE-4 & CRASH-1: Safe-mode retry state machine & unclean-end marker.
    {
        TempDirGuard tmp("safe");
        const std::filesystem::path logs_dir = tmp.path / "logs";
        std::string err;
        SX_REQUIRE(lilith::WriteUncleanEndMarker(logs_dir, "boot-123", false, err));
        const auto marker = lilith::ReadUncleanEndMarker(logs_dir);
        SX_REQUIRE(marker.present);
        SX_REQUIRE(marker.boot_id == "boot-123");
        SX_REQUIRE(!marker.safe_mode);
        lilith::ClearUncleanEndMarker(logs_dir);
        SX_REQUIRE(!lilith::ReadUncleanEndMarker(logs_dir).present);

        // 1. Primary non-zero triggers exactly one safe-mode retry.
        lilith::SafeModeRetryState sm;
        sm.BeginPlaySession(false, true, true);
        bool retry = false;
        lilith::RunResult r1;
        r1.finished = true;
        r1.exit_code = 1;
        r1.outcome = lilith::RunOutcome::kCrashed;
        r1.log_path = logs_dir / "lilith-play-1.log";
        sm.OnPlayExited(r1, retry);
        SX_REQUIRE(retry);
        SX_REQUIRE(sm.InSafeModeRetry());

        // 2. Safe-mode retry failure does NOT trigger a second retry; names both logs.
        lilith::RunResult r2;
        r2.finished = true;
        r2.exit_code = 2;
        r2.outcome = lilith::RunOutcome::kCrashed;
        r2.log_path = logs_dir / "lilith-play-safemode-2.log";
        sm.OnPlayExited(r2, retry);
        SX_REQUIRE(!retry);
        SX_REQUIRE(!sm.InSafeModeRetry());
        const std::string summary = sm.FormatFailureSummary();
        SX_REQUIRE(summary.find("lilith-play-1.log") != std::string::npos);
        SX_REQUIRE(summary.find("lilith-play-safemode-2.log") != std::string::npos);

        // 3. Stopped-by-user never retries.
        sm.BeginPlaySession(false, true, false);
        r1.outcome = lilith::RunOutcome::kStoppedByUser;
        sm.OnPlayExited(r1, retry);
        SX_REQUIRE(!retry);

        // 4. Disabled auto-retry never retries.
        sm.BeginPlaySession(false, false, false);
        r1.outcome = lilith::RunOutcome::kCrashed;
        sm.OnPlayExited(r1, retry);
        SX_REQUIRE(!retry);
    }

    // CRASH-3..CRASH-6: Crash evidence parsing, classification, and DRED policy.
    {
        const std::string ev_json = R"({
            "schema": "blackwall.crash-evidence/1",
            "phase": "guest",
            "timestamp_utc": "2026-12-23T00:00:00Z",
            "process_id": 4242,
            "exception": { "code": "0x887A0005", "name": "DXGI_ERROR_DEVICE_REMOVED" },
            "fault": { "address_class": "guest", "module": "title.exe" },
            "dump_written": true
        })";
        lilith::CrashEvidenceRecord ev;
        std::string err;
        SX_REQUIRE(lilith::ParseCrashEvidenceJson(ev_json, ev, err));
        SX_REQUIRE(ev.present);
        SX_REQUIRE(ev.phase == "guest");
        SX_REQUIRE(ev.exc_code == "0x887A0005");

        lilith::CrashClassificationInput in;
        in.record_present = ev.present;
        in.record_exception_code = ev.exc_code;
        in.device_lost = true;
        in.device_lost_reason = "hung";
        const auto cls = lilith::ClassifyCrashEvidence(in);
        SX_REQUIRE(cls.matched);
        SX_REQUIRE(cls.crash_class == "device-removed");
        SX_REQUIRE(cls.confidence == "high");
        SX_REQUIRE(!cls.actionable_warning.empty());

        lilith::LauncherConfig cfg;
        SX_REQUIRE(lilith::ApplyDredPolicy(cfg, cls, lilith::RunOutcome::kCrashed));
        SX_REQUIRE(cfg.dred_enabled);
        SX_REQUIRE(cfg.dred_countdown == 3);
        SX_REQUIRE(lilith::ApplyDredPolicy(cfg, {}, lilith::RunOutcome::kClean));
        SX_REQUIRE(!cfg.dred_enabled);
        SX_REQUIRE(cfg.dred_countdown == 0);
    }

    // LOG-4, LOG-5, PKG-6: Redaction, support zip + manifest, and single-instance guard.
    {
        TempDirGuard tmp("bundle");
        lilith::RedactionContext rctx;
        rctx.user_name = "Alice";
        rctx.machine_name = "BOX99";
        const std::string home_sample = std::string("C:\\Us") + "ers\\Alice\\Docs";
        const std::string raw =
            "path=" + home_sample + "\n"
            "Authorization: Bearer super_secret_token\n"
            "api_key=ghp_1234567890abcdef123456\n"
            "contact=bob@example.invalid\n"
            "gamertag=PlayerOne\n";
        lilith::RedactionCounts counts;
        const std::string redacted = lilith::RedactSupportText(raw, rctx, counts);
        SX_REQUIRE(redacted.find("Alice") == std::string::npos);
        SX_REQUIRE(redacted.find("super_secret_token") == std::string::npos);
        SX_REQUIRE(redacted.find("ghp_1234567890abcdef123456") == std::string::npos);
        SX_REQUIRE(redacted.find("bob@example.invalid") == std::string::npos);
        SX_REQUIRE(redacted.find("PlayerOne") == std::string::npos);
        SX_REQUIRE(counts.user_folder >= 1);
        SX_REQUIRE(counts.bearer_token >= 1);
        SX_REQUIRE(counts.secret_shaped >= 1);
        SX_REQUIRE(counts.email >= 1);
        SX_REQUIRE(counts.account_id >= 1);

        lilith::LauncherConfig cfg;
        cfg.data_root = tmp.path.string();
        std::vector<lilith::LogEntry> logs = {
            {lilith::LogSignal::kInfo, "test", raw},
        };
        std::filesystem::path zip_path;
        std::filesystem::path bundle_dir;
        std::string exp_err;
        SX_REQUIRE(lilith::ExportSupportBundleZip(
            tmp.path, cfg, logs, "{\"schema\":\"blackwall.doctor/1\"}", {}, zip_path, bundle_dir, exp_err));
        SX_REQUIRE(std::filesystem::exists(zip_path));
        SX_REQUIRE(std::filesystem::exists(bundle_dir / "manifest.json"));
        const std::string manifest_text = ReadTextFile(bundle_dir / "manifest.json");
        SX_REQUIRE(manifest_text.find("blackwall.support-bundle-manifest/1") != std::string::npos);
        const std::string zip_bytes = ReadTextFile(zip_path);
        SX_REQUIRE(zip_bytes.size() > 22);
        SX_REQUIRE(zip_bytes[0] == 'P' && zip_bytes[1] == 'K');

        lilith::SingleInstanceGuard g1;
        std::string g_err;
        SX_REQUIRE(g1.Acquire(tmp.path, g_err));
        lilith::SingleInstanceGuard g2;
        SX_REQUIRE(!g2.Acquire(tmp.path, g_err));
        g1.Release();
        SX_REQUIRE(g2.Acquire(tmp.path, g_err));
    }

    // Blackwall Compatibility engine adapter (config, env, commands, CLI, profile separation).
    {
        std::string err;
        lilith::CliOptions copts;
        const char* argv_compat[] = {
            "lilith", "--print-plan", "--stage", "warmup",
            "--engine", "compatibility",
            "--compat-renderer", "native",
            "--compat-exe", "C:\\Games\\Title\\game.exe",
        };
        SX_REQUIRE(lilith::ParseCliArgs(10, argv_compat, copts, err) == lilith::CliAction::kDryRunPlan);
        SX_REQUIRE(copts.engine == "compatibility");
        SX_REQUIRE(copts.compat_renderer == "native");
        SX_REQUIRE(copts.compat_exe_path == "C:\\Games\\Title\\game.exe");
        SX_REQUIRE(err.empty());

        const char* argv_bad_eng[] = {"lilith", "--engine", "unknown"};
        SX_REQUIRE(lilith::ParseCliArgs(3, argv_bad_eng, copts, err) == lilith::CliAction::kError);
        SX_REQUIRE(!err.empty());
        const char* argv_core_eng[] = {"lilith", "--engine", "blackwall"};
        SX_REQUIRE(lilith::ParseCliArgs(3, argv_core_eng, copts, err) == lilith::CliAction::kError);
        SX_REQUIRE(err.find("not available") != std::string::npos);
        lilith::LauncherConfig def_engine_cfg;
        SX_REQUIRE(def_engine_cfg.engine == "compatibility");
        const lilith::ConfigLoadResult core_cfg = lilith::LoadConfigFromString(R"({"schema_version":1,"engine":"blackwall"})");
        SX_REQUIRE(core_cfg.ok && core_cfg.modified_on_load);
        SX_REQUIRE(core_cfg.config.engine == "compatibility");

        const std::string help = lilith::FormatHelpText();
        SX_REQUIRE(help.find("--engine") != std::string::npos);
        SX_REQUIRE(help.find("--compat-renderer") != std::string::npos);
        SX_REQUIRE(help.find("--compat-exe") != std::string::npos);

        const std::string bad_compat_json = R"({
            "schema_version": 1,
            "engine": "bogus",
            "compat_renderer": "quantum"
        })";
        const lilith::ConfigLoadResult clamped = lilith::LoadConfigFromString(bad_compat_json);
        SX_REQUIRE(clamped.ok);
        SX_REQUIRE(clamped.modified_on_load);
        SX_REQUIRE(clamped.config.engine == "compatibility");
        SX_REQUIRE(clamped.config.compat_renderer == "auto");

        lilith::LauncherConfig ccfg;
        ccfg.engine = "compatibility";
        ccfg.compat_renderer = "native";
        ccfg.compat_exe_path = "C:\\Games\\Title\\game.exe";
        ccfg.package_dir = "C:\\Games\\Title";
        ccfg.data_root = "C:\\LilithData";
        ccfg.frame_cap = 60;
        ccfg.pipeline_workers = 4;

        ccfg.setup_complete = true;
        ccfg.compat_console = "series-s";
        ccfg.compat_resolution = "2560x1440";
        ccfg.compat_display_mode = "borderless";
        ccfg.compat_vsync = "0";
        ccfg.compat_allow_tearing = "off";
        ccfg.compat_hdr = "renodx";
        ccfg.compat_hdr_paper_white = 200;
        ccfg.compat_hdr_peak_nits = 1000;
        ccfg.compat_ultrawide = true;
        ccfg.compat_hide_pipeline_banner = true;
        ccfg.compat_perf_overlay = true;
        ccfg.compat_panel_scale = "125%";
        ccfg.compat_panel_opacity = "80%";
        ccfg.compat_panel_corner = "top-right";
        ccfg.compat_overlay_theme = "blackwall";
        ccfg.compat_smooth_frame_pacing = "on";
        ccfg.compat_hdr_black_level = 35;
        ccfg.compat_hdr_brightness = 60;
        ccfg.compat_gamma = 14;
        ccfg.compat_game_language = "pt-PT";
        ccfg.compat_upscaler = "fsr";
        ccfg.compat_upscaler_mode = "quality";
        ccfg.compat_rr_mode = "balanced";
        ccfg.compat_dlss_preset = "k";
        ccfg.compat_rr_preset = "j";
        ccfg.compat_dlss_int8 = "auto-precision";
        ccfg.compat_dlss_int8_fg_engine = "xess";
        ccfg.compat_sharpening = "0.3";
        ccfg.compat_sharpener = "cas";
        ccfg.compat_frame_generation = "2x";
        ccfg.compat_frame_generator = "fsr";
        ccfg.compat_reflex = "boost";
        ccfg.compat_frame_warp = true;
        ccfg.compat_frame_warp_reach = "2.5";
        ccfg.compat_ray_reconstruction = "on";
        ccfg.compat_max_rt = true;
        ccfg.compat_neural_rendering = "on";
        ccfg.compat_nr_scale = "75%";
        ccfg.compat_texture_detail = "1 level down";
        ccfg.compat_aniso_16 = true;
        ccfg.compat_full_reflections = true;
        ccfg.compat_draw_scale = "125%";
        ccfg.compat_crowd_density = "75%";
        ccfg.compat_traffic_density = "50%";
        ccfg.compat_depth_of_field = "off";
        ccfg.compat_vignette = "off";
        ccfg.compat_aim_vignette = "off";
        ccfg.compat_dark_edges = "off";
        ccfg.compat_heat_haze = "off";
        ccfg.compat_yellow_filter = "50%";
        ccfg.compat_rain_fix = "on";
        ccfg.compat_weather_fix = "on";
        ccfg.compat_shadow_fix = true;
        ccfg.compat_amd_foliage_fix = true;
        ccfg.compat_steady_light = true;
        ccfg.compat_first_person = true;
        ccfg.compat_first_person_fov = 95;
        ccfg.compat_tree_tessellation = "on";
        ccfg.compat_allow_taa_off = "on";
        ccfg.compat_async_compute = "on";
        ccfg.compat_large_pages = true;
        ccfg.compat_subrender_workers = 6;
        ccfg.compat_lazy_pipelines = "on";
        ccfg.compat_dred = "1";
        ccfg.compat_mip_bias = "-0.5";
        ccfg.compat_no_mods = true;
        ccfg.compat_cache_max_gb = 20;
        ccfg.compat_stream_budget_mb = 4096;
        ccfg.compat_card_budget_mb = 8192;
        ccfg.compat_kept_mips_mb = 512;
        ccfg.compat_dstorage_cache_gb = 12;
        ccfg.compat_audio_headphones = "1";
        ccfg.compat_audio_buffer_ms = 60;
        ccfg.compat_audio_mmcss = "on";
        ccfg.compat_mnk = "on";
        ccfg.compat_ds_haptics = "on";
        ccfg.compat_ds_triggers = "off";
        ccfg.compat_ds_trigger_strength = "medium";
        ccfg.compat_ds_trigger_rumble = "on";
        ccfg.compat_ds_sdl = "on";
        ccfg.compat_ds_touchpad = "on";
        ccfg.compat_ds_speaker = "police";
        ccfg.compat_ds_bt_speaker = "on";
        ccfg.compat_ds_police_radio = "on";
        ccfg.compat_ds_speaker_gain_db = 3;
        ccfg.compat_ds_lightbar = "dynamic";
        ccfg.compat_ds_ps5_feel = "on";
        ccfg.compat_xbox_led = "off";
        ccfg.compat_achievements = "on";
        ccfg.compat_achievement_toasts = "on";
        ccfg.compat_mods_dir = "C:\\Mods\\Title";
        ccfg.compat_fsr_path = "C:\\Runtimes\\fsr";
        ccfg.compat_xess_path = "C:\\Runtimes\\xess";
        ccfg.compat_custom_env = "BWCOMPAT_TEST_CUSTOM=42";

        const std::string serialized = lilith::SerializeConfig(ccfg);
        const lilith::ConfigLoadResult reloaded = lilith::LoadConfigFromString(serialized);
        SX_REQUIRE(reloaded.ok);
        SX_REQUIRE(!reloaded.modified_on_load);
        SX_REQUIRE(reloaded.config.setup_complete);
        SX_REQUIRE(reloaded.config.engine == "compatibility");
        SX_REQUIRE(reloaded.config.compat_renderer == "native");
        SX_REQUIRE(reloaded.config.compat_exe_path == "C:\\Games\\Title\\game.exe");
        SX_REQUIRE(reloaded.config.compat_upscaler == "fsr");
        SX_REQUIRE(reloaded.config.compat_hdr == "renodx");
        SX_REQUIRE(reloaded.config.compat_cache_max_gb == 20);

        // Portable config discovery beside launcher executable.
        {
            TempDirGuard ptmp("portable_cfg");
            const std::filesystem::path fake_exe = ptmp.path / "lilith-launcher.exe";
            const std::filesystem::path pcfg = ptmp.path / "lilith_config.json";
            WriteTextFile(pcfg, serialized);
            bool is_port = false;
            const std::filesystem::path resolved = lilith::ResolveStartupConfigPath(fake_exe, is_port);
            SX_REQUIRE(is_port);
            SX_REQUIRE(resolved == pcfg);
        }

        const auto bw_prof = lilith::EngineProfileDir("C:\\LilithData", "blackwall");
        const auto compat_prof = lilith::EngineProfileDir("C:\\LilithData", "compatibility");
        SX_REQUIRE(bw_prof != compat_prof);
        SX_REQUIRE(compat_prof.filename() == "compatibility");
        SX_REQUIRE(bw_prof.filename() == "blackwall");

        const std::vector<std::pair<std::string, std::string>> inherited = {
            {"LILITH_STAGE", "stale"},
            {"BWCOMPAT_FRAME_RATE", "999"},
            {"BWCOMPAT_HDR", "off"},
            {"BWCOMPAT_USER_EXTRA", "keep"},
        };
        const lilith::EnvBuildResult cenv = lilith::BuildChildEnvironment(ccfg, inherited);
        auto find_cenv = [&](const std::string& k) -> std::string {
            for (const auto& kv : cenv.env) {
                if (kv.first == k) {
                    return kv.second;
                }
            }
            return "__UNSET__";
        };
        SX_REQUIRE(find_cenv("LILITH_STAGE") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_ENGINE") == "native");
        SX_REQUIRE(find_cenv("BWCOMPAT_CONSOLE") == "series-s");
        SX_REQUIRE(find_cenv("BWCOMPAT_MODS_DIR") == "C:\\Mods\\Title");
        SX_REQUIRE(find_cenv("BWCOMPAT_NO_TEARING") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_SMOOTH_FRAME_PACING") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_HIDE_PIPELINE_BANNER") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_PERF_OVERLAY") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_PANEL_SCALE") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_PANEL_CORNER") == "top-right");
        SX_REQUIRE(find_cenv("BWCOMPAT_GAME_LANGUAGE") == "pt-PT");
        SX_REQUIRE(find_cenv("BWCOMPAT_DLSS_PRESET") == "k");
        SX_REQUIRE(find_cenv("BWCOMPAT_DLSS_RR_PRESET") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_DLSS_RR_SCALE") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_DLSS_INT8") == "auto-precision");
        SX_REQUIRE(find_cenv("BWCOMPAT_DLSS_INT8_FG_ENGINE") == "xess");
        SX_REQUIRE(find_cenv("BWCOMPAT_FSR_PATH") == "C:\\Runtimes\\fsr");
        SX_REQUIRE(find_cenv("BWCOMPAT_XESS_PATH") == "C:\\Runtimes\\xess");
        SX_REQUIRE(find_cenv("BWCOMPAT_NO_MODS") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_FRAME_WARP_MAX_DEG") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_NEURAL_RENDERING") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_SHADOW_FIX") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_KILLS_GO_ON") == "all");
        SX_REQUIRE(find_cenv("BWCOMPAT_STEADY_INDIRECT_LIGHT") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_TREE_TESSELLATION_ALLOW") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_ALLOW_TAA_OFF") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_SUBRENDER_WORKERS") == "6");
        SX_REQUIRE(find_cenv("BWCOMPAT_LAZY_PIPELINES") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_D3D12_DRED") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_MIP_BIAS") == "-0.5");
        SX_REQUIRE(find_cenv("BWCOMPAT_STREAM_BUDGET_MB") == "4096");
        SX_REQUIRE(find_cenv("BWCOMPAT_CARD_BUDGET_MB") == "8192");
        SX_REQUIRE(find_cenv("BWCOMPAT_KEPT_MIPS_MB") == "512");
        SX_REQUIRE(find_cenv("BWCOMPAT_DSTORAGE_CACHE_GB") == "12");
        SX_REQUIRE(find_cenv("BWCOMPAT_AUDIO_BUFFER_MS") == "60");
        SX_REQUIRE(find_cenv("BWCOMPAT_AUDIO_MMCSS") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_SPEAKER") == "police");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_TRIGGER_STRENGTH") == "medium");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_TRIGGER_RUMBLE") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_SDL") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_BT_SPEAKER") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_POLICE_RADIO") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_SPEAKER_GAIN_DB") == "3");
        SX_REQUIRE(find_cenv("BWCOMPAT_ACHIEVEMENTS") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_ACHIEVEMENT_TOASTS") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_TEST_CUSTOM") == "42");
        SX_REQUIRE(find_cenv("BWCOMPAT_GAME_DIR") == "C:\\Games\\Title");
        SX_REQUIRE(find_cenv("BWCOMPAT_CACHE_DIR") == (compat_prof / "cache").string());
        SX_REQUIRE(find_cenv("BWCOMPAT_DATA_DIR") == (compat_prof / "data").string());
        // Even when no extra mods directory is configured, the profile mods folder
        // is passed to bwcompat so mods installed from the Mods tab load in-game.
        {
            lilith::LauncherConfig mod_env_cfg = ccfg;
            mod_env_cfg.compat_mods_dir.clear();
            const lilith::EnvBuildResult mod_env = lilith::BuildChildEnvironment(mod_env_cfg, inherited);
            auto find_mod_env = [&](const std::string& key) -> std::string {
                for (const auto& kv : mod_env.env) {
                    if (kv.first == key) return kv.second;
                }
                return "__UNSET__";
            };
            SX_REQUIRE(find_mod_env("BWCOMPAT_MODS_DIR") == (compat_prof / "mods").string());
            mod_env_cfg.data_root.clear();
            const lilith::EnvBuildResult no_data_env = lilith::BuildChildEnvironment(mod_env_cfg, inherited);
            bool mods_dir_set = false;
            for (const auto& kv : no_data_env.env) {
                if (kv.first == "BWCOMPAT_MODS_DIR") mods_dir_set = true;
            }
            SX_REQUIRE(!mods_dir_set);
        }
        // F10-editable settings go through settings.ini, not env vars, so F10 stays unlocked.
        SX_REQUIRE(find_cenv("BWCOMPAT_FRAME_RATE") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_HDR") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_HDR_PAPER_WHITE") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_UPSCALER") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_UPSCALER_SCALE") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_FRAME_GENERATION") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_FRAME_GENERATOR") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_REFLEX") == "__UNSET__");
        SX_REQUIRE(find_cenv("BWCOMPAT_DRAW_SCALE") == "__UNSET__");
        // Launch-only / non-F10 settings still pass through env.
        SX_REQUIRE(find_cenv("BWCOMPAT_RESOLUTION") == "2560x1440");
        SX_REQUIRE(find_cenv("BWCOMPAT_HDR_PEAK_NITS") == "1000");
        SX_REQUIRE(find_cenv("BWCOMPAT_ULTRAWIDE") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_ANISO_16") == "1");
        SX_REQUIRE(find_cenv("BWCOMPAT_CACHE_MAX_GB") == "20");
        SX_REQUIRE(find_cenv("BWCOMPAT_DS_HAPTICS") == "on");
        SX_REQUIRE(find_cenv("BWCOMPAT_USER_EXTRA") == "keep");

        const lilith::StageCommand cplay =
            lilith::BuildStageCommand(lilith::LaunchStage::kPlay, ccfg);
        SX_REQUIRE(cplay.executable == "bwcompat");
        SX_REQUIRE(cplay.command_line.find("run") != std::string::npos);
        SX_REQUIRE(cplay.command_line.find("game.exe") != std::string::npos);
        SX_REQUIRE(cplay.command_line.find("--execute") != std::string::npos);
        SX_REQUIRE(cplay.command_line.find("--unimplemented trap") != std::string::npos);
        SX_REQUIRE(cplay.command_line.find("--console series-s") != std::string::npos);
        SX_REQUIRE(cplay.command_line.find("--stream-budget 4096") != std::string::npos);
        SX_REQUIRE(cplay.command_line.find("--card-budget 8192") != std::string::npos);

        // When compat_exe_path is blank, ResolveCompatExecutable must pick the
        // manifest-declared title exe instead of passing the package directory.
        {
            const std::filesystem::path fake_pkg =
                std::filesystem::temp_directory_path() / "lilith_compat_pkg_test";
            std::error_code tec;
            std::filesystem::remove_all(fake_pkg, tec);
            std::filesystem::create_directories(fake_pkg, tec);
            {
                std::ofstream xml(fake_pkg / "appxmanifest.xml");
                xml << "<Package><Applications><Application Id=\"T\" Executable=\"title_main.exe\" /></Applications></Package>\n";
            }
            {
                std::ofstream exe(fake_pkg / "title_main.exe");
                exe << "MZ";
            }
            lilith::LauncherConfig auto_exe_cfg = ccfg;
            auto_exe_cfg.compat_exe_path.clear();
            auto_exe_cfg.package_dir = fake_pkg.string();
            const lilith::StageCommand auto_play =
                lilith::BuildStageCommand(lilith::LaunchStage::kPlay, auto_exe_cfg);
            SX_REQUIRE(auto_play.command_line.find("title_main.exe") != std::string::npos);
            std::filesystem::remove_all(fake_pkg, tec);
        }

        lilith::LauncherConfig pcfg;
        lilith::ApplyCompatibilityPreset(pcfg, "ps5-pro");
        SX_REQUIRE(pcfg.compat_console == "series-x");
        SX_REQUIRE(pcfg.compat_upscaler == "dlss");
        SX_REQUIRE(pcfg.compat_upscaler_mode == "quality");
        SX_REQUIRE(pcfg.compat_ray_reconstruction == "on");
        SX_REQUIRE(pcfg.compat_max_rt);
        SX_REQUIRE(pcfg.frame_cap == 60);
        SX_REQUIRE(lilith::EstimateCompatVramGib(pcfg) > lilith::EstimateCompatVramGib(lilith::LauncherConfig{}));
        SX_REQUIRE(lilith::CountNonDefaultCompatSettings(pcfg) >= 5);
        SX_REQUIRE(lilith::DetectCompatibilityPreset(pcfg) == "ps5-pro");

        lilith::LauncherConfig rcfg;
        lilith::ApplyCompatibilityPreset(rcfg, "ps5-pro-rt");
        SX_REQUIRE(lilith::DetectCompatibilityPreset(rcfg) == "ps5-pro-rt");
        auto override_is = [](const lilith::LauncherConfig& c, const char* key, const char* val) {
            for (const auto& kv : c.compat_engine_overrides) {
                if (kv.first == key) return kv.second == val;
            }
            return false;
        };
        SX_REQUIRE(override_is(rcfg, "rt_directional_shadows", "high"));
        SX_REQUIRE(override_is(rcfg, "rt_local_shadows", "high"));
        SX_REQUIRE(override_is(rcfg, "directional_shadow_quality", "low"));
        SX_REQUIRE(override_is(rcfg, "local_shadow_quality", "low"));

        // Launcher v1.0.0 additions: custom resolution, monitor, HUD/F10, NR style/preset/scale, playtime visibility.
        {
            lilith::LauncherConfig vdef;
            SX_REQUIRE(vdef.compat_nr_scale == "70%");
            SX_REQUIRE(vdef.compat_display == "auto");
            SX_REQUIRE(vdef.compat_hud_placement == "centered");
            SX_REQUIRE(vdef.compat_f10_style == "bwcompat");
            SX_REQUIRE(vdef.compat_nr_style == "standard");
            SX_REQUIRE(vdef.compat_nr_preset == "0");
            SX_REQUIRE(vdef.show_playtime);

            SX_REQUIRE(lilith::IsAllowedCompatResolution("auto"));
            SX_REQUIRE(lilith::IsAllowedCompatResolution("3840x1200"));
            SX_REQUIRE(lilith::IsAllowedCompatResolution("640x360"));
            SX_REQUIRE(lilith::IsAllowedCompatResolution("7680x4320"));
            SX_REQUIRE(lilith::IsAllowedCompatResolution("2560x1080"));
            SX_REQUIRE(!lilith::IsAllowedCompatResolution("2561x1080"));
            SX_REQUIRE(!lilith::IsAllowedCompatResolution("640x361"));
            SX_REQUIRE(!lilith::IsAllowedCompatResolution("600x400"));
            SX_REQUIRE(!lilith::IsAllowedCompatResolution("7682x4320"));
            int rw = 0;
            int rh = 0;
            SX_REQUIRE(lilith::ParseCompatResolution("2560x1080", rw, rh));
            SX_REQUIRE(rw == 2560 && rh == 1080);
            SX_REQUIRE(!lilith::ParseCompatResolution("auto", rw, rh));

            lilith::LauncherConfig vcfg;
            vcfg.compat_resolution = "2560x1080";
            vcfg.compat_display = "2";
            vcfg.compat_hud_placement = "screen edges";
            vcfg.compat_f10_style = "game";
            vcfg.compat_nr_scale = "85%";
            vcfg.compat_nr_style = "cinematic";
            vcfg.compat_nr_preset = "2";
            vcfg.show_playtime = false;
            const auto vres = lilith::LoadConfigFromString(lilith::SerializeConfig(vcfg));
            SX_REQUIRE(vres.ok && !vres.modified_on_load);
            SX_REQUIRE(vres.config.compat_resolution == "2560x1080");
            SX_REQUIRE(vres.config.compat_display == "2");
            SX_REQUIRE(vres.config.compat_hud_placement == "screen edges");
            SX_REQUIRE(vres.config.compat_f10_style == "game");
            SX_REQUIRE(vres.config.compat_nr_scale == "85%");
            SX_REQUIRE(vres.config.compat_nr_style == "cinematic");
            SX_REQUIRE(vres.config.compat_nr_preset == "2");
            SX_REQUIRE(!vres.config.show_playtime);

            const auto bad_res = lilith::LoadConfigFromString(R"({"compat_resolution":"2561x1080"})");
            SX_REQUIRE(bad_res.ok && bad_res.modified_on_load && bad_res.config.compat_resolution == "auto");
            const auto upper_res = lilith::LoadConfigFromString(R"({"compat_resolution":"2560X1080"})");
            SX_REQUIRE(upper_res.ok && upper_res.modified_on_load && upper_res.config.compat_resolution == "2560x1080");
            const auto preset_res = lilith::LoadConfigFromString(R"({"compat_resolution":"3840x1200"})");
            SX_REQUIRE(preset_res.ok && !preset_res.modified_on_load && preset_res.config.compat_resolution == "3840x1200");

            lilith::LauncherConfig bad_scale;
            bad_scale.compat_nr_scale = "33%";
            std::vector<std::string> verrs;
            lilith::ConfigValidationOptions vopts;
            SX_REQUIRE(!lilith::ValidateConfigForSave(bad_scale, vopts, verrs));
            lilith::LauncherConfig bad_w; bad_w.compat_resolution = "2561x1080";
            SX_REQUIRE(!lilith::ValidateConfigForSave(bad_w, vopts, verrs));
            SX_REQUIRE(lilith::EstimateCompatVramGib(vcfg) > lilith::EstimateCompatVramGib(lilith::LauncherConfig{}));
        }

        // settings.ini sync/pull for HUD, F10 style, NR style/preset/scale and monitor env.
        {
            TempDirGuard vtmp("launcher_v1");
            const std::filesystem::path vdata = vtmp.path / "data";
            const std::filesystem::path vpkg = vtmp.path / "pkg";
            WriteTextFile(vpkg / "MicrosoftGame.config",
                          "<Game configVersion=\"1\"><TitleId>7952987A</TitleId></Game>\n");
            lilith::LauncherConfig vc;
            vc.compat_resolution = "2560x1080";
            vc.compat_display = "3";
            vc.compat_hud_placement = "screen edges";
            vc.compat_f10_style = "game";
            vc.compat_nr_scale = "85%";
            vc.compat_nr_style = "cinematic";
            vc.compat_nr_preset = "2";
            std::string verr;
            SX_REQUIRE(lilith::SyncCompatSettingsIni(vdata, vc, verr, vpkg));
            const std::filesystem::path vini_path = vdata / "7952987A" / "settings.ini";
            std::ifstream vin(vini_path);
            const std::string vini((std::istreambuf_iterator<char>(vin)), std::istreambuf_iterator<char>());
            SX_REQUIRE(vini.find("hud_placement = screen edges") != std::string::npos);
            SX_REQUIRE(vini.find("f10_style = game") != std::string::npos);
            SX_REQUIRE(vini.find("neural_rendering_scale = 85%") != std::string::npos);
            SX_REQUIRE(vini.find("nr_style = cinematic") != std::string::npos);
            SX_REQUIRE(vini.find("nr_preset = 2") != std::string::npos);

            WriteTextFile(vini_path,
                          "[picture]\nhud_placement = centered\nf10_style = bwcompat\n"
                          "neural_rendering_scale = 60%\nnr_style = natural\nnr_preset = 3\n");
            lilith::LauncherConfig vpulled;
            SX_REQUIRE(lilith::PullCompatSettingsIni(vdata, vpulled, vpkg));
            SX_REQUIRE(vpulled.compat_hud_placement == "centered");
            SX_REQUIRE(vpulled.compat_f10_style == "bwcompat");
            SX_REQUIRE(vpulled.compat_nr_scale == "60%");
            SX_REQUIRE(vpulled.compat_nr_style == "natural");
            SX_REQUIRE(vpulled.compat_nr_preset == "3");

            const lilith::EnvBuildResult venv = lilith::BuildChildEnvironment(vc, {});
            auto find_venv = [&](const std::string& key) -> std::string {
                for (const auto& kv : venv.env) {
                    if (kv.first == key) return kv.second;
                }
                return "__UNSET__";
            };
            SX_REQUIRE(find_venv("BWCOMPAT_RESOLUTION") == "2560x1080");
            SX_REQUIRE(find_venv("BWCOMPAT_DISPLAY") == "3");
            SX_REQUIRE(find_venv("BWCOMPAT_HUD_PLACEMENT") == "__UNSET__");
            SX_REQUIRE(find_venv("BWCOMPAT_F10_STYLE") == "__UNSET__");
            SX_REQUIRE(find_venv("BWCOMPAT_NR_STYLE") == "__UNSET__");
            SX_REQUIRE(find_venv("BWCOMPAT_NR_PRESET") == "__UNSET__");
            const lilith::EnvBuildResult vauto = lilith::BuildChildEnvironment(lilith::LauncherConfig{}, {});
            for (const auto& kv : vauto.env) {
                SX_REQUIRE(kv.first != "BWCOMPAT_DISPLAY");
            }
        }

        // An existing CRLF settings.ini keeps its lines and gains default-valued new keys.
        {
            TempDirGuard etmp("launcher_existing_ini");
            const std::filesystem::path edata = etmp.path / "data";
            const std::filesystem::path epkg = etmp.path / "pkg";
            WriteTextFile(epkg / "MicrosoftGame.config",
                          "<Game configVersion=\"1\"><TitleId>7952987A</TitleId></Game>\n");
            const std::filesystem::path eini = edata / "7952987A" / "settings.ini";
            WriteTextFile(eini, "[picture]\r\nframe_rate = 60\r\nantilag2 = off\r\n");
            lilith::LauncherConfig ecfg;
            ecfg.frame_cap = 60;
            ecfg.compat_hud_placement = "centered";
            ecfg.compat_f10_style = "bwcompat";
            ecfg.compat_nr_scale = "100%";
            ecfg.compat_nr_style = "standard";
            ecfg.compat_nr_preset = "0";
            std::string eerr;
            SX_REQUIRE(lilith::SyncCompatSettingsIni(edata, ecfg, eerr, epkg));
            const std::string etxt = ReadTextFile(eini);
            SX_REQUIRE(etxt.find("hud_placement = centered") != std::string::npos);
            SX_REQUIRE(etxt.find("f10_style = bwcompat") != std::string::npos);
            SX_REQUIRE(etxt.find("neural_rendering_scale = 100%") != std::string::npos);
            SX_REQUIRE(etxt.find("nr_style = standard") != std::string::npos);
            SX_REQUIRE(etxt.find("nr_preset = 0") != std::string::npos);
            SX_REQUIRE(etxt.find("frame_rate = 60") != std::string::npos);
            SX_REQUIRE(etxt.find("antilag2 = off") != std::string::npos);

            // F10 density and draw-scale choices round-trip into the launcher config.
            WriteTextFile(eini, "[picture]\r\ncrowd_density = 40%\r\ntraffic_density = 65%\r\ndraw_scale = 40%\r\n");
            lilith::LauncherConfig density_cfg;
            SX_REQUIRE(lilith::PullCompatSettingsIni(edata, density_cfg, epkg));
            SX_REQUIRE(density_cfg.compat_crowd_density == "40%");
            SX_REQUIRE(density_cfg.compat_traffic_density == "65%");
            SX_REQUIRE(density_cfg.compat_draw_scale == "40%");
            std::vector<std::string> pserrs;
            SX_REQUIRE(lilith::ValidateConfigForSave(density_cfg, {}, pserrs));
            const auto prs = lilith::LoadConfigFromString(lilith::SerializeConfig(density_cfg));
            SX_REQUIRE(prs.ok);
            SX_REQUIRE(prs.config.compat_crowd_density == "40%");
            SX_REQUIRE(prs.config.compat_traffic_density == "65%");
            SX_REQUIRE(prs.config.compat_draw_scale == "40%");
        }

        // Verify new lilith_compat_ini module (INI round-trip, VRAM breakdown, mods toggle, named profiles, playtime).
        {
            TempDirGuard itmp("compat_ini");
            const std::filesystem::path data_dir = itmp.path / "data";
            const std::filesystem::path pkg_dir = itmp.path / "pkg";
            WriteTextFile(pkg_dir / "MicrosoftGame.config",
                          "<Game configVersion=\"1\"><TitleId>7952987A</TitleId></Game>");
            const auto expected_ini = data_dir / "7952987A" / "settings.ini";
            SX_REQUIRE(lilith::ResolveCompatSettingsIniPath(data_dir, pkg_dir) == expected_ini);
            std::string ierr;
            SX_REQUIRE(lilith::SyncCompatSettingsIni(data_dir, ccfg, ierr, pkg_dir));
            SX_REQUIRE(std::filesystem::exists(expected_ini));
            const std::string ini_text = ReadTextFile(expected_ini);
            SX_REQUIRE(ini_text.find("frame_rate = 60") != std::string::npos);
            SX_REQUIRE(ini_text.find("upscaler = fsr") != std::string::npos);
            SX_REQUIRE(ini_text.find("upscaler_mode = quality") != std::string::npos);
            SX_REQUIRE(ini_text.find("hdr_black_level = 35") != std::string::npos);
            SX_REQUIRE(ini_text.find("hdr_brightness = 60") != std::string::npos);
            SX_REQUIRE(ini_text.find("gamma = 14") != std::string::npos);
            SX_REQUIRE(ini_text.find("first_person_fov = 95") != std::string::npos);
            SX_REQUIRE(ini_text.find("neural_rendering = on") != std::string::npos);
            SX_REQUIRE(ini_text.find("= \n") == std::string::npos);
            // Existing 8-hex dir fallback when package_dir is empty.
            SX_REQUIRE(lilith::ResolveCompatSettingsIniPath(data_dir) == expected_ini);
            // PullCompatSettingsIni brings F10 changes back into LauncherConfig.
            WriteTextFile(expected_ini,
                          "[picture]\nframe_rate = 120\nupscaler = dlss\nupscaler_mode = balanced\n"
                          "frame_generation = off\ndraw_scale = 75%\nfirst_person = on\nvignette = default\n");
            lilith::LauncherConfig pulled;
            pulled.compat_vignette = "off";
            SX_REQUIRE(lilith::PullCompatSettingsIni(data_dir, pulled, pkg_dir));
            SX_REQUIRE(pulled.frame_cap == 120);
            SX_REQUIRE(pulled.compat_upscaler == "dlss");
            SX_REQUIRE(pulled.compat_upscaler_mode == "balanced");
            SX_REQUIRE(pulled.compat_frame_generation == "off");
            SX_REQUIRE(pulled.compat_draw_scale == "75%");
            SX_REQUIRE(pulled.compat_first_person);
            SX_REQUIRE(pulled.compat_vignette == "auto");

            // bindings.ini round-trip.
            const std::filesystem::path bpath = data_dir / "bindings.ini";
            lilith::CompatBindingsConfig bc;
            bc.native_aim = false;
            bc.invert_y = true;
            bc.prompts = "playstation";
            bc.gas_rise_ms = 700;
            bc.sprint_mode = "hold";
            SX_REQUIRE(lilith::SaveCompatBindings(bpath, bc, ierr));
            const auto b_back = lilith::LoadCompatBindings(bpath);
            SX_REQUIRE(!b_back.native_aim);
            SX_REQUIRE(b_back.invert_y);
            SX_REQUIRE(b_back.prompts == "playstation");
            SX_REQUIRE(b_back.gas_rise_ms == 700);
            SX_REQUIRE(b_back.sprint_mode == "hold");

            // Named profiles CRUD.
            SX_REQUIRE(lilith::SaveNamedProfile(itmp.path, "RX6750XT", ccfg, ierr));
            const auto profs = lilith::ListNamedProfiles(itmp.path);
            SX_REQUIRE(profs.size() == 2);
            SX_REQUIRE(lilith::RenameNamedProfile(itmp.path, "RX6750XT", "AMD1440p", ierr));
            lilith::LauncherConfig loaded_p;
            SX_REQUIRE(lilith::LoadNamedProfile(itmp.path, "AMD1440p", loaded_p, ierr));
            SX_REQUIRE(loaded_p.compat_hdr_black_level == 35);
            SX_REQUIRE(lilith::DeleteNamedProfile(itmp.path, "AMD1440p", ierr));

            // Real VRAM breakdown & trim.
            const auto vb_over = lilith::EstimateCompatVramBreakdown(pcfg, 8.0, true);
            SX_REQUIRE(vb_over.verdict == "over");
            SX_REQUIRE(!vb_over.segments.empty());
            lilith::LauncherConfig trim_cfg = pcfg;
            SX_REQUIRE(lilith::ApplyVramTrim(trim_cfg, 8.0, true));
            const auto vb_after = lilith::EstimateCompatVramBreakdown(trim_cfg, 8.0, true);
            SX_REQUIRE(vb_after.estimated_gb < vb_over.estimated_gb);

            // Mods toggle & marker.
            const std::filesystem::path mdir = itmp.path / "mods";
            WriteTextFile(mdir / "sample.asi", "stub");
            auto mods = lilith::ListCompatMods(mdir);
            SX_REQUIRE(mods.size() == 1 && mods[0].enabled);
            SX_REQUIRE(lilith::ToggleCompatMod(mods[0], false, ierr));
            mods = lilith::ListCompatMods(mdir);
            SX_REQUIRE(mods.size() == 1 && !mods[0].enabled);
            SX_REQUIRE(lilith::SetAllModsDisabledMarker(mdir, true, ierr));
            SX_REQUIRE(lilith::AreAllModsDisabledByMarker(mdir));
            SX_REQUIRE(lilith::SetAllModsDisabledMarker(mdir, false, ierr));
            SX_REQUIRE(!lilith::AreAllModsDisabledByMarker(mdir));

            // Playtime.
            lilith::AddPlaytimeSeconds(itmp.path, 125);
            SX_REQUIRE(lilith::ReadPlaytimeSeconds(itmp.path) == 125);
            lilith::ResetPlaytimeSeconds(itmp.path);
            SX_REQUIRE(lilith::ReadPlaytimeSeconds(itmp.path) == 0);
        }

        lilith::LauncherConfig bal;
        lilith::ApplyCompatibilityPreset(bal, "balanced");
        SX_REQUIRE(lilith::DetectCompatibilityPreset(bal) == "balanced");
        lilith::ApplyCompatibilityPreset(bal, "max-fps");
        SX_REQUIRE(lilith::DetectCompatibilityPreset(bal) == "max-fps");

        lilith::LauncherConfig pw;
        lilith::ApplyCompatibilityPreset(pw, "portwatch");
        SX_REQUIRE(lilith::DetectCompatibilityPreset(pw) == "portwatch");
        SX_REQUIRE(pw.compat_resolution == "3840x2160");
        SX_REQUIRE(pw.compat_upscaler == "fsr");
        SX_REQUIRE(pw.compat_upscaler_mode == "quality");
        SX_REQUIRE(pw.compat_texture_detail == "full");
        SX_REQUIRE(pw.compat_draw_scale == "100%");
        SX_REQUIRE(pw.compat_crowd_density == "100%");
        SX_REQUIRE(pw.compat_traffic_density == "100%");
        SX_REQUIRE(pw.compat_full_reflections);
        SX_REQUIRE(pw.compat_frame_generation == "off");
        SX_REQUIRE(pw.compat_perf_overlay);
        lilith::ApplyCompatibilityPreset(pw, "quality");
        SX_REQUIRE(lilith::DetectCompatibilityPreset(pw) == "quality");

        lilith::i18n::SetLanguage("pt-PT");
        SX_REQUIRE(std::string(lilith::i18n::Tr("Settings")) != "Settings");
        lilith::i18n::SetLanguage("pt-BR");
        SX_REQUIRE(std::string(lilith::i18n::Tr("PortWatch Test")) == "Teste do PortWatch");
        lilith::i18n::SetLanguage("en");
        SX_REQUIRE(std::string(lilith::i18n::Tr("Settings")) == "Settings");

        const lilith::StageCommand cwarm =
            lilith::BuildStageCommand(lilith::LaunchStage::kWarmup, ccfg, {}, false);
        SX_REQUIRE(cwarm.below_normal_priority);
        SX_REQUIRE(cwarm.command_line.find("prepare-shaders") != std::string::npos);
        SX_REQUIRE(cwarm.command_line.find("--prepare-mode full") != std::string::npos);
        SX_REQUIRE(cwarm.command_line.find("--native") != std::string::npos);
        SX_REQUIRE(cwarm.command_line.find("--jobs 4") != std::string::npos);

        const lilith::StageCommand cdoc =
            lilith::BuildStageCommand(lilith::LaunchStage::kDoctor, ccfg);
        SX_REQUIRE(cdoc.command_line == "bwcompat config");

        const std::string cplan = lilith::FormatDryRunPlanJson(ccfg, cplay, cenv);
        lilith::json::Value cplan_val;
        std::string parse_err;
        SX_REQUIRE(lilith::json::Parse(cplan, cplan_val, parse_err));
        SX_REQUIRE(cplan_val.Find("engine")->AsStringOr() == "compatibility");
        SX_REQUIRE(cplan_val.Find("compat_renderer")->AsStringOr() == "native");

        // Import profiles, settings.ini, menu_style.ini, JSON configs, and save files from another launcher.
        {
            TempDirGuard isrc("import_src");
            TempDirGuard idst("import_dst");
            WriteTextFile(isrc.path / "data" / "00AB1234" / "settings.ini",
                          "[graphics]\n"
                          "upscaler = dlss\n"
                          "upscaler_mode = balanced\n"
                          "frame_generation = 3x\n"
                          "hdr = renodx\n"
                          "draw_scale = 125%\n"
                          "depth_of_field = off\n");
            WriteTextFile(isrc.path / "data" / "00AB1234" / "menu_style.ini", "engine = native\n");
            WriteTextFile(isrc.path / "data" / "00AB1234" / "save0.sav", "SAVE_STUB");
            WriteTextFile(isrc.path / "data" / "00AB1234" / "blocked.exe", "NO_COPY");
            WriteTextFile(isrc.path / "config.json",
                          R"({
                            "options": {
                              "resolution": "3440x1440",
                              "ultrawide": true,
                              "subrenderWorkers": 6,
                              "dsHaptics": true
                            },
                            "env": {
                              "BWCOMPAT_ANISO_16": "1"
                            },
                            "profiles": [
                              {"name": "My RTX Profile", "upscaler": "dlss"}
                            ]
                          })");
            lilith::LauncherConfig icfg;
            const lilith::ImportSummary isum =
                lilith::ImportFromLauncherDirectory(isrc.path, icfg, idst.path);
            SX_REQUIRE(isum.ok);
            SX_REQUIRE(isum.settings_imported >= 8);
            SX_REQUIRE(isum.profiles_imported == 1);
            SX_REQUIRE(isum.saves_copied == 1);
            SX_REQUIRE(isum.files_copied >= 1);
            SX_REQUIRE(icfg.compat_renderer == "native");
            SX_REQUIRE(icfg.compat_upscaler == "dlss");
            SX_REQUIRE(icfg.compat_upscaler_mode == "balanced");
            SX_REQUIRE(icfg.compat_frame_generation == "3x");
            SX_REQUIRE(icfg.compat_hdr == "renodx");
            SX_REQUIRE(icfg.compat_draw_scale == "125%");
            SX_REQUIRE(icfg.compat_depth_of_field == "off");
            SX_REQUIRE(icfg.compat_resolution == "3440x1440");
            SX_REQUIRE(icfg.compat_ultrawide);
            SX_REQUIRE(icfg.compat_subrender_workers == 6);
            SX_REQUIRE(icfg.compat_ds_haptics == "on");
            SX_REQUIRE(icfg.compat_aniso_16);
            const auto copied_save =
                lilith::EngineProfileDir(idst.path, "compatibility") / "data" / "00AB1234" / "save0.sav";
            const auto blocked_exe =
                lilith::EngineProfileDir(idst.path, "compatibility") / "data" / "00AB1234" / "blocked.exe";
            SX_REQUIRE(std::filesystem::exists(copied_save));
            SX_REQUIRE(!std::filesystem::exists(blocked_exe));
        }

        // Other-launcher folder import: section-aware INI, camelCase JSON, sibling
        // -data discovery, saves, mods, shader replacements, bindings, and profile
        // snapshots.
        {
            TempDirGuard vb("import_other");
            const auto root = vb.path / "OtherLauncher";
            const auto root_data = vb.path / "OtherLauncher-data";
            const auto title = root_data / "data" / "7952987A";
            const auto pkg = vb.path / "package";
            TempDirGuard vdst("import_other_dst");

            WriteTextFile(pkg / "appxmanifest.xml",
                          "<Package><Applications><Application Id=\"T\" Executable=\"title_main.exe\" /></Applications></Package>\n");
            WriteTextFile(pkg / "MicrosoftGame.Config", "<Game />\n");
            WriteTextFile(pkg / "title_main.exe", "MZ");
            WriteTextFile(root / "other-launcher.exe", "MZ");

            WriteTextFile(title / "settings.ini",
                          "[picture]\n"
                          "upscaler = fsr\n"
                          "upscaler_mode = quality\n"
                          "frame_generation = 2x\n"
                          "hdr_peak_nits = 1500\n"
                          "[untested]\n"
                          "treeTessellationEnabled = true\n"
                          "directional_shadow_quality = medium\n"
                          "myUnknownSwitch = 7\n");
            WriteTextFile(title / "menu_style.ini",
                          "overlay_theme = dusk\n"
                          "panel_scale = 125%\n");
            WriteTextFile(title / "overlay.ini", "show_fps = true\n");
            WriteTextFile(title / "save0.sav", "LOOSE_SAVE");
            WriteTextFile(title / "saves" / "slot1.sav", "SLOT_ONE");
            WriteTextFile(title / "storage" / "profile.bin", "STORAGE");
            WriteTextFile(title / "saves" / "cache" / "junk.bin", "NO_CACHE");
            WriteTextFile(title / "saves" / "saves-backup-1" / "old.sav", "NO_BACKUP");
            WriteTextFile(title / "saves" / "bad.exe", "NO_EXE");
            WriteTextFile(root_data / "bindings.ini", "move_forward = W\n");

            WriteTextFile(root / "mods" / "Kerosene.asi", "ASI");
            WriteTextFile(root / "mods" / "ViceHook.dll", "DLL");
            WriteTextFile(root / "mods" / "Kerosene" / "extra.dat", "DATA");
            WriteTextFile(root / "mods" / "cache" / "junk.bin", "NO_CACHE");
            WriteTextFile(root / "mods" / "all-off.txt", "NO_MARKER");
            WriteTextFile(root / "mods" / "mods.ini", "NO_INI");
            WriteTextFile(root / "mods" / "bad.exe", "NO_EXE");
            WriteTextFile(root / "mods" / "bbc_mods.dll", "NO_ROOT_DLL");
            WriteTextFile(root / "mods" / "xinput1_4.dll", "NO_ROOT_DLL");

            WriteTextFile(root / "shader-replace" / "abc.dxil", "DXIL");
            WriteTextFile(root / "shader-replace" / "abc.views", "VIEWS");
            WriteTextFile(root / "shader-replace" / "note.txt", "NO_TEXT");
            WriteTextFile(root / "shader-replace" / "nvidia-od" / "other.dxil", "NO_SUBDIR");
            WriteTextFile(root / "profiles" / "AltProfile.json",
                          R"({"upscaler":"xess","upscalerMode":"performance"})");

            const std::string root_cfg =
                "{\n"
                "  \"paths\": {\n"
                "    \"gameDir\": \"" + pkg.generic_string() + "\",\n"
                "    \"larpExe\": \"" + (root / "other-launcher.exe").generic_string() + "\",\n"
                "    \"dataDir\": \"" + (root_data / "data").generic_string() + "\",\n"
                "    \"cacheDir\": \"" + (root_data / "cache").generic_string() + "\",\n"
                "    \"bindings\": \"" + (root_data / "bindings.ini").generic_string() + "\",\n"
                "    \"shaderReplace\": \"" + (root / "shader-replace").generic_string() + "\",\n"
                "    \"modsDir\": \"" + (root / "mods").generic_string() + "\"\n"
                "  },\n"
                "  \"launch\": {\n"
                "    \"renderer\": \"normal\",\n"
                "    \"subrenderWorkers\": 7,\n"
                "    \"dsLightbar\": \"dynamic\",\n"
                "    \"dstorageCacheGb\": 32,\n"
                "    \"upscaler\": \"fsr\",\n"
                "    \"upscalerMode\": \"quality\",\n"
                "    \"frameGeneration\": \"2x\",\n"
                "    \"streamBudget\": 5120,\n"
                "    \"cardBudget\": 8192,\n"
                "    \"keptMipsMb\": 256,\n"
                "    \"customEnv\": \"BWCOMPAT_EXTRA=1\"\n"
                "  },\n"
                "  \"profiles\": [\n"
                "    {\"name\": \"Other MX\", \"upscaler\": \"dlss\", \"upscalerMode\": \"balanced\"}\n"
                "  ],\n"
                "  \"data_root\": \"C:\\\\ShouldNotImportData\",\n"
                "  \"cache_root\": \"C:\\\\ShouldNotImportCache\",\n"
                "  \"runner_path\": \"C:\\\\ShouldNotUseRunner.exe\",\n"
                "  \"larp_exe\": \"C:\\\\ShouldNotUseLarp.exe\",\n"
                "  \"compat_exe_path\": \"C:\\\\ShouldNotUseCompat.exe\"\n"
                "}\n";
            WriteTextFile(root / "launcher-config.json", root_cfg);

            lilith::LauncherConfig icfg;
            const lilith::LauncherConfig before = icfg;
            const lilith::ImportSummary isum =
                lilith::ImportFromLauncherDirectory(root, icfg, vdst.path);
            SX_REQUIRE(isum.ok);
            SX_REQUIRE(isum.settings_imported >= 15);
            SX_REQUIRE(isum.profiles_imported == 2);
            SX_REQUIRE(isum.saves_copied == 3);
            SX_REQUIRE(isum.mods_copied == 3);
            SX_REQUIRE(isum.shader_replacements_copied == 2);
            SX_REQUIRE(isum.files_copied == 9);
            SX_REQUIRE(isum.files_skipped >= 4);
            SX_REQUIRE(icfg.compat_renderer == "translated");
            SX_REQUIRE(icfg.compat_upscaler == "fsr");
            SX_REQUIRE(icfg.compat_upscaler_mode == "quality");
            SX_REQUIRE(icfg.compat_frame_generation == "2x");
            SX_REQUIRE(icfg.compat_hdr_peak_nits == 1500);
            SX_REQUIRE(icfg.compat_subrender_workers == 7);
            SX_REQUIRE(icfg.compat_ds_lightbar == "dynamic");
            SX_REQUIRE(icfg.compat_dstorage_cache_gb == 32);
            SX_REQUIRE(icfg.compat_stream_budget_mb == 5120);
            SX_REQUIRE(icfg.compat_card_budget_mb == 8192);
            SX_REQUIRE(icfg.compat_kept_mips_mb == 256);
            SX_REQUIRE(icfg.compat_custom_env == "BWCOMPAT_EXTRA=1");
            SX_REQUIRE(icfg.compat_tree_tessellation == "on");
            SX_REQUIRE(icfg.compat_overlay_theme == "sunset");
            SX_REQUIRE(icfg.compat_panel_scale == "125%");
            SX_REQUIRE(icfg.compat_perf_overlay);
            SX_REQUIRE(icfg.package_dir == pkg.generic_string());
            SX_REQUIRE(icfg.data_root == before.data_root);
            SX_REQUIRE(icfg.cache_root == before.cache_root);
            SX_REQUIRE(icfg.runner_path == before.runner_path);
            SX_REQUIRE(icfg.compat_exe_path == before.compat_exe_path);
            bool found_unknown_override = false;
            bool found_known_override = false;
            for (const auto& kv : icfg.compat_engine_overrides) {
                if (kv.first == "myUnknownSwitch" && kv.second == "7") found_unknown_override = true;
                if (kv.first == "directional_shadow_quality" && kv.second == "medium") {
                    found_known_override = true;
                }
                SX_REQUIRE(kv.first != "treeTessellationEnabled");
            }
            SX_REQUIRE(found_unknown_override);
            SX_REQUIRE(found_known_override);

            const auto cprof = lilith::EngineProfileDir(vdst.path, "compatibility");
            SX_REQUIRE(std::filesystem::exists(cprof / "data" / "7952987A" / "save0.sav"));
            SX_REQUIRE(std::filesystem::exists(cprof / "data" / "7952987A" / "saves" / "slot1.sav"));
            SX_REQUIRE(std::filesystem::exists(cprof / "data" / "7952987A" / "storage" / "profile.bin"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "data" / "7952987A" / "saves" / "cache" / "junk.bin"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "data" / "7952987A" / "saves" / "saves-backup-1"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "data" / "7952987A" / "saves" / "bad.exe"));
            SX_REQUIRE(icfg.compat_bindings_path == (cprof / "data" / "bindings.ini").string());
            SX_REQUIRE(ReadTextFile(cprof / "data" / "bindings.ini") == "move_forward = W\n");
            SX_REQUIRE(std::filesystem::exists(cprof / "mods" / "Kerosene.asi"));
            SX_REQUIRE(std::filesystem::exists(cprof / "mods" / "ViceHook.dll"));
            SX_REQUIRE(std::filesystem::exists(cprof / "mods" / "Kerosene" / "extra.dat"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "mods" / "cache"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "mods" / "all-off.txt"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "mods" / "mods.ini"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "mods" / "bad.exe"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "mods" / "bbc_mods.dll"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "mods" / "xinput1_4.dll"));
            SX_REQUIRE(icfg.compat_shader_replace == (cprof / "shader-replace").string());
            SX_REQUIRE(std::filesystem::exists(cprof / "shader-replace" / "abc.dxil"));
            SX_REQUIRE(std::filesystem::exists(cprof / "shader-replace" / "abc.views"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "shader-replace" / "note.txt"));
            SX_REQUIRE(!std::filesystem::exists(cprof / "shader-replace" / "nvidia-od"));
            SX_REQUIRE(std::filesystem::exists(vdst.path / "profiles" / "imported" / "Other-MX.json"));
            SX_REQUIRE(std::filesystem::exists(vdst.path / "profiles" / "imported" / "AltProfile.json"));
        }

        // Per-category checkboxes, all-false validation, existing-target skip, and
        // a custom mods directory.
        {
            TempDirGuard gsrc("import_opts_src");
            const auto gate = gsrc.path / "gate";
            WriteTextFile(gate / "data" / "11223344" / "settings.ini", "[picture]\nupscaler = dlss\n");
            WriteTextFile(gate / "data" / "11223344" / "save9.sav", "SAVE");
            WriteTextFile(gate / "mods" / "a.asi", "ASI");
            WriteTextFile(gate / "mods" / "b.dll", "DLL");
            WriteTextFile(gate / "shader-replace" / "s.dxil", "DXIL");
            WriteTextFile(gate / "config.json",
                          R"({"profiles":[{"name":"P1","upscaler":"fsr"}],"upscaler":"xess"})");

            {
                TempDirGuard gd("import_opts_none");
                lilith::LauncherConfig c;
                lilith::ImportOptions none;
                none.settings = none.profiles = none.saves = none.mods = none.shader_replacements = false;
                const auto r = lilith::ImportFromLauncherDirectory(gate, c, gd.path, none);
                SX_REQUIRE(!r.ok);
                SX_REQUIRE(r.error == "Select at least one thing to import.");
            }
            {
                TempDirGuard gd("import_opts_saves");
                lilith::LauncherConfig c;
                const auto before = c;
                lilith::ImportOptions o;
                o.settings = false; o.profiles = false; o.saves = true; o.mods = false; o.shader_replacements = false;
                const auto r = lilith::ImportFromLauncherDirectory(gate, c, gd.path, o);
                SX_REQUIRE(r.ok);
                SX_REQUIRE(r.settings_imported == 0);
                SX_REQUIRE(r.profiles_imported == 0);
                SX_REQUIRE(r.saves_copied == 1);
                SX_REQUIRE(r.mods_copied == 0);
                SX_REQUIRE(r.shader_replacements_copied == 0);
                SX_REQUIRE(c.compat_upscaler == before.compat_upscaler);
                SX_REQUIRE(std::filesystem::exists(
                    lilith::EngineProfileDir(gd.path, "compatibility") / "data" / "11223344" / "save9.sav"));
                SX_REQUIRE(!std::filesystem::exists(gd.path / "profiles" / "imported" / "P1.json"));
                SX_REQUIRE(!std::filesystem::exists(
                    lilith::EngineProfileDir(gd.path, "compatibility") / "mods" / "a.asi"));
            }
            {
                TempDirGuard gd("import_opts_mods");
                lilith::LauncherConfig c;
                const auto before = c;
                lilith::ImportOptions o;
                o.settings = false; o.profiles = false; o.saves = false; o.mods = true; o.shader_replacements = false;
                const auto r = lilith::ImportFromLauncherDirectory(gate, c, gd.path, o);
                SX_REQUIRE(r.ok);
                SX_REQUIRE(r.mods_copied == 2);
                SX_REQUIRE(r.saves_copied == 0);
                SX_REQUIRE(r.shader_replacements_copied == 0);
                SX_REQUIRE(r.settings_imported == 0);
                SX_REQUIRE(r.profiles_imported == 0);
                SX_REQUIRE(c.compat_upscaler == before.compat_upscaler);
                SX_REQUIRE(ReadTextFile(lilith::EngineProfileDir(gd.path, "compatibility") / "mods" / "a.asi") == "ASI");
                SX_REQUIRE(ReadTextFile(gate / "mods" / "a.asi") == "ASI");
            }
            {
                TempDirGuard gd("import_opts_shader");
                lilith::LauncherConfig c;
                lilith::ImportOptions o;
                o.settings = false; o.profiles = false; o.saves = false; o.mods = false; o.shader_replacements = true;
                const auto r = lilith::ImportFromLauncherDirectory(gate, c, gd.path, o);
                SX_REQUIRE(r.ok);
                SX_REQUIRE(r.shader_replacements_copied == 1);
                SX_REQUIRE(r.mods_copied == 0);
                SX_REQUIRE(r.saves_copied == 0);
                const auto cprof = lilith::EngineProfileDir(gd.path, "compatibility");
                SX_REQUIRE(c.compat_shader_replace == (cprof / "shader-replace").string());
                SX_REQUIRE(ReadTextFile(cprof / "shader-replace" / "s.dxil") == "DXIL");
            }
            {
                TempDirGuard gd("import_opts_profiles");
                lilith::LauncherConfig c;
                const auto before = c;
                lilith::ImportOptions o;
                o.settings = false; o.profiles = true; o.saves = false; o.mods = false; o.shader_replacements = false;
                const auto r = lilith::ImportFromLauncherDirectory(gate, c, gd.path, o);
                SX_REQUIRE(r.ok);
                SX_REQUIRE(r.profiles_imported == 1);
                SX_REQUIRE(r.settings_imported == 0);
                SX_REQUIRE(r.saves_copied == 0);
                SX_REQUIRE(r.mods_copied == 0);
                SX_REQUIRE(c.compat_upscaler == before.compat_upscaler);
                SX_REQUIRE(std::filesystem::exists(gd.path / "profiles" / "imported" / "P1.json"));
            }
            {
                TempDirGuard gd("import_opts_settings");
                lilith::LauncherConfig c;
                lilith::ImportOptions o;
                o.settings = true; o.profiles = false; o.saves = false; o.mods = false; o.shader_replacements = false;
                const auto r = lilith::ImportFromLauncherDirectory(gate, c, gd.path, o);
                SX_REQUIRE(r.ok);
                SX_REQUIRE(r.settings_imported >= 1);
                SX_REQUIRE(r.profiles_imported == 0);
                SX_REQUIRE(r.saves_copied == 0);
                SX_REQUIRE(r.mods_copied == 0);
                SX_REQUIRE(r.shader_replacements_copied == 0);
                SX_REQUIRE(c.compat_upscaler == "xess");
                SX_REQUIRE(!std::filesystem::exists(gd.path / "profiles" / "imported"));
            }
            {
                TempDirGuard gd("import_opts_existing");
                TempDirGuard cmods("import_opts_custom_mods");
                lilith::LauncherConfig c;
                c.compat_mods_dir = cmods.path.string();
                WriteTextFile(cmods.path / "a.asi", "OLD");
                lilith::ImportOptions o;
                o.settings = false; o.profiles = false; o.saves = false; o.mods = true; o.shader_replacements = false;
                const auto r = lilith::ImportFromLauncherDirectory(gate, c, gd.path, o);
                SX_REQUIRE(r.ok);
                SX_REQUIRE(r.mods_copied == 1);
                SX_REQUIRE(r.files_skipped >= 1);
                SX_REQUIRE(ReadTextFile(cmods.path / "a.asi") == "OLD");
                SX_REQUIRE(ReadTextFile(cmods.path / "b.dll") == "DLL");
                SX_REQUIRE(!std::filesystem::exists(
                    lilith::EngineProfileDir(gd.path, "compatibility") / "mods" / "a.asi"));
                SX_REQUIRE(c.compat_mods_dir == cmods.path.string());
            }
            {
                TempDirGuard empty_src("import_empty_src");
                TempDirGuard empty_dst("import_empty_dst");
                WriteTextFile(empty_src.path / "readme.txt", "nothing to import");
                lilith::LauncherConfig c;
                const auto r = lilith::ImportFromLauncherDirectory(empty_src.path, c, empty_dst.path);
                SX_REQUIRE(!r.ok);
                SX_REQUIRE(r.error.find("No compatible") != std::string::npos);
            }
        }

        // Sibling "-data" root discovery and accepted %APPDATA% launcher config
        // matching by path overlap.
#if defined(_WIN32)
        {
            TempDirGuard ab("import_appdata");
            const auto root = ab.path / "OtherLauncher";
            const auto root_data = ab.path / "OtherLauncher-data";
            const auto appdata = ab.path / "Roaming";
            WriteTextFile(root / "other-launcher.exe", "MZ");
            WriteTextFile(root / "other.exe", "MZ");
            WriteTextFile(root_data / "data" / "7952987A" / "settings.ini",
                          "[picture]\nupscaler = dlss\nupscaler_mode = balanced\n");
            WriteTextFile(root_data / "data" / "7952987A" / "saves" / "slot.sav", "SIBLING_SAVE");
            const std::string accepted =
                "{\n"
                "  \"paths\": {\n"
                "    \"larpExe\": \"" + (root / "other-launcher.exe").generic_string() + "\",\n"
                "    \"dataDir\": \"" + (root_data / "data").generic_string() + "\"\n"
                "  },\n"
                "  \"launch\": {\"renderer\": \"normal\", \"subrenderWorkers\": 6}\n"
                "}\n";
            WriteTextFile(appdata / "app.other-launcher" / "launcher-config.json", accepted);
            WriteTextFile(appdata / "app.other-launcher" / "profiles" / "Profile 1.json",
                          R"({"upscaler":"fsr","upscalerMode":"balanced"})");
            const std::string unrelated =
                "{\n"
                "  \"paths\": {\n"
                "    \"larpExe\": \"" + (ab.path / "Other" / "x.exe").generic_string() + "\",\n"
                "    \"dataDir\": \"" + (ab.path / "OtherData").generic_string() + "\"\n"
                "  },\n"
                "  \"launch\": {\"upscaler\": \"xess\", \"renderer\": \"native\"}\n"
                "}\n";
            WriteTextFile(appdata / "unrelated.app" / "launcher-config.json", unrelated);
            WriteTextFile(appdata / "unrelated.app" / "profiles" / "Unrelated.json",
                          R"({"upscaler":"xess"})");

            std::string old_appdata;
            {
                const DWORD len = GetEnvironmentVariableA("APPDATA", nullptr, 0);
                if (len > 0) {
                    std::string buf(static_cast<std::size_t>(len), '\0');
                    const DWORD written = GetEnvironmentVariableA("APPDATA", buf.data(), len);
                    if (written > 0 && written < len) {
                        buf.resize(written);
                        old_appdata = std::move(buf);
                    }
                }
            }
            SX_REQUIRE(SetEnvironmentVariableA("APPDATA", appdata.string().c_str()) != 0);
            TempDirGuard adst("import_appdata_dst");
            lilith::LauncherConfig icfg;
            const lilith::ImportSummary isum =
                lilith::ImportFromLauncherDirectory(root, icfg, adst.path);
            SetEnvironmentVariableA("APPDATA", old_appdata.empty() ? nullptr : old_appdata.c_str());
            SX_REQUIRE(isum.ok);
            SX_REQUIRE(isum.profiles_imported == 1);
            SX_REQUIRE(isum.saves_copied == 1);
            SX_REQUIRE(icfg.compat_upscaler == "dlss");
            SX_REQUIRE(icfg.compat_upscaler_mode == "balanced");
            SX_REQUIRE(icfg.compat_renderer == "translated");
            SX_REQUIRE(icfg.compat_subrender_workers == 6);
            SX_REQUIRE(std::filesystem::exists(adst.path / "profiles" / "imported" / "Profile-1.json"));
            SX_REQUIRE(!std::filesystem::exists(adst.path / "profiles" / "imported" / "Unrelated.json"));
        }
#endif
    }

    // FasterMP multiplayer validation, parsing, SHA-256, Ed25519 signature, and online env isolation.
    {
        SX_REQUIRE(lilith::ComputeSha256Hex(reinterpret_cast<const std::uint8_t*>("abc"), 3) ==
                   "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

        // Published FasterMP build 214 manifest and Ed25519 signature.
        const std::string pub_manifest =
            R"({"build":214,"host_sha256":"e0425a709b9c8a524e3d43d4de42dd99fd14444c03f85a271afe26273ae18d41","servers":{"sixm-server-linux-x86_64":"61cec2b79ad2b095dcaa51db6ae2f71470ee77b3f86d5ee658694fc67682575f","sixm-server.exe":"0122708681c000e7c86885106be0a93895eee0c93dbbf87b67da19724128e4a7"},"sha256":"c10d36f76b7bd0e8ff12d1824d28e95e455a114b80836b188f3ba3ffaba64061"})";
        const std::string pub_sig =
            "46c481a8deb20e477dde866a4eaef1a98a59c8b7ec36220e13e83378dbd2656e9cd81b15bbaa44081808bb2051e84780b5e949be426ee14bd31db00d17410000\n";
        lilith::FasterMpManifest parsed_manifest;
        std::string verr;
        SX_REQUIRE(lilith::VerifyFasterMpManifest(
            lilith::GetFasterMpReleaseKey(), pub_manifest, pub_sig, lilith::kFasterMpMinBuild, parsed_manifest, verr));
        SX_REQUIRE(parsed_manifest.build == 214);
        SX_REQUIRE(parsed_manifest.sha256 == "c10d36f76b7bd0e8ff12d1824d28e95e455a114b80836b188f3ba3ffaba64061");
        SX_REQUIRE(parsed_manifest.host_sha256 == "e0425a709b9c8a524e3d43d4de42dd99fd14444c03f85a271afe26273ae18d41");

        // Tampered manifest or older minimum build must be rejected.
        std::string tampered = pub_manifest;
        tampered[10] = '5';
        SX_REQUIRE(!lilith::VerifyFasterMpManifest(
            lilith::GetFasterMpReleaseKey(), tampered, pub_sig, lilith::kFasterMpMinBuild, parsed_manifest, verr));
        SX_REQUIRE(!lilith::VerifyFasterMpManifest(
            lilith::GetFasterMpReleaseKey(), pub_manifest, pub_sig, 215, parsed_manifest, verr));
        SX_REQUIRE(!lilith::VerifyFasterMpManifest(
            lilith::GetFasterMpReleaseKey(), pub_manifest, "00", lilith::kFasterMpMinBuild, parsed_manifest, verr));

        // Player name validation.
        for (const char* bad : {"", "ab", "a-very-long-name-x", "-abc", "abc_", "a  b", "Player", "unnamed", "a\nb"}) {
            SX_REQUIRE(!lilith::ValidateFasterMpPlayerName(bad));
        }
        for (const char* good : {"abc", "Alex Rivera", "a_b-c 9", "Sixteen letters1"}) {
            SX_REQUIRE(lilith::ValidateFasterMpPlayerName(good));
        }

        // Save/load player name and launch-join choice in a temp dir.
        TempDirGuard mp_tmp("mp_state");
        std::string mp_err;
        SX_REQUIRE(!lilith::SaveFasterMpPlayerName("Player", mp_err, mp_tmp.path));
        SX_REQUIRE(lilith::SaveFasterMpPlayerName("Alex Rivera", mp_err, mp_tmp.path));
        SX_REQUIRE(lilith::LoadFasterMpPlayerName(mp_tmp.path) == "Alex Rivera");

        const std::string fp64(64, 'A');
        lilith::FasterMpJoinChoice ch{"play.example.com:30120", fp64, "story"};
        SX_REQUIRE(lilith::SaveFasterMpJoinChoice(ch, mp_err, mp_tmp.path));
        SX_REQUIRE(lilith::HasFasterMpJoinFile(mp_tmp.path));
        const std::string join_txt = ReadTextFile(mp_tmp.path / "launch-join.txt");
        SX_REQUIRE(join_txt == "play.example.com:30120 " + std::string(64, 'a') + " story");
        SX_REQUIRE(lilith::SaveFasterMpJoinChoice(std::nullopt, mp_err, mp_tmp.path));
        SX_REQUIRE(!lilith::HasFasterMpJoinFile(mp_tmp.path));

        // Server JSON parsing: mode suffix, tag filter, bad row skip, fullest-first sort.
        const std::string fp_b(64, 'b');
        const std::string servers_json =
            std::string(R"json({"servers":[{"name":"Small\nHub (Free Roam)","description":"Line1\tLine2","tags":["first-join-v1","rp","eu"],"player_count":3,"max_players":32,"join":"a.example:30120","fingerprint":")json") +
            fp_b +
            std::string(R"json("},{"name":"Invalid Entry","join":"bad-no-port","fingerprint":")json") +
            fp_b +
            std::string(R"json("},{"name":"Big Story (Story Mode)","description":"Co-op","tags":["coop"],"players":[1,2,3,4,5],"max_players":16,"join":"b.example:30121","fingerprint":")json") +
            fp64 +
            std::string(R"json("}]})json");
        std::vector<lilith::FasterMpServer> srvs;
        SX_REQUIRE(lilith::ParseFasterMpServersJson(servers_json, srvs, mp_err));
        SX_REQUIRE(srvs.size() == 2);
        SX_REQUIRE(srvs[0].name == "Big Story (Story Mode)");
        SX_REQUIRE(srvs[0].mode == "story");
        SX_REQUIRE(srvs[0].players == 5);
        SX_REQUIRE(srvs[1].name == "Small Hub (Free Roam)");
        SX_REQUIRE(srvs[1].mode == "free");
        SX_REQUIRE(srvs[1].description == "Line1 Line2");
        SX_REQUIRE(srvs[1].tags.size() == 2);

        // Online play env vars are stripped on normal Play and added only via ApplyOnlinePlayEnv.
        lilith::LauncherConfig mcfg;
        mcfg.engine = "compatibility";
        const std::vector<std::pair<std::string, std::string>> dirty_env = {
            {"BWCOMPAT_PLAY_ONLINE", "1"},
            {"FASTERMP_NO_ANALYTICS", "1"},
            {"SIXM_LAUNCH_JOIN", "1"},
            {"USER_KEEP", "yes"},
        };
        auto clean_env = lilith::BuildChildEnvironment(mcfg, dirty_env);
        auto has_key = [](const lilith::EnvBuildResult& res, std::string_view k) {
            for (const auto& kv : res.env) {
                if (kv.first == k) return true;
            }
            return false;
        };
        SX_REQUIRE(!has_key(clean_env, "BWCOMPAT_PLAY_ONLINE"));
        SX_REQUIRE(!has_key(clean_env, "FASTERMP_NO_ANALYTICS"));
        SX_REQUIRE(!has_key(clean_env, "SIXM_LAUNCH_JOIN"));
        SX_REQUIRE(has_key(clean_env, "USER_KEEP"));
        lilith::ApplyOnlinePlayEnv(clean_env, true);
        SX_REQUIRE(has_key(clean_env, "BWCOMPAT_PLAY_ONLINE"));
        SX_REQUIRE(has_key(clean_env, "FASTERMP_NO_ANALYTICS"));
        SX_REQUIRE(has_key(clean_env, "SIXM_LAUNCH_JOIN"));
    }

    // #4 Settings row metadata, inverted upscaler label warning, hardware-matched preset.
    {
        const lilith::SettingRowMeta* up = lilith::FindSettingRowMeta("s_up");
        SX_REQUIRE(up != nullptr && up->restart && up->reset_to == 0);
        const lilith::SettingRowMeta* fcap = lilith::FindSettingRowMeta("##s_fcap");
        SX_REQUIRE(fcap != nullptr && !fcap->restart && fcap->reset_to == -1);
        const lilith::SettingRowMeta* rwin = lilith::FindSettingRowMeta("s_rwin");
        SX_REQUIRE(rwin != nullptr && rwin->reset_to == 1);
        SX_REQUIRE(lilith::FindSettingRowMeta("##ov_texture_quality") == nullptr);
        SX_REQUIRE(lilith::FindSettingRowMeta(nullptr) == nullptr);

        SX_REQUIRE(lilith::IsUpscalerModeHighCost("quality"));
        SX_REQUIRE(lilith::IsUpscalerModeHighCost("ultra quality"));
        SX_REQUIRE(lilith::IsUpscalerModeHighCost("native"));
        SX_REQUIRE(!lilith::IsUpscalerModeHighCost("performance"));
        SX_REQUIRE(!lilith::IsUpscalerModeHighCost("balanced"));
        SX_REQUIRE(!lilith::IsUpscalerModeHighCost("auto"));

        const double gib = 1024.0 * 1024.0 * 1024.0;
        lilith::HardwareInfo low;
        low.cpu_threads = 4;
        low.ram_bytes = static_cast<unsigned long long>(8 * gib);
        low.vram_bytes = static_cast<unsigned long long>(6 * gib);
        low.os_build = 26100;
        SX_REQUIRE(lilith::RecommendPresetForHardware(low) == "max-fps");
        lilith::HardwareInfo mid;
        mid.cpu_threads = 8;
        mid.ram_bytes = static_cast<unsigned long long>(16 * gib);
        mid.vram_bytes = static_cast<unsigned long long>(8 * gib);
        mid.os_build = 26100;
        SX_REQUIRE(lilith::RecommendPresetForHardware(mid) == "performance");
        lilith::HardwareInfo good;
        good.cpu_threads = 16;
        good.ram_bytes = static_cast<unsigned long long>(32 * gib);
        good.vram_bytes = static_cast<unsigned long long>(12 * gib);
        good.os_build = 26100;
        SX_REQUIRE(lilith::RecommendPresetForHardware(good) == "quality");
        lilith::HardwareInfo old_win = good;
        old_win.os_build = 22631;
        SX_REQUIRE(lilith::RecommendPresetForHardware(old_win) == "balanced");
        lilith::HardwareInfo top;
        top.cpu_threads = 24;
        top.ram_bytes = static_cast<unsigned long long>(64 * gib);
        top.vram_bytes = static_cast<unsigned long long>(24 * gib);
        top.os_build = 26100;
        SX_REQUIRE(lilith::RecommendPresetForHardware(top) == "max-quality");
        SX_REQUIRE(lilith::RecommendPresetForHardware(lilith::HardwareInfo{}) == "balanced");

        lilith::LauncherConfig hw_cfg;
        hw_cfg.compat_console = "series-s";
        lilith::HardwareInfo nv = good;
        nv.gpu_vendor_id = 0x10DE;
        lilith::ApplyHardwareMatchedPreset(hw_cfg, nv);
        SX_REQUIRE(hw_cfg.compat_upscaler == "dlss");
        SX_REQUIRE(hw_cfg.compat_upscaler_mode == "quality");
        SX_REQUIRE(hw_cfg.compat_console == "series-s");
        lilith::LauncherConfig amd_cfg;
        lilith::HardwareInfo amd = low;
        amd.gpu_vendor_id = 0x1002;
        lilith::ApplyHardwareMatchedPreset(amd_cfg, amd);
        SX_REQUIRE(amd_cfg.compat_upscaler == "fsr");
        SX_REQUIRE(amd_cfg.compat_upscaler_mode == "performance");
        SX_REQUIRE(amd_cfg.compat_console == "series-x");

        const lilith::HardwareInfo probed = lilith::ProbeHardwareInfo();
        SX_REQUIRE(probed.cpu_threads > 0);
#if defined(_WIN32)
        SX_REQUIRE(probed.ram_bytes > 0);
        SX_REQUIRE(probed.os_build > 0);
#endif
    }

    // #1 Pre-flight system checklist: parsers, classification, dismiss list.
    {
        bool sys_managed = false;
        SX_REQUIRE(lilith::ParsePagefileMaxMb("C:\\pagefile.sys 8192 32768", sys_managed) == 32768);
        SX_REQUIRE(!sys_managed);
        SX_REQUIRE(lilith::ParsePagefileMaxMb("C:\\pagefile.sys 0 0", sys_managed) == 0);
        SX_REQUIRE(sys_managed);
        SX_REQUIRE(lilith::ParsePagefileMaxMb("C:\\pagefile.sys 4096 0", sys_managed) == 4096);
        SX_REQUIRE(!sys_managed);
        SX_REQUIRE(lilith::ParsePagefileMaxMb("", sys_managed) == 0);

        unsigned char blob[12] = {};
        blob[0] = 0xFF;
        blob[1] = 0xFE;
        blob[2] = 2;
        blob[4] = 0x80;
        blob[5] = 0xBB;
        blob[6] = 0;
        blob[7] = 0;
        SX_REQUIRE(lilith::ParseWaveSampleRateFromBlob(blob, sizeof(blob)) == 48000);
        blob[4] = 0x44;
        blob[5] = 0xAC;
        SX_REQUIRE(lilith::ParseWaveSampleRateFromBlob(blob, sizeof(blob)) == 44100);
        SX_REQUIRE(lilith::ParseWaveSampleRateFromBlob(blob, 4) == 0);
        SX_REQUIRE(lilith::ParseWaveSampleRateFromBlob(nullptr, 12) == 0);

        SX_REQUIRE(lilith::IsKnownOverlayProcess("RTSS.exe"));
        SX_REQUIRE(lilith::IsKnownOverlayProcess("msiafterburner.exe"));
        SX_REQUIRE(!lilith::IsKnownOverlayProcess("notepad.exe"));

        const std::string cmd = lilith::DefenderExclusionCommand({"C:\\Games\\Lilith", "D:\\Runner Folder"});
        SX_REQUIRE(cmd.find("Add-MpPreference -ExclusionPath") == 0);
        SX_REQUIRE(cmd.find("\"C:\\Games\\Lilith\"") != std::string::npos);
        SX_REQUIRE(cmd.find("\"D:\\Runner Folder\"") != std::string::npos);

        SX_REQUIRE(lilith::PreflightDismiss("", "pagefile") == "pagefile");
        SX_REQUIRE(lilith::PreflightDismiss("pagefile", "pagefile") == "pagefile");
        const std::string two = lilith::PreflightDismiss("pagefile", "overlays");
        SX_REQUIRE(two == "pagefile,overlays");
        SX_REQUIRE(lilith::PreflightIsDismissed(two, "overlays"));
        SX_REQUIRE(!lilith::PreflightIsDismissed(two, "audio"));
        SX_REQUIRE(lilith::PreflightDismissedCount(two) == 2);
        SX_REQUIRE(lilith::PreflightDismissedCount("") == 0);

        lilith::PreflightInputs bad;
        bad.doctor_valid = true;
        bad.gpu_upload_heap_supported = false;
        bad.os_build = 22631;
        bad.pagefile_max_mb = 8ULL * 1024ULL;
        bad.c_free_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL;
        bad.audio_sample_rate = 44100;
        bad.overlay_processes = {"RTSS.exe"};
        bad.sm66 = true;
        auto find_item = [](const std::vector<lilith::PreflightItem>& items, const char* id) -> const lilith::PreflightItem* {
            for (const auto& it : items) {
                if (it.id == id) return &it;
            }
            return nullptr;
        };
        const auto bad_items = lilith::EvaluatePreflight(bad);
        SX_REQUIRE(find_item(bad_items, "gpu_upload") != nullptr &&
                   find_item(bad_items, "gpu_upload")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "gpu_upload")->action == "rebar");
        SX_REQUIRE(find_item(bad_items, "os_build")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "pagefile")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "c_free")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "audio")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "overlays")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "cpu_avx2")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "d3d12_features")->status == lilith::PreflightStatus::kWarn);
        SX_REQUIRE(find_item(bad_items, "defender")->status == lilith::PreflightStatus::kInfo);

        lilith::PreflightInputs good;
        good.doctor_valid = true;
        good.gpu_upload_heap_supported = true;
        good.os_build = 26100;
        good.pagefile_max_mb = 32ULL * 1024ULL;
        good.c_free_bytes = 64ULL * 1024ULL * 1024ULL * 1024ULL;
        good.defender_checked = true;
        good.defender_excluded = true;
        good.audio_sample_rate = 48000;
        good.avx2 = true;
        good.sm66 = true;
        good.enhanced_barriers = true;
        good.mesh_shaders = true;
        good.dxr11 = true;
        good.gpu_vendor_id = 0x10DE;
        good.driver_version = "32.0.15.6070";
        const auto good_items = lilith::EvaluatePreflight(good);
        int warnings = 0;
        for (const auto& it : good_items) {
            if (it.status == lilith::PreflightStatus::kWarn || it.status == lilith::PreflightStatus::kFail) ++warnings;
        }
        SX_REQUIRE(warnings == 0);
        SX_REQUIRE(find_item(good_items, "shader_heap")->status == lilith::PreflightStatus::kPass);

        lilith::LauncherConfig pcfg;
        pcfg.preflight_dismissed = two;
        const lilith::ConfigLoadResult preload = lilith::LoadConfigFromString(lilith::SerializeConfig(pcfg));
        SX_REQUIRE(preload.ok);
        SX_REQUIRE(preload.config.preflight_dismissed == two);
    }

    // #2 Mods installer policy, host detection, verified tool updates.
    {
        SX_REQUIRE(lilith::IsSafeArchiveEntryPath("sub/mod.dll"));
        SX_REQUIRE(lilith::IsSafeArchiveEntryPath("mod.asi"));
        SX_REQUIRE(!lilith::IsSafeArchiveEntryPath("../evil.dll"));
        SX_REQUIRE(!lilith::IsSafeArchiveEntryPath("a/../../evil.dll"));
        SX_REQUIRE(!lilith::IsSafeArchiveEntryPath("/abs/mod.dll"));
        SX_REQUIRE(!lilith::IsSafeArchiveEntryPath("C:\\abs\\mod.dll"));
        SX_REQUIRE(!lilith::IsSafeArchiveEntryPath("a\\..\\b.dll"));
        SX_REQUIRE(lilith::IsAllowedModFileExtension("mod.dll"));
        SX_REQUIRE(lilith::IsAllowedModFileExtension("PACK/readme.txt"));
        SX_REQUIRE(!lilith::IsAllowedModFileExtension("setup.exe"));
        SX_REQUIRE(lilith::IsRejectedModEntryName("run.bat"));
        SX_REQUIRE(lilith::IsRejectedModEntryName("hook.ps1"));
        SX_REQUIRE(lilith::IsRejectedModEntryName("inner.zip"));
        SX_REQUIRE(!lilith::IsRejectedModEntryName("mod.dll"));

        const auto plan_ok = lilith::PlanModArchive({"mod.dll", "readme.txt", "run.bat", "sub/data.ini"});
        SX_REQUIRE(plan_ok.error.empty());
        SX_REQUIRE(plan_ok.unpack.size() == 3);
        SX_REQUIRE(plan_ok.skipped.size() == 1 && plan_ok.skipped[0] == "run.bat");
        const auto plan_trav = lilith::PlanModArchive({"mod.dll", "../evil.dll"});
        SX_REQUIRE(!plan_trav.error.empty());
        SX_REQUIRE(plan_trav.unpack.empty());
        const auto plan_nested = lilith::PlanModArchive({"mod.dll", "pack/inner.zip"});
        SX_REQUIRE(!plan_nested.error.empty());
        const auto plan_nobin = lilith::PlanModArchive({"readme.txt", "notes.ini"});
        SX_REQUIRE(!plan_nobin.error.empty());

        const std::filesystem::path mods_tmp = std::filesystem::temp_directory_path() / "lilith-test-mods-2";
        std::error_code mec;
        std::filesystem::remove_all(mods_tmp, mec);
        std::filesystem::create_directories(mods_tmp / "sub", mec);
        {
            std::ofstream ofs(mods_tmp / "sample.bin", std::ios::binary);
            ofs << "abc";
        }
        bool hash_ok = false;
        SX_REQUIRE(lilith::ComputeFileSha256Hex(mods_tmp / "sample.bin", hash_ok) ==
                   "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        SX_REQUIRE(hash_ok);

        // Install a single .dll by copy.
        const auto dll_out = lilith::InstallModFile(mods_tmp / "sample.bin", mods_tmp / "mods");
        SX_REQUIRE(!dll_out.ok);  // .bin is refused
        std::filesystem::copy_file(mods_tmp / "sample.bin", std::filesystem::temp_directory_path() / "lilith-src-mod.dll",
                                   std::filesystem::copy_options::overwrite_existing, mec);
        const auto dll_ok = lilith::InstallModFile(std::filesystem::temp_directory_path() / "lilith-src-mod.dll", mods_tmp / "mods");
        SX_REQUIRE(dll_ok.ok);
        SX_REQUIRE(std::filesystem::exists(mods_tmp / "mods" / "lilith-src-mod.dll"));

        // Zip listing and archive install.
        const std::filesystem::path zpath = mods_tmp / "pack.zip";
        std::string zerr;
        const std::vector<lilith::ZipEntry> zentries = {
            {"plugin.asi", "asi-bytes"},
            {"readme.txt", "hello"},
            {"run.bat", "echo nope"},
        };
        SX_REQUIRE(lilith::WriteUncompressedZip(zpath, zentries, zerr));
        const auto zn = lilith::ListZipEntryNames(zpath, zerr);
        SX_REQUIRE(zerr.empty());
        SX_REQUIRE(zn.size() == 3);
        const auto zplan = lilith::PlanModArchive(zn);
        SX_REQUIRE(zplan.error.empty());
        SX_REQUIRE(zplan.unpack.size() == 2);
        const auto zinstall = lilith::InstallModFile(zpath, mods_tmp / "mods");
#if defined(_WIN32)
        SX_REQUIRE(zinstall.ok);
        SX_REQUIRE(std::filesystem::exists(mods_tmp / "mods" / "plugin.asi"));
        SX_REQUIRE(std::filesystem::exists(mods_tmp / "mods" / "readme.txt"));
        SX_REQUIRE(!std::filesystem::exists(mods_tmp / "mods" / "run.bat"));
#endif

        // Host detection.
        {
            std::ofstream(mods_tmp / "mods" / "dinput8.dll") << "loader";
            std::ofstream(mods_tmp / "mods" / "other.dll") << "x";
            std::ofstream(mods_tmp / "mods" / "off.asi.disabled") << "x";
        }
        const auto hosts = lilith::DetectModHosts(mods_tmp / "mods");
        SX_REQUIRE(hosts.asi_loader_present);
        SX_REQUIRE(hosts.asi_loader_name == "dinput8.dll");
#if defined(_WIN32)
        SX_REQUIRE(hosts.asi_mods.size() == 1 && hosts.asi_mods[0] == "plugin.asi");
#else
        SX_REQUIRE(hosts.asi_mods.empty());
#endif
        SX_REQUIRE(hosts.host_dlls.size() == 3);

        // Verified tool manifest + update states.
        const std::string abc_hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        {
            std::ofstream mf(mods_tmp / "tools.json");
            mf << "{\"tools\":[{\"id\":\"sample\",\"name\":\"Sample Tool\",\"url\":\"https://example.invalid/tool.dll\",\"sha256\":\""
               << abc_hash << "\"},{\"id\":\"bad\",\"url\":\"http://plain.invalid/x.dll\",\"sha256\":\"abc\"}]}";
        }
        std::string merr;
        const auto entries = lilith::LoadToolManifest(mods_tmp / "tools.json", merr);
        SX_REQUIRE(merr.empty());
        SX_REQUIRE(entries.size() == 1);
        SX_REQUIRE(entries[0].id == "sample");
        const auto up_to_date = lilith::CheckToolUpdate(entries[0], mods_tmp / "sample.bin", false);
        SX_REQUIRE(up_to_date.state == lilith::ToolUpdateState::kUpToDate);
        const auto due = lilith::CheckToolUpdate(entries[0], mods_tmp / "missing.bin", false);
        SX_REQUIRE(due.state == lilith::ToolUpdateState::kUpdateAvailable);
        const auto offline = lilith::CheckToolUpdate(entries[0], mods_tmp / "missing.bin", true);
        SX_REQUIRE(offline.state == lilith::ToolUpdateState::kOffline);
        lilith::ToolManifestEntry bad_entry = entries[0];
        bad_entry.url = "http://insecure.invalid/x.dll";
        const auto bad = lilith::CheckToolUpdate(bad_entry, mods_tmp / "sample.bin", false);
        SX_REQUIRE(bad.state == lilith::ToolUpdateState::kInvalidManifest);

        std::filesystem::remove_all(mods_tmp, mec);
    }

    // #3 Prepare progress parsing, cache breakdown, decoded-texture check.
    {
        lilith::PrepareProgress pp;
        SX_REQUIRE(!pp.FeedLine("random output line"));
        SX_REQUIRE(pp.FeedLine("containers   scanning for shaders"));
        SX_REQUIRE(pp.saw_scanning);
        SX_REQUIRE(pp.FeedLine("PROGRESS 12/48"));
        SX_REQUIRE(pp.saw_progress);
        SX_REQUIRE(pp.done == 12 && pp.total == 48);
        SX_REQUIRE(std::fabs(pp.Fraction() - 0.25) < 1e-9);
        SX_REQUIRE(pp.FeedLine("prepared     40/48 shaders (10 cached, 30 newly translated, 12 pipelines, 8 skipped)"));
        SX_REQUIRE(pp.saw_summary);
        SX_REQUIRE(pp.done == 40 && pp.total == 48);
        SX_REQUIRE(pp.cached == 10 && pp.translated == 30 && pp.pipelines == 12 && pp.skipped == 8);
        SX_REQUIRE(!pp.stalled);
        SX_REQUIRE(pp.FeedLine("stalled      no shader finished for 300 s, the graphics driver does not answer: 5 of 9 are kept"));
        SX_REQUIRE(pp.stalled);
        SX_REQUIRE(pp.FeedLine("timing       wall_ms=9000 scan_ms=10 dedup_ms=20 enqueue_ms=30 shader_worker_ms=7000 pipeline_worker_ms=1500 workers=8 mode=Full history_ms=40"));
        SX_REQUIRE(pp.wall_ms == 9000 && pp.shader_worker_ms == 7000 && pp.pipeline_worker_ms == 1500);
        SX_REQUIRE(pp.FeedLine("cache_dir    C:\\cache\\compat"));
        SX_REQUIRE(pp.saw_cache_dir && pp.cache_dir == "C:\\cache\\compat");
        pp.Reset();
        SX_REQUIRE(pp.total == 0 && !pp.saw_summary && pp.cache_dir.empty());

        lilith::PrepareProgress pp_zero;
        SX_REQUIRE(pp_zero.FeedLine("prepared     0/0 shaders (no shader containers found)"));
        SX_REQUIRE(pp_zero.saw_summary && pp_zero.total == 0 && pp_zero.pipelines == 0);

        SX_REQUIRE(lilith::IsDstorageCacheFileName("data.bin"));
        SX_REQUIRE(lilith::IsDstorageCacheFileName("index.bin"));
        SX_REQUIRE(lilith::IsDstorageCacheFileName("zlib-3.dat"));
        SX_REQUIRE(lilith::IsDstorageCacheFileName("zlib-0.idx"));
        SX_REQUIRE(!lilith::IsDstorageCacheFileName("other.bin"));
        SX_REQUIRE(!lilith::IsDstorageCacheFileName("zlib-.dat"));
        SX_REQUIRE(!lilith::IsDstorageCacheFileName("zlib-3.tmp"));

        const std::filesystem::path sh_tmp = std::filesystem::temp_directory_path() / "lilith-test-shaders-3";
        std::error_code sec;
        std::filesystem::remove_all(sh_tmp, sec);
        std::filesystem::create_directories(sh_tmp / "cache" / "pipelines", sec);
        std::filesystem::create_directories(sh_tmp / "cache" / "shaders", sec);
        std::filesystem::create_directories(sh_tmp / "cache" / "images", sec);
        std::filesystem::create_directories(sh_tmp / "cache" / "dstorage", sec);
        std::filesystem::create_directories(sh_tmp / "replace", sec);
        std::filesystem::create_directories(sh_tmp / "pkg", sec);
        {
            std::ofstream(sh_tmp / "cache" / "pipelines" / "p1.bin", std::ios::binary) << "12345";
            std::ofstream(sh_tmp / "cache" / "pipelines" / "p2.bin", std::ios::binary) << "123";
            std::ofstream(sh_tmp / "cache" / "shaders" / "s1.bin", std::ios::binary) << "abcdefg";
            std::ofstream(sh_tmp / "cache" / "images" / "i1.bin", std::ios::binary) << "xy";
            std::ofstream(sh_tmp / "replace" / "r.dll", std::ios::binary) << "abcd";
            std::ofstream(sh_tmp / "pkg" / "game.rpf", std::ios::binary) << "1234567890";
        }
        const auto brk = lilith::ScanShaderCacheBreakdown(sh_tmp / "cache", sh_tmp / "pkg", sh_tmp / "replace");
        SX_REQUIRE(brk.prepared_pipelines.files == 2 && brk.prepared_pipelines.bytes == 8);
        SX_REQUIRE(brk.translated_shaders.files == 1 && brk.translated_shaders.bytes == 7);
        SX_REQUIRE(brk.images.files == 1 && brk.images.bytes == 2);
        SX_REQUIRE(brk.dstorage.files == 0 && brk.dstorage.bytes == 0);
        SX_REQUIRE(brk.shader_replace_configured);
        SX_REQUIRE(brk.shader_replace.files == 1 && brk.shader_replace.bytes == 4);
        SX_REQUIRE(brk.package_present);
        SX_REQUIRE(brk.package_base.files == 1 && brk.package_base.bytes == 10);
        const auto brk_missing = lilith::ScanShaderCacheBreakdown(sh_tmp / "nope", {}, {});
        SX_REQUIRE(!brk_missing.package_present && !brk_missing.shader_replace_configured);
        SX_REQUIRE(brk_missing.prepared_pipelines.files == 0);
        const auto bounded = lilith::ScanDirectoryUsage(sh_tmp / "cache", 1);
        SX_REQUIRE(bounded.files == 1);

        const std::filesystem::path ds_dir = sh_tmp / "cache" / "dstorage";
        auto check = lilith::CheckDecodedTextureCache(ds_dir);
        SX_REQUIRE(check.state == lilith::DstorageState::kNone && check.files == 0);

        std::string good_header = "BW dstorage";
        good_header.append(5, '\0');
        good_header.push_back('I');
        good_header.append(31, 'D');
        {
            std::ofstream f(ds_dir / "data.bin", std::ios::binary);
            f << good_header << "record-bytes";
        }
        check = lilith::CheckDecodedTextureCache(ds_dir);
        SX_REQUIRE(check.state == lilith::DstorageState::kCompatible);
        SX_REQUIRE(check.files == 1 && check.compatible == 1 && check.incompatible == 0);
        SX_REQUIRE(check.bytes == good_header.size() + 12);

        {
            std::ofstream f(ds_dir / "zlib-0.dat", std::ios::binary);
            f << "LDSR-short";
        }
        {
            std::ofstream f(ds_dir / "index.bin", std::ios::binary);
            f << good_header.substr(0, 20);
        }
        {
            std::ofstream f(ds_dir / "notes.txt", std::ios::binary);
            f << "ignored";
        }
        check = lilith::CheckDecodedTextureCache(ds_dir);
        SX_REQUIRE(check.state == lilith::DstorageState::kMixed);
        SX_REQUIRE(check.files == 3 && check.compatible == 1 && check.incompatible == 2);
        SX_REQUIRE(check.problems.size() == 2);

        std::uint64_t freed = 0;
        std::string derr;
        SX_REQUIRE(lilith::ClearIncompatibleDstorage(ds_dir, freed, derr));
        SX_REQUIRE(derr.empty());
        SX_REQUIRE(freed > 0);
        SX_REQUIRE(std::filesystem::exists(ds_dir / "data.bin"));
        SX_REQUIRE(!std::filesystem::exists(ds_dir / "zlib-0.dat"));
        SX_REQUIRE(!std::filesystem::exists(ds_dir / "index.bin"));
        SX_REQUIRE(std::filesystem::exists(ds_dir / "notes.txt"));
        check = lilith::CheckDecodedTextureCache(ds_dir);
        SX_REQUIRE(check.state == lilith::DstorageState::kCompatible && check.files == 1);

        std::filesystem::remove(ds_dir / "data.bin", sec);
        std::filesystem::remove(ds_dir / "notes.txt", sec);
        {
            std::ofstream f(ds_dir / "data.bin", std::ios::binary);
            f << "not-a-store";
        }
        check = lilith::CheckDecodedTextureCache(ds_dir);
        SX_REQUIRE(check.state == lilith::DstorageState::kIncompatible);
        std::filesystem::remove_all(sh_tmp, sec);
    }

    // #5 Benchmark command, report parsing, progress, frames, history.
    {
        lilith::BenchProgress bp;
        SX_REQUIRE(!bp.FeedLine("random"));
        SX_REQUIRE(bp.FeedLine("[2/4] my preset round 2: warmup 5s, measure 30s, frame limit off"));
        SX_REQUIRE(bp.saw_line && bp.done == 2 && bp.total == 4);
        SX_REQUIRE(bp.label == "my preset" && bp.round == 2);
        SX_REQUIRE(!bp.FeedLine("[x/4] bad"));
        SX_REQUIRE(bp.done == 2);

        lilith::LauncherConfig bcfg;
        bcfg.runner_path = "C:\\tools\\bwcompat.exe";
        bcfg.package_dir = "C:\\game dir";
        bcfg.compat_upscaler = "dlss";
        bcfg.compat_frame_generator = "off";
        bcfg.compat_resolution = "1920x1080";
        bcfg.data_root = "C:\\data";
        lilith::BenchmarkOptions bo;
        bo.warmup_s = 3;
        bo.measure_s = 10;
        bo.rounds = 2;
        bo.keep_frame_limit = true;
        bo.stress = "traffic";
        bo.visual_quality_enabled = true;
        bo.visual_quality = 82.5;
        std::vector<std::string> specs = {"current", "profile + quality:BWCOMPAT_FRAME_CAP=60"};
        const auto bcmd = lilith::BuildBenchmarkCommand(bcfg, bo, "C:\\out", specs);
        auto has_arg_pair = [](const lilith::StageCommand& c, const std::string& a, const std::string& b) {
            for (std::size_t i = 0; i + 1 < c.args.size(); ++i) {
                if (c.args[i] == a && c.args[i + 1] == b) return true;
            }
            return false;
        };
        SX_REQUIRE(bcmd.executable == "C:\\tools\\bwcompat.exe");
        SX_REQUIRE(!bcmd.args.empty() && bcmd.args[0] == "benchmark");
        SX_REQUIRE(has_arg_pair(bcmd, "--warmup", "3"));
        SX_REQUIRE(has_arg_pair(bcmd, "--measure", "10"));
        SX_REQUIRE(has_arg_pair(bcmd, "--rounds", "2"));
        SX_REQUIRE(has_arg_pair(bcmd, "--out", "C:\\out"));
        SX_REQUIRE(has_arg_pair(bcmd, "--game", "C:\\game dir"));
        SX_REQUIRE(has_arg_pair(bcmd, "--stress", "traffic"));
        SX_REQUIRE(has_arg_pair(bcmd, "--visual-quality", "82.5"));
        SX_REQUIRE(has_arg_pair(bcmd, "--upscaler", "dlss"));
        SX_REQUIRE(has_arg_pair(bcmd, "--resolution", "1920x1080"));
        SX_REQUIRE(has_arg_pair(bcmd, "--variant", specs[1]));
        bool found_keep = false;
        for (const auto& a : bcmd.args) found_keep = found_keep || a == "--keep-frame-limit";
        SX_REQUIRE(found_keep);
        SX_REQUIRE(bcmd.command_line.find("\"C:\\game dir\"") != std::string::npos);

        const std::string sample_json = R"({
          "schema": "bwcompat.benchmark.v1",
          "provenance": {"runtime_version": "0.2.0", "runtime_commit": "abc1234", "exporter_version": "0.2.0",
            "gpu": "Test GPU", "driver": "1.2.3", "resolution": {"width": 1920, "height": 1080},
            "upscaler": "dlss", "frame_generation": "off", "stress": "none", "keep_frame_limit": false,
            "settings": [{"key": "frame_cap", "value": "60", "class": "interval"}]},
          "summary": {"visual_quality_measured": false,
            "best_effective_fps": {"run": "quality", "value": 61.5},
            "best_effective_low_1pct": {"run": "quality", "value": 48.2},
            "best_pacing_jitter_ms": {"run": "balanced", "value": 0.9},
            "best_pacing_run": "balanced"},
          "runs": [
            {"label": "balanced", "round": 1, "rank": 2, "score": 74.5, "valid": true, "invalid_reasons": [],
             "visual_quality": null,
             "metrics": {"avg_fps": 58.0, "low_1pct_fps": 44.0, "effective_fps": 58.0, "effective_low_1pct_fps": 44.0,
               "jitter_ms": 0.9, "p95_delta_ms": 6.5, "hitch_count": 4, "max_frame_ms": 42.0, "generated_frames": 0,
               "cpu_ms_avg": 3.2, "gpu_ms_avg": 12.4, "peak_vram_mb": 7800.5, "frames": 1740, "displayed_frames": 1740}},
            {"label": "quality", "round": 1, "rank": 1, "score": 88.1, "valid": true, "invalid_reasons": [],
             "visual_quality": 92.0,
             "metrics": {"avg_fps": 61.5, "low_1pct_fps": 48.2, "effective_fps": 61.5, "effective_low_1pct_fps": 48.2,
               "jitter_ms": 1.4, "p95_delta_ms": 9.1, "hitch_count": 2, "max_frame_ms": 71.0, "generated_frames": 0,
               "cpu_ms_avg": 3.1, "gpu_ms_avg": 13.0, "peak_vram_mb": 8100.0, "frames": 1845, "displayed_frames": 1845}},
            {"label": "capped", "round": 1, "rank": 3, "score": 0.0, "valid": false, "invalid_reasons": ["focus_lost_or_alt_tab"],
             "visual_quality": null,
             "metrics": {"avg_fps": 30.0, "low_1pct_fps": 20.0, "effective_fps": 30.0, "effective_low_1pct_fps": 20.0,
               "jitter_ms": 5.0, "p95_delta_ms": 20.0, "hitch_count": 12, "max_frame_ms": 250.0, "generated_frames": 0,
               "cpu_ms_avg": 4.0, "gpu_ms_avg": 20.0, "peak_vram_mb": 7000.0, "frames": 900, "displayed_frames": 900}}
          ]
        })";
        lilith::BenchmarkReport rep;
        SX_REQUIRE(lilith::ParseBenchmarkJson(sample_json, rep));
        SX_REQUIRE(rep.parsed);
        SX_REQUIRE(rep.schema == "bwcompat.benchmark.v1");
        SX_REQUIRE(rep.gpu == "Test GPU" && rep.runtime_commit == "abc1234");
        SX_REQUIRE(rep.resolution == "1920x1080");
        SX_REQUIRE(!rep.visual_quality_measured);
        SX_REQUIRE(rep.best_fps_run == "quality" && std::fabs(rep.best_fps - 61.5) < 1e-9);
        SX_REQUIRE(rep.best_pacing_run == "balanced");
        SX_REQUIRE(rep.runs.size() == 3);
        SX_REQUIRE(rep.runs[0].FileStem() == "balanced-r1");
        SX_REQUIRE(rep.runs[1].has_visual_quality && std::fabs(rep.runs[1].visual_quality - 92.0) < 1e-9);
        SX_REQUIRE(rep.runs[1].hitch_count == 2 && rep.runs[1].frames == 1845);
        SX_REQUIRE(std::fabs(rep.runs[1].peak_vram_mb - 8100.0) < 1e-9);
        SX_REQUIRE(!rep.runs[2].valid && rep.runs[2].invalid_reasons.size() == 1);
        SX_REQUIRE(!rep.runs[2].invalid_reasons[0].empty());
        lilith::BenchmarkReport badrep;
        SX_REQUIRE(!lilith::ParseBenchmarkJson("{\"schema\":\"other\"}", badrep));
        SX_REQUIRE(!badrep.error.empty());

        const std::filesystem::path bench_tmp = std::filesystem::temp_directory_path() / "lilith-test-bench-5";
        std::error_code bec;
        std::filesystem::remove_all(bench_tmp, bec);
        std::filesystem::create_directories(bench_tmp / "out", bec);
        {
            std::ofstream f(bench_tmp / "out" / "sample-r1.bench");
            f << "version=0.2.0\nframes=3\nintervals_us=16667,33334,8000\n";
        }
        const auto frames = lilith::ParseBenchFrameIntervalsMs(bench_tmp / "out" / "sample-r1.bench");
        SX_REQUIRE(frames.size() == 3);
        SX_REQUIRE(std::fabs(frames[0] - 16.667) < 0.01);
        SX_REQUIRE(std::fabs(frames[1] - 33.334) < 0.01);
        SX_REQUIRE(std::fabs(frames[2] - 8.0) < 1e-6);
        {
            std::ofstream f(bench_tmp / "out" / "benchmark.json");
            f << sample_json;
            std::ofstream c(bench_tmp / "out" / "benchmark.csv");
            c << "label,round\nbalanced,1\n";
        }
        std::filesystem::path saved_dir;
        std::string save_err;
        SX_REQUIRE(lilith::SaveBenchmarkHistory(bench_tmp, bench_tmp / "out", "20261230T000000Z", saved_dir, save_err));
        SX_REQUIRE(save_err.empty());
        SX_REQUIRE(std::filesystem::exists(saved_dir / "benchmark.json"));
        SX_REQUIRE(std::filesystem::exists(saved_dir / "benchmark.csv"));
        SX_REQUIRE(std::filesystem::exists(saved_dir / "sample-r1.bench"));
        const auto hist = lilith::ListBenchmarkHistory(bench_tmp);
        SX_REQUIRE(hist.size() == 1);
        SX_REQUIRE(hist[0].runs == 3 && hist[0].valid_runs == 2);
        SX_REQUIRE(std::fabs(hist[0].best_score - 88.1) < 1e-9);
        SX_REQUIRE(hist[0].gpu == "Test GPU");

        // Variant spec building with no saved profiles or presets yields the
        // current-config baseline only.
        const auto base_variants = lilith::BuildBenchmarkVariants(bcfg, {}, {}, bench_tmp);
        SX_REQUIRE(base_variants.size() == 1 && base_variants[0].label == "current");
        const auto preset_variants = lilith::BuildBenchmarkVariants(bcfg, {}, {"max-fps", "quality"}, bench_tmp);
        SX_REQUIRE(preset_variants.size() == 3);
        SX_REQUIRE(preset_variants[1].label == "max-fps");
        SX_REQUIRE(preset_variants[1].spec.rfind("max-fps", 0) == 0);
        SX_REQUIRE(preset_variants[2].label == "quality");

        std::filesystem::remove_all(bench_tmp, bec);
    }

    // #6 Check my PC self-test pure evaluation, JSON round-trip.
    {
        const unsigned long long gb = 1024ULL * 1024ULL * 1024ULL;
        lilith::MemoryRoomInputs mi;
        mi.total_ram_bytes = 32ULL * gb;
        mi.commit_available_bytes = 30ULL * gb;
        mi.commit_limit_bytes = 40ULL * gb;
        mi.pagefile_system_managed = true;
        mi.c_free_bytes = 200ULL * gb;
        auto rows = lilith::EvaluateMemorySelfTest(mi);
        SX_REQUIRE(rows.size() == 3);
        SX_REQUIRE(rows[0].id == "memory" && rows[0].status == lilith::SelfTestStatus::kPass);
        SX_REQUIRE(rows[1].id == "pagefile" && rows[1].status == lilith::SelfTestStatus::kPass);
        SX_REQUIRE(rows[2].id == "ram" && rows[2].status == lilith::SelfTestStatus::kPass);

        mi.total_ram_bytes = 16ULL * gb;
        mi.commit_available_bytes = 8ULL * gb;
        rows = lilith::EvaluateMemorySelfTest(mi);
        SX_REQUIRE(rows[0].status == lilith::SelfTestStatus::kWarn);  // system managed can grow
        SX_REQUIRE(rows[2].status == lilith::SelfTestStatus::kWarn);  // low RAM flag
        SX_REQUIRE(rows[2].value.find("20 GB or less") != std::string::npos);

        mi.pagefile_system_managed = false;
        mi.pagefile_max_mb = 8192;
        rows = lilith::EvaluateMemorySelfTest(mi);
        SX_REQUIRE(rows[0].status == lilith::SelfTestStatus::kWarn);
        SX_REQUIRE(rows[1].status == lilith::SelfTestStatus::kWarn);
        SX_REQUIRE(rows[1].value.find("8.0 GB") != std::string::npos);

        mi.pagefile_max_mb = 65536;
        rows = lilith::EvaluateMemorySelfTest(mi);
        SX_REQUIRE(rows[1].status == lilith::SelfTestStatus::kPass);

        // Short commit + nearly full disk is a distinct failure from a capped page file.
        mi.pagefile_system_managed = true;
        mi.c_free_bytes = 1ULL * gb;
        rows = lilith::EvaluateMemorySelfTest(mi);
        SX_REQUIRE(rows[0].status == lilith::SelfTestStatus::kFail);
        SX_REQUIRE(rows[0].detail.find("cannot grow") != std::string::npos);

        const auto feat_ok = lilith::EvaluateFeatureRow(true, true, true, true, true);
        SX_REQUIRE(feat_ok.status == lilith::SelfTestStatus::kPass);
        const auto feat_warn = lilith::EvaluateFeatureRow(true, true, true, false, true);
        SX_REQUIRE(feat_warn.status == lilith::SelfTestStatus::kWarn);
        SX_REQUIRE(feat_warn.detail.find("DXR 1.1") != std::string::npos);
        const auto feat_fail = lilith::EvaluateFeatureRow(false, false, false, false, false);
        SX_REQUIRE(feat_fail.status == lilith::SelfTestStatus::kFail);

        lilith::SelfTestReport rep;
        rep.completed = true;
        rep.timestamp = "20261230T000000Z";
        lilith::SelfTestRow r1;
        r1.id = "adapter";
        r1.title = "GPU adapter";
        r1.status = lilith::SelfTestStatus::kPass;
        r1.value = "Test GPU / NVIDIA / 8.0 GB VRAM / driver 1.2.3";
        r1.detail = "Primary adapter picked by dedicated video memory.";
        r1.setting = "Display";
        rep.rows.push_back(r1);
        lilith::SelfTestRow r2;
        r2.id = "rebar";
        r2.title = "Resizable BAR / GPU heap";
        r2.status = lilith::SelfTestStatus::kWarn;
        r2.value = "Unknown";
        r2.detail = "Enable in BIOS.";
        r2.setting = "Advanced";
        rep.rows.push_back(r2);
        SX_REQUIRE(rep.Count(lilith::SelfTestStatus::kPass) == 1);
        SX_REQUIRE(rep.Count(lilith::SelfTestStatus::kWarn) == 1);
        SX_REQUIRE(rep.Count(lilith::SelfTestStatus::kFail) == 0);
        const std::string json_text = rep.ToJson();
        SX_REQUIRE(json_text.find("lilith.selftest.v1") != std::string::npos);
        lilith::SelfTestReport parsed;
        std::string perr;
        SX_REQUIRE(lilith::ParseSelfTestJson(json_text, parsed, perr));
        SX_REQUIRE(perr.empty());
        SX_REQUIRE(parsed.completed && parsed.timestamp == "20261230T000000Z");
        SX_REQUIRE(parsed.rows.size() == 2);
        SX_REQUIRE(parsed.rows[0].id == "adapter" && parsed.rows[0].status == lilith::SelfTestStatus::kPass);
        SX_REQUIRE(parsed.rows[0].setting == "Display");
        SX_REQUIRE(parsed.rows[1].status == lilith::SelfTestStatus::kWarn);
        const std::string text = rep.ToText();
        SX_REQUIRE(text.find("[warn] Resizable BAR / GPU heap") != std::string::npos);
        SX_REQUIRE(text.find("1 pass, 1 warn, 0 fail") != std::string::npos);
        lilith::SelfTestReport bad;
        SX_REQUIRE(!lilith::ParseSelfTestJson("{\"schema\":\"other\"}", bad, perr));
        SX_REQUIRE(!perr.empty());
        SX_REQUIRE(lilith::ParseSelfTestStatus("fail") == lilith::SelfTestStatus::kFail);
        SX_REQUIRE(lilith::ParseSelfTestStatus("weird") == lilith::SelfTestStatus::kInfo);

        const std::filesystem::path st_path = std::filesystem::temp_directory_path() / "lilith-selftest-test" / "report.json";
        std::string werr;
        SX_REQUIRE(rep.SaveJson(st_path, werr));
        SX_REQUIRE(werr.empty());
        lilith::SelfTestReport loaded;
        SX_REQUIRE(lilith::ParseSelfTestJson(std::string(""), loaded, perr) == false);
        lilith::SelfTestReport loaded_file;
        SX_REQUIRE(lilith::ParseSelfTestJson(json_text, loaded_file, perr));
        std::error_code rec;
        std::filesystem::remove_all(st_path.parent_path(), rec);
    }

    std::cout << "[test_lilith_scaffold] PASSED (" << banner << ")\n";
    {
        // One launcher per profile: same path gives the same mutex name,
        // different paths differ, and Windows letter case does not matter.
        const std::string a = lilith::InstanceMutexName("C:\\Users\\Player\\AppData\\Lilith\\config.json");
        const std::string a_upper = lilith::InstanceMutexName("c:\\USERS\\player\\appdata\\lilith\\CONFIG.JSON");
        const std::string b = lilith::InstanceMutexName("D:\\Profiles\\other\\config.json");
        SX_REQUIRE(a.rfind("Local\\BlackwallLilith-", 0) == 0);
        SX_REQUIRE(a.size() == std::string("Local\\BlackwallLilith-").size() + 16);
        SX_REQUIRE(a == a_upper);
        SX_REQUIRE(a != b);
    }

    // #8 mod manifests, readme/preview, packs, load order, conflicts, updates, tidy.
    {
        TempDirGuard guard("mods8");
        const std::filesystem::path mods = guard.path / "mods";
        std::filesystem::create_directories(mods);

        // Folder mod with manifest, readme and BMP preview.
        const std::filesystem::path cool = mods / "CoolMod";
        WriteTextFile(cool / "lilith-mod.json",
                      R"({"name":"Cool Mod","version":"1.2.0","author":"Author A","description":"A test mod","source":"https://example.invalid/update.json","readme":"README.md","preview":"preview.bmp","conflicts":["Other Mod"]})");
        WriteTextFile(cool / "README.md", "# Cool Mod\nHello readme.\n");
        WriteTextFile(cool / "preview.bmp", "BM");
        WriteTextFile(cool / "plugin.dll", "fake");
        // File mod with a sidecar manifest.
        WriteTextFile(mods / "other.asi", "fake");
        WriteTextFile(mods / "other.asi.mod.json", R"({"name":"Other Mod","version":"0.9","author":"B"})");

        SX_REQUIRE(lilith::IsSafeModRelativePath("README.md"));
        SX_REQUIRE(lilith::IsSafeModRelativePath("docs/readme.txt"));
        SX_REQUIRE(!lilith::IsSafeModRelativePath("../escape.txt"));
        SX_REQUIRE(!lilith::IsSafeModRelativePath("a/../../b"));
        SX_REQUIRE(!lilith::IsSafeModRelativePath("/abs"));
        SX_REQUIRE(!lilith::IsSafeModRelativePath("C:drive"));
        SX_REQUIRE(!lilith::IsSafeModRelativePath(""));

        std::string merr;
        const lilith::ModManifest dm = lilith::LoadModManifest(cool, true, mods, merr);
        SX_REQUIRE(merr.empty());
        SX_REQUIRE(dm.has_manifest && dm.name == "Cool Mod" && dm.version == "1.2.0" && dm.author == "Author A");
        SX_REQUIRE(dm.description == "A test mod" && dm.source_url == "https://example.invalid/update.json");
        SX_REQUIRE(dm.conflicts.size() == 1 && dm.conflicts[0] == "Other Mod");
        const lilith::ModManifest fm = lilith::LoadModManifest(mods / "other.asi", false, mods, merr);
        SX_REQUIRE(fm.has_manifest && fm.name == "Other Mod" && fm.version == "0.9");
        // A mod without a manifest still gets a default display name.
        WriteTextFile(mods / "plain.dll", "fake");
        const lilith::ModManifest pm = lilith::LoadModManifest(mods / "plain.dll", false, mods, merr);
        SX_REQUIRE(!pm.has_manifest && pm.name == "plain");

        std::string readme;
        std::filesystem::path readme_path;
        SX_REQUIRE(lilith::LoadModReadme(dm, cool, true, mods, readme, readme_path));
        SX_REQUIRE(readme.find("Hello readme") != std::string::npos);
        SX_REQUIRE(readme_path.filename() == "README.md");
        // Traversal readme path is refused.
        const std::filesystem::path badroot = mods / "BadMod";
        WriteTextFile(badroot / "lilith-mod.json", R"({"name":"Bad","readme":"../other.asi"})");
        const lilith::ModManifest bm = lilith::LoadModManifest(badroot, true, mods, merr);
        readme.clear();
        readme_path.clear();
        SX_REQUIRE(!lilith::LoadModReadme(bm, badroot, true, mods, readme, readme_path));
        std::filesystem::path preview;
        SX_REQUIRE(lilith::ResolveModPreviewPath(dm, cool, true, mods, preview));
        SX_REQUIRE(preview.filename() == "preview.bmp");
        SX_REQUIRE(!lilith::ResolveModPreviewPath(pm, mods / "plain.dll", false, mods, preview));

        // Packs parse (duplicate id skipped) and apply with load-order sync.
        WriteTextFile(mods / "packs.json",
                      R"({"packs":[{"id":"starter","name":"Starter Pack","mods":["CoolMod","other.asi"]},{"id":"starter","name":"Dup","mods":[]},{"id":"missing","name":"Maybe","mods":["nope.dll"]}]})");
        std::string perr;
        const auto packs = lilith::LoadModPacks(mods / "packs.json", perr);
        SX_REQUIRE(perr.empty() && packs.size() == 2 && packs[0].id == "starter" && packs[0].mods.size() == 2);
        SX_REQUIRE(lilith::SyncLoadOrderWithMods(mods, perr));
        auto order = lilith::LoadLoadOrder(mods);
        SX_REQUIRE(order.size() == 3);
        WriteTextFile(mods / "load-order.txt", "plain.dll\nCoolMod\n");
        SX_REQUIRE(lilith::SyncLoadOrderWithMods(mods, perr));
        order = lilith::LoadLoadOrder(mods);
        SX_REQUIRE(order.size() == 3 && order[0] == "plain.dll" && order[1] == "CoolMod");
        std::vector<std::string> changed;
        SX_REQUIRE(lilith::ApplyModPack(packs[0], mods, false, changed, perr));
        SX_REQUIRE(changed.size() == 2 && perr.empty());
        order = lilith::LoadLoadOrder(mods);
        SX_REQUIRE(order.size() == 1 && order[0] == "plain.dll");
        SX_REQUIRE(std::filesystem::exists(mods / "CoolMod.disabled"));
        SX_REQUIRE(std::filesystem::exists(mods / "other.asi.disabled"));
        SX_REQUIRE(lilith::LoadOrderIndex(mods, "plain.dll") == 0);
        SX_REQUIRE(lilith::LoadOrderIndex(mods, "other.asi") == -1);
        SX_REQUIRE(lilith::ApplyModPack(packs[0], mods, true, changed, perr));
        SX_REQUIRE(changed.size() == 2 && perr.empty());
        SX_REQUIRE(lilith::LoadOrderIndex(mods, "CoolMod") >= 0);
        SX_REQUIRE(!lilith::ApplyModPack(packs[1], mods, true, changed, perr));
        SX_REQUIRE(perr.find("nope.dll") != std::string::npos);

        // Duplicate and declared conflicts across enabled mods.
        const auto conflicts0 = lilith::DetectModConflicts(mods);
        bool saw_declared = false;
        for (const auto& c : conflicts0) {
            if (c.reason == "declared conflict") saw_declared = true;
        }
        SX_REQUIRE(saw_declared);
        WriteTextFile(mods / "dupe.asi", "x");
        WriteTextFile(mods / "dupe.asi.mod.json", R"({"name":"Cool Mod","version":"1.0"})");
        bool saw_dupe = false;
        for (const auto& c : lilith::DetectModConflicts(mods)) {
            if (c.reason == "duplicate mod name") saw_dupe = true;
        }
        SX_REQUIRE(saw_dupe);

        // Version compare and update JSON parsing.
        SX_REQUIRE(lilith::CompareModVersions("1.2.0", "1.10.0") < 0);
        SX_REQUIRE(lilith::CompareModVersions("2.0", "1.9.9") > 0);
        SX_REQUIRE(lilith::CompareModVersions("1.0", "1.0.0") == 0);
        lilith::ModUpdateInfo info;
        std::string uerr;
        SX_REQUIRE(lilith::ParseModUpdateJson(
            R"({"version":"1.3.0","url":"https://example.invalid/cool.zip","sha256":"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","notes":"fixes"})",
            info, uerr));
        SX_REQUIRE(info.version == "1.3.0" && info.download_url == "https://example.invalid/cool.zip");
        SX_REQUIRE(info.sha256 == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        SX_REQUIRE(!lilith::ParseModUpdateJson(R"({"version":"1","url":"http://plain","sha256":"zz"})", info, uerr));
        SX_REQUIRE(info.version.empty());
        const lilith::ModUpdateCheck up_to_date = lilith::CheckModUpdate(dm, true, true);
        SX_REQUIRE(up_to_date.state == lilith::ModUpdateState::kSkippedOffline);
        const lilith::ModUpdateCheck optin_off = lilith::CheckModUpdate(dm, false, false);
        SX_REQUIRE(optin_off.state == lilith::ModUpdateState::kSkippedOffline);
        const lilith::ModUpdateCheck not_cfg = lilith::CheckModUpdate(pm, false, true);
        SX_REQUIRE(not_cfg.state == lilith::ModUpdateState::kNotConfigured);
        lilith::ModManifest badsrc = dm;
        badsrc.source_url = "http://insecure";
        SX_REQUIRE(lilith::CheckModUpdate(badsrc, false, true).state == lilith::ModUpdateState::kError);
        lilith::ModUpdateInfo badinfo = info;
        badinfo.download_url = "http://insecure/x.zip";
        SX_REQUIRE(!lilith::StageModUpdate(dm, cool, true, mods, badinfo, uerr));
        badinfo = info;
        badinfo.sha256 = "short";
        SX_REQUIRE(!lilith::StageModUpdate(dm, cool, true, mods, badinfo, uerr));

        // Tidy: plan orphaned/unused entries and move them to a backup, never delete.
        std::filesystem::create_directories(mods / "disabled");
        WriteTextFile(mods / "disabled" / "oldmod.dll", "oldbytes");
        WriteTextFile(mods / ".lilith_extract_tmp" / "tmp.dll", "t");
        std::filesystem::create_directories(mods / "EmptyFolder");
        WriteTextFile(mods / "JunkFolder" / "notes.log", "junk");
        WriteTextFile(mods / "orphan.asi.mod.json", R"({"name":"Orphan"})");
        const lilith::ModTidyPlan plan = lilith::PlanModTidy(mods);
        bool saw_old = false, saw_tmp = false, saw_empty = false, saw_junk = false, saw_orphan = false;
        for (const auto& it : plan.items) {
            const std::string fn = it.path.filename().string();
            if (fn == "oldmod.dll") saw_old = true;
            if (fn == ".lilith_extract_tmp") saw_tmp = true;
            if (fn == "EmptyFolder") saw_empty = true;
            if (fn == "JunkFolder") saw_junk = true;
            if (fn == "orphan.asi.mod.json") saw_orphan = true;
        }
        SX_REQUIRE(saw_old && saw_tmp && saw_empty && saw_junk && saw_orphan);
        SX_REQUIRE(plan.total_bytes > 0);
        // Real mods are never listed.
        for (const auto& it : plan.items) {
            SX_REQUIRE(it.path.filename() != "CoolMod" && it.path.filename() != "other.asi" && it.path.filename() != "plain.dll");
        }
        const std::filesystem::path backup_root = guard.path / "backup";
        std::filesystem::path moved_to;
        std::uint64_t moved_bytes = 0;
        SX_REQUIRE(lilith::MoveModTidy(plan, mods, backup_root, moved_to, moved_bytes, perr));
        SX_REQUIRE(perr.empty() && moved_bytes == plan.total_bytes);
        SX_REQUIRE(std::filesystem::exists(backup_root / "disabled" / "oldmod.dll"));
        SX_REQUIRE(std::filesystem::exists(backup_root / ".lilith_extract_tmp" / "tmp.dll"));
        SX_REQUIRE(!std::filesystem::exists(mods / ".lilith_extract_tmp"));
        SX_REQUIRE(!std::filesystem::exists(mods / "EmptyFolder"));
        SX_REQUIRE(std::filesystem::exists(mods / "CoolMod"));
    }

    // #7 shader-preparation controls: check status, state mapping, protocol lines.
    {
        lilith::PrepareProgress cp;
        SX_REQUIRE(lilith::DeriveShaderPrepState(cp) == lilith::ShaderPrepState::kUnknown);
        SX_REQUIRE(cp.FeedLine("check        ready=12 waiting=3 ahead=1"));
        SX_REQUIRE(cp.saw_check && cp.ready_count == 12 && cp.waiting_count == 3 && cp.ahead_count == 1);
        SX_REQUIRE(lilith::DeriveShaderPrepState(cp) == lilith::ShaderPrepState::kWaiting);
        SX_REQUIRE(cp.FeedLine("check   ready=15   waiting=0   ahead=2"));
        SX_REQUIRE(cp.ready_count == 15 && cp.waiting_count == 0 && cp.ahead_count == 2);
        SX_REQUIRE(lilith::DeriveShaderPrepState(cp) == lilith::ShaderPrepState::kReady);
        SX_REQUIRE(cp.FeedLine("control      threads cap=8"));
        SX_REQUIRE(cp.FeedLine("control      quiet on"));
        lilith::PrepareProgress bad;
        SX_REQUIRE(!bad.FeedLine("check        ready=3 waiting=x ahead=1"));
        SX_REQUIRE(!bad.saw_check && lilith::DeriveShaderPrepState(bad) == lilith::ShaderPrepState::kUnknown);
        lilith::PrepareProgress scanning;
        SX_REQUIRE(scanning.FeedLine("containers   scanning for shaders"));
        SX_REQUIRE(lilith::DeriveShaderPrepState(scanning) == lilith::ShaderPrepState::kWaiting);
        SX_REQUIRE(lilith::FormatShaderThreadsCommand(6) == "threads 6");
        SX_REQUIRE(lilith::FormatShaderThreadsCommand(0) == "threads 0");
        SX_REQUIRE(lilith::FormatShaderThreadsCommand(-4) == "threads 0");
        SX_REQUIRE(lilith::FormatShaderQuietCommand(true) == "quiet on");
        SX_REQUIRE(lilith::FormatShaderQuietCommand(false) == "quiet off");
        bool has_cap = false, has_quiet = false;
        for (const auto& f : lilith::GetConfigSchemaTable()) {
            if (std::strcmp(f.key, "shader_thread_cap") == 0) has_cap = true;
            if (std::strcmp(f.key, "shader_quiet_background") == 0) has_quiet = true;
        }
        SX_REQUIRE(has_cap && has_quiet);
    }

    // Issue #10: signed update manifests, channels, rollback and lock retries.
    {
        SX_REQUIRE(std::string(lilith::UpdateChannelName(lilith::UpdateChannel::kStable)) == "stable");
        SX_REQUIRE(std::string(lilith::UpdateChannelName(lilith::UpdateChannel::kNightly)) == "nightly");
        SX_REQUIRE(lilith::ParseUpdateChannelOrDefault("nightly") == lilith::UpdateChannel::kNightly);
        SX_REQUIRE(lilith::ParseUpdateChannelOrDefault("NIGHTLY") == lilith::UpdateChannel::kNightly);
        SX_REQUIRE(lilith::ParseUpdateChannelOrDefault("bogus") == lilith::UpdateChannel::kStable);

        SX_REQUIRE(lilith::IsSafeUpdateRelativePath("lilith-launcher.exe"));
        SX_REQUIRE(lilith::IsSafeUpdateRelativePath("plugins/sub/test.dll"));
        SX_REQUIRE(lilith::IsSafeUpdateRelativePath("plugins\\sub\\test.dll"));
        SX_REQUIRE(!lilith::IsSafeUpdateRelativePath(""));
        SX_REQUIRE(!lilith::IsSafeUpdateRelativePath("../evil.exe"));
        SX_REQUIRE(!lilith::IsSafeUpdateRelativePath("/abs/evil.exe"));
        SX_REQUIRE(!lilith::IsSafeUpdateRelativePath("C:/evil.exe"));
        SX_REQUIRE(!lilith::IsSafeUpdateRelativePath("a/../b"));

        const std::string good_manifest = R"({
            "schema": "lilith.update.v1",
            "channel": "stable",
            "version": "0.0.3",
            "published": "2026-12-31T00:00:00Z",
            "notes_url": "https://github.com/Blackwall-xs/blackwall-lilith/releases/tag/v0.0.3",
            "signature": "bbbf13674729e85ba9f01c86049a7eaf0db5d5d63fd47ded68afd1209e787eb38bed8d79c0d01111fc4128327a9d4f6144f84b0a15587d0bd08e55a7a0e57e0e",
            "files": [{
                "path": "lilith-launcher.exe",
                "url": "https://github.com/Blackwall-xs/blackwall-lilith/releases/download/v0.0.3/lilith-launcher.exe",
                "sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                "size": 1234
            }]
        })";
        lilith::UpdateManifest man;
        std::string err;
        SX_REQUIRE(lilith::ParseUpdateManifest(good_manifest, man, err));
        SX_REQUIRE(man.valid && man.version == "0.0.3" && man.channel == lilith::UpdateChannel::kStable);
        SX_REQUIRE(man.files.size() == 1 && man.files[0].size == 1234);
        const std::string expected_payload =
            "lilith.update.v1\nchannel:stable\nversion:0.0.3\n"
            "published:2026-12-31T00:00:00Z\n"
            "notes_url:https://github.com/Blackwall-xs/blackwall-lilith/releases/tag/v0.0.3\n"
            "file:lilith-launcher.exe|1234|aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa|https://github.com/Blackwall-xs/blackwall-lilith/releases/download/v0.0.3/lilith-launcher.exe\n";
        SX_REQUIRE(lilith::CanonicalUpdatePayload(man) == expected_payload);
        std::array<std::uint8_t, 32> test_pub{};
        SX_REQUIRE(lilith::ParseEd25519PublicKeyHex(
            "79b5562e8fe654f94078b112e8a98ba7901f853ae695bed7e0e3910bad049664", test_pub));
        SX_REQUIRE(lilith::VerifyUpdateManifestSignature(man, test_pub, err));
        lilith::UpdateManifest tampered = man;
        tampered.version = "0.0.4";
        SX_REQUIRE(!lilith::VerifyUpdateManifestSignature(tampered, test_pub, err));
        tampered = man;
        tampered.signature_hex.clear();
        SX_REQUIRE(!lilith::VerifyUpdateManifestSignature(tampered, test_pub, err));
        tampered = man;
        tampered.signature_hex[0] = tampered.signature_hex[0] == 'a' ? 'b' : 'a';
        SX_REQUIRE(!lilith::VerifyUpdateManifestSignature(tampered, test_pub, err));

        lilith::UpdateManifest bad;
        SX_REQUIRE(!lilith::ParseUpdateManifest(R"({"schema":"other","version":"1","files":[]})", bad, err));
        SX_REQUIRE(!lilith::ParseUpdateManifest(
            R"({"schema":"lilith.update.v1","version":"1","files":[{"path":"../x.dll","url":"https://e.invalid/x","sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}]})",
            bad, err));
        SX_REQUIRE(!lilith::ParseUpdateManifest(
            R"({"schema":"lilith.update.v1","version":"1","files":[{"path":"x.dll","url":"http://e.invalid/x","sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}]})",
            bad, err));

        const std::string releases_json = R"([
            {"tag_name":"v0.0.6-nightly.2","prerelease":true,"draft":false,"html_url":"https://example.invalid/nightly",
             "assets":[{"name":"update-manifest.json","browser_download_url":"https://example.invalid/n-man.json"},
                       {"name":"update-manifest.sig","browser_download_url":"https://example.invalid/n-man.sig"}]},
            {"tag_name":"v0.0.5","prerelease":false,"draft":false,"html_url":"https://example.invalid/stable",
             "assets":[{"name":"update-manifest.json","browser_download_url":"https://example.invalid/s-man.json"},
                       {"name":"update-manifest.sig","browser_download_url":"https://example.invalid/s-man.sig"}]},
            {"tag_name":"v0.0.9-draft","prerelease":false,"draft":true,"html_url":"https://example.invalid/draft","assets":[]}
        ])";
        auto stable_rel = lilith::SelectReleaseForChannel(releases_json, "0.0.4", lilith::UpdateChannel::kStable);
        SX_REQUIRE(stable_rel.ok && stable_rel.update_available);
        SX_REQUIRE(stable_rel.latest_version == "v0.0.5");
        SX_REQUIRE(stable_rel.manifest_asset_url == "https://example.invalid/s-man.json");
        SX_REQUIRE(stable_rel.signature_asset_url == "https://example.invalid/s-man.sig");
        auto nightly_rel = lilith::SelectReleaseForChannel(releases_json, "0.0.4", lilith::UpdateChannel::kNightly);
        SX_REQUIRE(nightly_rel.ok && nightly_rel.update_available);
        SX_REQUIRE(nightly_rel.latest_version == "v0.0.6-nightly.2");
        auto uptodate = lilith::SelectReleaseForChannel(releases_json, "0.0.5", lilith::UpdateChannel::kStable);
        SX_REQUIRE(uptodate.ok && !uptodate.update_available);
        auto bad_rel = lilith::SelectReleaseForChannel("not json", "0.0.1", lilith::UpdateChannel::kStable);
        SX_REQUIRE(!bad_rel.ok);

        // Staged update apply + rollback.
        TempDirGuard upd("lilith_update");
        const std::filesystem::path stage = upd.path / "stage";
        const std::filesystem::path install = upd.path / "install";
        const std::filesystem::path backups = upd.path / "backups";
        std::filesystem::create_directories(stage / "plugins");
        std::filesystem::create_directories(install);
        const std::string old_exe = "old-launcher-binary";
        const std::string new_exe = "new-launcher-binary";
        const std::string new_dll = "new-plugin-binary";
        {
            std::ofstream(install / "lilith-launcher.exe", std::ios::binary) << old_exe;
            std::ofstream(stage / "lilith-launcher.exe", std::ios::binary) << new_exe;
            std::ofstream(stage / "plugins" / "new.dll", std::ios::binary) << new_dll;
        }
        lilith::UpdateManifest apply_man;
        apply_man.valid = true;
        apply_man.schema = "lilith.update.v1";
        apply_man.version = "0.0.3";
        apply_man.published = "2026-12-31T00:00:00Z";
        lilith::UpdateFileEntry fe;
        fe.path = "lilith-launcher.exe";
        fe.url = "https://example.invalid/launcher.exe";
        fe.size = new_exe.size();
        fe.sha256 = lilith::ComputeSha256Hex(reinterpret_cast<const std::uint8_t*>(new_exe.data()), new_exe.size());
        apply_man.files.push_back(fe);
        lilith::UpdateFileEntry fe2;
        fe2.path = "plugins/new.dll";
        fe2.url = "https://example.invalid/new.dll";
        fe2.size = new_dll.size();
        fe2.sha256 = lilith::ComputeSha256Hex(reinterpret_cast<const std::uint8_t*>(new_dll.data()), new_dll.size());
        apply_man.files.push_back(fe2);
        SX_REQUIRE(lilith::VerifyUpdateFilesInStage(apply_man, stage, err));
        lilith::UpdateApplyResult ar;
        SX_REQUIRE(lilith::ApplyUpdateFromStage(apply_man, "0.0.2", stage, install, backups, 1, 5, ar));
        SX_REQUIRE(ar.ok && !ar.rolled_back && ar.attempts_used >= 1);
        auto read_file = [](const std::filesystem::path& p) {
            std::ifstream in(p, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        SX_REQUIRE(read_file(install / "lilith-launcher.exe") == new_exe);
        SX_REQUIRE(read_file(install / "plugins" / "new.dll") == new_dll);
        SX_REQUIRE(read_file(ar.backup_dir / "files" / "lilith-launcher.exe") == old_exe);
        SX_REQUIRE(std::filesystem::is_regular_file(ar.backup_dir / "backup.json"));
        SX_REQUIRE(lilith::LatestUpdateBackup(backups) == ar.backup_dir);
        SX_REQUIRE(lilith::RollbackUpdate(ar.backup_dir, install, 1, 5, err));
        SX_REQUIRE(read_file(install / "lilith-launcher.exe") == old_exe);
        SX_REQUIRE(!std::filesystem::exists(install / "plugins" / "new.dll"));
        SX_REQUIRE(!lilith::RollbackUpdate(upd.path / "missing", install, 1, 5, err));

        bool has_uchan = false;
        for (const auto& f : lilith::GetConfigSchemaTable()) {
            if (std::string(f.key) == "update_channel") has_uchan = true;
        }
        SX_REQUIRE(has_uchan);
        lilith::LauncherConfig ucfg;
        ucfg.update_channel = "nightly";
        SX_REQUIRE(lilith::SerializeConfig(ucfg).find("\"update_channel\": \"nightly\"") != std::string::npos);

        // Tampered staged file fails verification.
        {
            std::ofstream(stage / "lilith-launcher.exe", std::ios::binary) << "tampered";
        }
        SX_REQUIRE(!lilith::VerifyUpdateFilesInStage(apply_man, stage, err));

#if defined(_WIN32)
        // Locked target: retries, fails cleanly, leaves old file intact and rolls back.
        {
            std::ofstream(stage / "lilith-launcher.exe", std::ios::binary) << new_exe;
            const std::filesystem::path target = install / "lilith-launcher.exe";
            HANDLE h = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            SX_REQUIRE(h != INVALID_HANDLE_VALUE);
            lilith::UpdateApplyResult locked_res;
            const bool ok = lilith::ApplyUpdateFromStage(apply_man, "0.0.2", stage, install, backups, 1, 10, locked_res);
            SX_REQUIRE(!ok);
            SX_REQUIRE(locked_res.rolled_back);
            SX_REQUIRE(locked_res.lock_reason.find("file locked") != std::string::npos);
            SX_REQUIRE(locked_res.error.find("restored previous version") != std::string::npos);
            CloseHandle(h);
            SX_REQUIRE(read_file(target) == old_exe);

            // Retry succeeds once the handle is released before attempts run out.
            h = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            SX_REQUIRE(h != INVALID_HANDLE_VALUE);
            std::thread release_thread([h]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(60));
                CloseHandle(h);
            });
            lilith::UpdateApplyResult retry_res;
            const bool ok2 = lilith::ApplyUpdateFromStage(apply_man, "0.0.2", stage, install, backups, 12, 25, retry_res);
            release_thread.join();
            SX_REQUIRE(ok2);
            SX_REQUIRE(retry_res.attempts_used >= 2);
            SX_REQUIRE(read_file(target) == new_exe);
        }
#endif
    }

    // AMD FidelityFX runtime discovery next to runner/package/launcher.
    {
        TempDirGuard fsr_guard("fsr_detect");
        lilith::LauncherConfig fcfg;
        fcfg.engine = "compatibility";
        fcfg.runner_path = (fsr_guard.path / "runner" / "bwcompat.exe").string();
        fcfg.package_dir = (fsr_guard.path / "game").string();
        std::filesystem::create_directories(fsr_guard.path / "game");
        WriteTextFile(fsr_guard.path / "runner" / "fsr" / "amd_fidelityfx_loader_dx12.dll", "x");
        const std::filesystem::path runner_fsr = fsr_guard.path / "runner" / "fsr";
        SX_REQUIRE(std::filesystem::path(lilith::FindFsrRuntimeDir(fcfg)) == runner_fsr);
        auto env_for_cfg = [&](const lilith::LauncherConfig& c) {
            const auto env_res = lilith::BuildChildEnvironment(c, {});
            for (const auto& kv : env_res.env) {
                if (kv.first == "BWCOMPAT_FSR_PATH") return kv.second;
            }
            return std::string();
        };
        SX_REQUIRE(env_for_cfg(fcfg) == runner_fsr.string());
        std::filesystem::remove_all(runner_fsr);
        WriteTextFile(fsr_guard.path / "game" / "fsr" / "amd_fidelityfx_loader_dx12.dll", "x");
        SX_REQUIRE(std::filesystem::path(lilith::FindFsrRuntimeDir(fcfg)) == fsr_guard.path / "game" / "fsr");
        // An explicit path still wins over discovery.
        fcfg.compat_fsr_path = "C:\\Custom\\fsr";
        SX_REQUIRE(env_for_cfg(fcfg) == "C:\\Custom\\fsr");
    }

    // Market sources: user URLs are https-only, split on lines/spaces and de-duplicated.
    {
        std::string err;
        const std::string text =
            "https://example.com/mods/index.json\n"
            "http://insecure.example.com/index.json\n"
            "https://example.com/mods/index.json\n"
            "not a url\n"
            "https://github.com/someone/some-mod\n";
        const auto srcs = lilith::ParseUserSources(text, err);
        SX_REQUIRE(srcs.size() == 2);
        SX_REQUIRE(srcs[0].url == "https://example.com/mods/index.json");
        SX_REQUIRE(srcs[1].url == "https://github.com/someone/some-mod");
        SX_REQUIRE(!srcs[0].id.empty());
        SX_REQUIRE(!srcs[0].builtin);
        SX_REQUIRE(!err.empty());
        SX_REQUIRE(lilith::JoinUserSources(srcs).find("https://example.com/mods/index.json") != std::string::npos);
        const auto builtins = lilith::BuiltinMarketSources();
        SX_REQUIRE(builtins.size() == 2);
        SX_REQUIRE(builtins[0].builtin && builtins[1].builtin);
        SX_REQUIRE(lilith::JoinUserSources(builtins).empty());

        std::string no_err;
        SX_REQUIRE(lilith::ParseUserSources("", no_err).empty());
        SX_REQUIRE(lilith::ParseUserSources("https://example.com/ok", no_err).size() == 1);
        SX_REQUIRE(no_err.empty());
    }

    // Custom JSON mod index parser: schema check, https-only entries and sha256 rule.
    {
        const std::string sha(64, 'a');
        const std::string json =
            "{\"schema\":\"lilith.mod-index/1\",\"name\":\"My Index\",\"mods\":["
            "{\"id\":\"good-mod\",\"name\":\"Good Mod\",\"version\":\"v1.2.0\",\"author\":\"me\","
            "\"summary\":\"does things\",\"page_url\":\"https://example.com/good\","
            "\"download_url\":\"https://example.com/good.zip\",\"sha256\":\"" + sha + "\",\"file_name\":\"good.zip\"},"
            "{\"id\":\"manual-mod\",\"name\":\"Manual Mod\",\"version\":\"2.0\",\"page_url\":\"https://example.com/manual\"},"
            "{\"id\":\"bad-dl\",\"name\":\"Bad Download\",\"download_url\":\"http://example.com/bad.zip\",\"sha256\":\"" + sha + "\"},"
            "{\"id\":\"no-sha\",\"name\":\"No Sha\",\"download_url\":\"https://example.com/n.zip\"}"
            "]}";
        lilith::MarketSource src;
        src.id = "custom";
        src.name = "example.com";
        src.url = "https://example.com/mods/index.json";
        std::vector<lilith::MarketMod> mods;
        std::string err;
        SX_REQUIRE(lilith::ParseMarketIndex(json, src, mods, err));
        SX_REQUIRE(mods.size() == 2);
        SX_REQUIRE(mods[0].id == "good-mod");
        SX_REQUIRE(mods[0].name == "Good Mod");
        SX_REQUIRE(mods[0].version == "1.2.0");
        SX_REQUIRE(mods[0].sha256 == sha);
        SX_REQUIRE(mods[0].source_name == "My Index");
        SX_REQUIRE(mods[0].source_id == "custom");
        SX_REQUIRE(!mods[0].needs_browser);
        SX_REQUIRE(mods[1].id == "manual-mod");
        SX_REQUIRE(mods[1].needs_browser);
        SX_REQUIRE(!lilith::ParseMarketIndex("{\"schema\":\"other/9\",\"mods\":[]}", src, mods, err));
        SX_REQUIRE(!lilith::ParseMarketIndex("not json", src, mods, err));
    }

    // gta6-mods.fr listing card parser.
    {
        const char* html = R"HTML(
<a href="https://gta6-mods.fr/en/glasses-mode-switch/"><div class="elementor-element mod-title elementor-widget"><h3 class="elementor-heading-title">Glasses Mode Switch</h3></div><div class="elementor-element mod-version elementor-widget"><div class="elementor-heading-title elementor-size-default">1.0</div></div></a><span class="user-profile-link"><a class="user-profile-link" href="https://gta6-mods.fr/en/profile/discoink/">discoink</a></span>
<div class="jet-listing-grid__item jet-listing-dynamic-post-21140"><a href="https://gta6-mods.fr/en/profile/someone/">someone</a><a href="https://gta6-mods.fr/en/another-mod/"><div class="mod-title"><h3>Another &amp; Mod</h3></div><div class="mod-version"><div class="elementor-heading-title">v2.5</div></div></a></div>
)HTML";
        lilith::MarketSource src;
        src.id = "gta6-mods-fr";
        src.name = "gta6-mods.fr";
        const auto mods = lilith::ParseGta6ModsFrListing(html, src, 1);
        // The first card has no jet-listing-grid__item id, so only the second card parses.
        SX_REQUIRE(mods.size() == 1);
        SX_REQUIRE(mods[0].id == "21140");
        SX_REQUIRE(mods[0].name == "Another & Mod");
        SX_REQUIRE(mods[0].version == "2.5");
        SX_REQUIRE(mods[0].page_url == "https://gta6-mods.fr/en/another-mod/");
        SX_REQUIRE(mods[0].source_id == "gta6-mods-fr");
        SX_REQUIRE(mods[0].needs_browser);

        const char* card = R"HTML(<div class="jet-listing-grid__item jet-listing-dynamic-post-21139"><a href="https://gta6-mods.fr/en/glasses-mode-switch/"><div class="mod-title elementor-widget"><h3 class="elementor-heading-title">Glasses Mode Switch</h3></div><div class="mod-version elementor-widget"><div class="elementor-heading-title elementor-size-default">1.0</div></div></a><span class="user-profile-link"><a class="user-profile-link" href="https://gta6-mods.fr/en/profile/discoink/">discoink</a></span></div>)HTML";
        const auto mods2 = lilith::ParseGta6ModsFrListing(card, src, 1);
        SX_REQUIRE(mods2.size() == 1);
        SX_REQUIRE(mods2[0].id == "21139");
        SX_REQUIRE(mods2[0].name == "Glasses Mode Switch");
        SX_REQUIRE(mods2[0].version == "1.0");
        SX_REQUIRE(mods2[0].author == "discoink");
    }

    // gta6-mods.fr mod metadata JSON.
    {
        const std::string json =
            "{\"id\":21139,\"title\":\"Glasses Mode Switch\",\"version\":\"1.0\",\"author\":\"discoink\","
            "\"url\":\"https://gta6-mods.fr/en/glasses-mode-switch/\",\"file_name\":\"glasses-mode-switch.zip\",\"file_size\":1234}";
        lilith::MarketMod m;
        m.id = "21139";
        std::string err;
        SX_REQUIRE(lilith::ParseGta6ModsFrModJson(json, m, err));
        SX_REQUIRE(m.name == "Glasses Mode Switch");
        SX_REQUIRE(m.version == "1.0");
        SX_REQUIRE(m.author == "discoink");
        SX_REQUIRE(m.file_name == "glasses-mode-switch.zip");
        SX_REQUIRE(m.size_bytes == 1234);
        SX_REQUIRE(m.needs_browser);
        SX_REQUIRE(!lilith::ParseGta6ModsFrModJson("oops", m, err));
    }

    // gta6modding.net listing card parser.
    {
        const char* html = R"HTML(
<h3 class="g6m-mods-carte__titre"><a href="/en/mods/tuning-force-apresentacao" class="g6m-mods-carte__lien">Tuning Force</a></h3>
<p class="g6m-mods-carte__auteur"> by <strong><span class="g6m-role-username username--style10">GusM</span></strong></p>
<p class="g6m-mods-carte__resume">Tuning mod for car lovers</p>
<ul class="g6m-mods-carte__pied"><li class="g6m-mods-carte__version">v0.6 -Beta</li></ul>
<button type="button" data-g6m-agir="like" data-g6m-mod="2297" data-g6m-slug="tuning-force-apresentacao">Like</button>
)HTML";
        lilith::MarketSource src;
        src.id = "gta6modding";
        src.name = "gta6modding.net";
        const auto mods = lilith::ParseGta6ModdingListing(html, src, 1);
        SX_REQUIRE(mods.size() == 1);
        SX_REQUIRE(mods[0].id == "2297");
        SX_REQUIRE(mods[0].name == "Tuning Force");
        SX_REQUIRE(mods[0].author == "GusM");
        SX_REQUIRE(mods[0].summary == "Tuning mod for car lovers");
        SX_REQUIRE(mods[0].version == "0.6 -Beta");
        SX_REQUIRE(mods[0].page_url == "https://gta6modding.net/en/mods/tuning-force-apresentacao");
        SX_REQUIRE(mods[0].needs_browser);
    }

    // gta6modding.net mod page: version, SHA-256 checksum, file name and login wall.
    {
        const std::string sha(64, 'b');
        const std::string html =
            "<ul><li><p>Version 0.8.0.</p></li><li><p>SHA-256 checksum: " + sha + "</p></li></ul>"
            "<p class=\"font-semibold truncate\">native-controls-0.8.0.zip</p>"
            "<a href=\"/forum/login?redirect=/en/mods/x/download\">Log in to download</a>";
        lilith::MarketMod m;
        m.page_url = lilith::kNativeControlsPage;
        std::string err;
        SX_REQUIRE(lilith::ParseGta6ModdingModPage(html, m, err));
        SX_REQUIRE(m.version == "0.8.0");
        SX_REQUIRE(m.sha256 == sha);
        SX_REQUIRE(m.file_name == "native-controls-0.8.0.zip");
        SX_REQUIRE(m.needs_browser);
        lilith::MarketMod empty;
        SX_REQUIRE(!lilith::ParseGta6ModdingModPage("<p>nothing here</p>", empty, err));
    }

    // GitHub latest release parser + Windows zip asset pick + repo URL parsing.
    {
        const std::string sha(64, 'c');
        const std::string json =
            "{\"tag_name\":\"v0.6.3\",\"assets\":["
            "{\"name\":\"truekeys-0.6.3-linux.tar.gz\",\"browser_download_url\":\"https://example.com/a.tar.gz\",\"size\":10},"
            "{\"name\":\"truekeys-0.6.3-windows.zip\",\"browser_download_url\":\"https://example.com/truekeys-0.6.3-windows.zip\",\"size\":99,\"digest\":\"sha256:" + sha + "\"}"
            "]}";
        lilith::GitHubRelease rel;
        std::string err;
        SX_REQUIRE(lilith::ParseGitHubLatestRelease(json, rel, err));
        SX_REQUIRE(rel.version == "0.6.3");
        SX_REQUIRE(rel.assets.size() == 2);
        const lilith::GitHubAsset* a = lilith::PickWindowsZipAsset(rel);
        SX_REQUIRE(a != nullptr);
        SX_REQUIRE(a->name == "truekeys-0.6.3-windows.zip");
        SX_REQUIRE(a->sha256 == sha);
        SX_REQUIRE(a->size == 99);
        SX_REQUIRE(lilith::ParseGitHubRepoFromUrl("https://github.com/FiveNine/truekeys") == "FiveNine/truekeys");
        SX_REQUIRE(lilith::ParseGitHubRepoFromUrl("https://github.com/FiveNine/truekeys/releases") == "FiveNine/truekeys");
        SX_REQUIRE(lilith::ParseGitHubRepoFromUrl("https://github.com/FiveNine/truekeys.git") == "FiveNine/truekeys");
        SX_REQUIRE(lilith::ParseGitHubRepoFromUrl("https://example.com/x").empty());
    }

    // Recommended compatibility mods and name mapping.
    {
        const auto recs = lilith::RecommendedCompatibilityMods();
        SX_REQUIRE(recs.size() == 2);
        SX_REQUIRE(recs[0].id == "truekeys");
        SX_REQUIRE(recs[1].id == "native-controls");
        const lilith::RecommendedMod* tk = lilith::FindRecommendedMod("TrueKeys");
        SX_REQUIRE(tk != nullptr && tk->name == "TrueKeys");
        SX_REQUIRE(lilith::FindRecommendedMod("native-controls") != nullptr);
        SX_REQUIRE(lilith::FindRecommendedMod("nope") == nullptr);
        SX_REQUIRE(lilith::RecommendedIdForModName("truekeys.dll") == "truekeys");
        SX_REQUIRE(lilith::RecommendedIdForModName("truekeys-0.6.3-windows.zip") == "truekeys");
        SX_REQUIRE(lilith::RecommendedIdForModName("NativeControls.dll") == "native-controls");
        SX_REQUIRE(lilith::RecommendedIdForModName("native-controls-0.8.0.zip") == "native-controls");
        SX_REQUIRE(lilith::RecommendedIdForModName("other-mod.dll").empty());
    }

    // Market state round-trip, installed detection and the one-at-a-time rule.
    {
        TempDirGuard mg("market");
        const std::filesystem::path mods_dir = mg.path / "mods";
        std::filesystem::create_directories(mods_dir);
        SX_REQUIRE(lilith::LoadMarketState(mods_dir).empty());

        lilith::MarketState state;
        lilith::MarketInstalledRecord rec;
        rec.version = "0.6.3";
        rec.sha256 = std::string(64, 'd');
        rec.name = "TrueKeys";
        rec.source = "GitHub releases";
        rec.page_url = "https://github.com/FiveNine/truekeys";
        rec.files = {"truekeys.dll"};
        state["rec:truekeys"] = rec;
        std::string err;
        SX_REQUIRE(lilith::SaveMarketState(mods_dir, state, err));
        const auto loaded = lilith::LoadMarketState(mods_dir);
        SX_REQUIRE(loaded.size() == 1);
        SX_REQUIRE(loaded.count("rec:truekeys") == 1);
        SX_REQUIRE(loaded.at("rec:truekeys").version == "0.6.3");
        SX_REQUIRE(loaded.at("rec:truekeys").files.size() == 1);
        SX_REQUIRE(loaded.at("rec:truekeys").files[0] == "truekeys.dll");

        bool enabled = false;
        SX_REQUIRE(!lilith::IsMarketRecordInstalled(mods_dir, rec, &enabled));
        SX_REQUIRE(!enabled);
        WriteTextFile(mods_dir / "truekeys.dll", "x");
        SX_REQUIRE(lilith::IsMarketRecordInstalled(mods_dir, rec, &enabled));
        SX_REQUIRE(enabled);
        std::filesystem::remove(mods_dir / "truekeys.dll");
        WriteTextFile(mods_dir / "truekeys.dll.disabled", "x");
        SX_REQUIRE(lilith::IsMarketRecordInstalled(mods_dir, rec, &enabled));
        SX_REQUIRE(!enabled);

        // One-at-a-time: enabling one recommended mod disables the other.
        WriteTextFile(mods_dir / "truekeys.dll", "x");
        WriteTextFile(mods_dir / "NativeControls.dll", "x");
        std::vector<std::string> changed;
        SX_REQUIRE(lilith::EnableRecommendedMod(mods_dir, "truekeys", true, changed, err));
        SX_REQUIRE(std::filesystem::exists(mods_dir / "truekeys.dll"));
        SX_REQUIRE(std::filesystem::exists(mods_dir / "NativeControls.dll.disabled"));
        SX_REQUIRE(!std::filesystem::exists(mods_dir / "NativeControls.dll"));
        SX_REQUIRE(changed.size() == 1);
        SX_REQUIRE(changed[0] == "NativeControls.dll");

        SX_REQUIRE(lilith::EnableRecommendedMod(mods_dir, "native-controls", true, changed, err));
        SX_REQUIRE(std::filesystem::exists(mods_dir / "NativeControls.dll"));
        SX_REQUIRE(std::filesystem::exists(mods_dir / "truekeys.dll.disabled"));
        SX_REQUIRE(changed.size() == 2);

        SX_REQUIRE(lilith::EnableRecommendedMod(mods_dir, "native-controls", false, changed, err));
        SX_REQUIRE(std::filesystem::exists(mods_dir / "NativeControls.dll.disabled"));

        // Unknown recommended id fails with a clear error.
        TempDirGuard mg2("market2");
        std::filesystem::create_directories(mg2.path / "mods");
        WriteTextFile(mg2.path / "mods" / "truekeys.dll", "x");
        SX_REQUIRE(!lilith::EnableRecommendedMod(mg2.path / "mods", "native-controls", true, changed, err));
        SX_REQUIRE(err.find("Not installed") != std::string::npos);
    }

    // Downloads folder lookup matches the exact file name or a similar prefix.
    {
        TempDirGuard dl("downloads");
        const auto dirs = std::vector<std::filesystem::path>{dl.path};
        SX_REQUIRE(lilith::FindDownloadedModFile("native-controls-0.8.0.zip", dirs).empty());
        WriteTextFile(dl.path / "native-controls-0.7.0.zip", "old");
        WriteTextFile(dl.path / "unrelated.txt", "x");
        const auto loose = lilith::FindDownloadedModFile("native-controls-0.8.0.zip", dirs);
        SX_REQUIRE(loose.filename() == "native-controls-0.7.0.zip");
        WriteTextFile(dl.path / "native-controls-0.8.0.zip", "new");
        const auto exact = lilith::FindDownloadedModFile("native-controls-0.8.0.zip", dirs);
        SX_REQUIRE(exact.filename() == "native-controls-0.8.0.zip");
    }

    return 0;
}
