// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Launcher side of the compatibility runtime's `benchmark` command:
// command/variant building, benchmark.json parsing, progress parsing,
// frame-interval records and run history.

#pragma once

#include "lilith_config.hpp"
#include "lilith_env.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lilith {

struct BenchmarkOptions {
    int warmup_s = 5;
    int measure_s = 30;
    int rounds = 1;
    std::string stress = "none";  // none, traffic, crowd, both
    bool keep_frame_limit = false;
    bool visual_quality_enabled = false;
    double visual_quality = 0.0;
    std::vector<std::string> variant_specs;  // "label:KEY=VALUE,KEY=VALUE"
};

struct BenchVariant {
    std::string label;
    std::string spec;
};

// Builds `--variant` specs for the selected saved profiles and compatibility
// presets by diffing each combination's child environment against the base
// config environment. The unmodified current config is always first.
std::vector<BenchVariant> BuildBenchmarkVariants(
    const LauncherConfig& base_cfg,
    const std::vector<std::string>& profile_names,
    const std::vector<std::string>& preset_ids,
    const std::filesystem::path& data_root);

// Builds the `<runner> benchmark ...` stage command.
StageCommand BuildBenchmarkCommand(
    const LauncherConfig& cfg,
    const BenchmarkOptions& opts,
    const std::filesystem::path& out_dir,
    const std::vector<std::string>& variant_specs);

struct BenchProgress {
    bool saw_line = false;
    std::uint64_t done = 0;
    std::uint64_t total = 0;
    std::string label;
    int round = 0;

    bool FeedLine(std::string_view line);
};

struct BenchMetricRun {
    std::string label;
    int round = 0;
    int rank = 0;
    double score = 0.0;
    bool valid = true;
    std::vector<std::string> invalid_reasons;
    bool has_visual_quality = false;
    double visual_quality = 0.0;

    double avg_fps = 0.0;
    double low_1pct_fps = 0.0;
    double effective_fps = 0.0;
    double effective_low_1pct_fps = 0.0;
    double jitter_ms = 0.0;
    double p95_delta_ms = 0.0;
    double max_frame_ms = 0.0;
    double cpu_ms_avg = 0.0;
    double gpu_ms_avg = 0.0;
    double peak_vram_mb = 0.0;
    std::int64_t hitch_count = 0;
    std::int64_t frames = 0;
    std::int64_t generated_frames = 0;

    std::string FileStem() const;  // "<label>-r<round>"
};

struct BenchmarkReport {
    bool parsed = false;
    std::string error;
    std::string schema;
    std::string runtime_version;
    std::string runtime_commit;
    std::string exporter_version;
    std::string gpu;
    std::string driver;
    std::string resolution;
    std::string upscaler;
    std::string frame_generation;
    std::string stress;
    bool keep_frame_limit = false;
    bool visual_quality_measured = false;
    std::string best_fps_run;
    double best_fps = 0.0;
    std::string best_low_run;
    double best_low_fps = 0.0;
    std::string best_pacing_run;
    double best_pacing_jitter_ms = 0.0;
    std::vector<BenchMetricRun> runs;
};

bool ParseBenchmarkJson(const std::string& text, BenchmarkReport& out);
bool LoadBenchmarkReport(const std::filesystem::path& json_path, BenchmarkReport& out);

// Reads per-frame intervals (ms) from a runtime `<label>-r<round>.bench` record.
std::vector<double> ParseBenchFrameIntervalsMs(const std::filesystem::path& bench_file);

// Copies the runtime's benchmark.json/csv and round records into
// <data_root>/benchmarks/<timestamp> and returns that folder.
bool SaveBenchmarkHistory(
    const std::filesystem::path& data_root,
    const std::filesystem::path& out_dir,
    const std::string& timestamp_compact,
    std::filesystem::path& saved_dir_out,
    std::string& error_out);

struct BenchmarkHistoryEntry {
    std::string folder;
    std::string timestamp;
    std::string gpu;
    std::string best_label;
    double best_score = 0.0;
    double best_fps = 0.0;
    int runs = 0;
    int valid_runs = 0;
};

// Lists saved benchmark history folders newest first.
std::vector<BenchmarkHistoryEntry> ListBenchmarkHistory(const std::filesystem::path& data_root);

}  // namespace lilith
