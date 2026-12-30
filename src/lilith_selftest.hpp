// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Check my PC" self-test: read-only, offline probes run from a short-lived
// helper process and reported as pass/warn/fail rows with measured numbers.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lilith {

enum class SelfTestStatus {
    kPass,
    kWarn,
    kFail,
    kInfo,
};

const char* SelfTestStatusName(SelfTestStatus status);
SelfTestStatus ParseSelfTestStatus(std::string_view name);

struct SelfTestRow {
    std::string id;         // adapter, features, rebar, shader_compile, present, memory, pagefile, ram
    std::string title;
    SelfTestStatus status = SelfTestStatus::kInfo;
    std::string value;      // short measured value
    std::string detail;     // explanation / advice
    std::string setting;    // optional Settings sub-tab link ("Graphics", "Display", "Advanced")
};

struct SelfTestReport {
    bool completed = false;
    std::string timestamp;
    std::vector<SelfTestRow> rows;

    int Count(SelfTestStatus status) const;
    std::string ToText() const;
    std::string ToJson() const;
    bool SaveJson(const std::filesystem::path& path, std::string& error_out) const;
};

bool ParseSelfTestJson(std::string_view text, SelfTestReport& out, std::string& error_out);

// Pure memory-room evaluation (exposed for tests).
struct MemoryRoomInputs {
    unsigned long long total_ram_bytes = 0;
    unsigned long long commit_available_bytes = 0;
    unsigned long long commit_limit_bytes = 0;
    bool pagefile_system_managed = false;
    unsigned long long pagefile_max_mb = 0;
    unsigned long long c_free_bytes = 0;
};

// Returns the memory, pagefile and low-RAM rows for the measured inputs.
std::vector<SelfTestRow> EvaluateMemorySelfTest(const MemoryRoomInputs& in);

// Pure evaluation of the D3D12 feature row (exposed for tests).
SelfTestRow EvaluateFeatureRow(bool sm66, bool enhanced_barriers, bool mesh_shaders, bool dxr11, bool device_ok);

// Live probes; Windows only. On other platforms returns a single info row.
// `gpu_upload_heap` tri-state: -1 unknown, 0 unsupported, 1 supported.
// `extra_excluded_dirs` are kept for parity with the pre-flight probes.
SelfTestReport RunSelfTest(const std::vector<std::string>& extra_excluded_dirs, int gpu_upload_heap);

// Runs the current executable as a short-lived helper process with
// `--self-test-json <json_out>` and parses the written report.
bool RunSelfTestProcess(
    const std::filesystem::path& launcher_exe,
    const std::filesystem::path& json_out,
    int gpu_upload_heap,
    unsigned int timeout_ms,
    SelfTestReport& out,
    std::string& error_out);

}  // namespace lilith
