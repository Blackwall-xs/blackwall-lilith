// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lilith {

// PRE-1..PRE-8: Pre-flight system checklist for compatibility mode.
// Every probe is read-only and offline; warnings never block launching.

enum class PreflightStatus {
    kPass,
    kWarn,
    kFail,
    kInfo,
};

const char* PreflightStatusName(PreflightStatus status);

struct PreflightItem {
    std::string id;            // stable id used by dismiss/acknowledge
    std::string title;
    std::string detail;        // measured values and advice
    PreflightStatus status = PreflightStatus::kInfo;
    std::string action;        // "rebar" jumps to the ReBAR setting, "" none
    std::string copy_command;  // optional copyable command
    bool dismissible = false;  // soft warnings the user can dismiss
};

struct PreflightInputs {
    bool doctor_valid = false;
    bool gpu_upload_heap_supported = false;
    unsigned int os_build = 0;
    int cpu_threads = 0;
    unsigned long long ram_bytes = 0;
    unsigned long long vram_bytes = 0;
    unsigned int gpu_vendor_id = 0;
    bool pagefile_system_managed = false;
    unsigned long long pagefile_max_mb = 0;
    unsigned long long c_free_bytes = 0;
    unsigned long long dx_cache_bytes = 0;
    bool defender_checked = false;
    bool defender_excluded = false;
    std::string defender_command;
    unsigned int audio_sample_rate = 0;
    std::vector<std::string> overlay_processes;
    bool avx2 = false;
    bool sm66 = false;
    bool enhanced_barriers = false;
    bool mesh_shaders = false;
    bool dxr11 = false;
    std::string adapter_description;
    std::string driver_version;
};

// Pure evaluation from measured inputs to checklist rows (no OS calls).
std::vector<PreflightItem> EvaluatePreflight(const PreflightInputs& in);

// Live read-only probes. `extra_excluded_dirs` are launcher/runtime folders
// checked against Windows Defender exclusions.
void ProbePreflightInputs(PreflightInputs& in, const std::vector<std::string>& extra_excluded_dirs);

// Dismissed ids are stored as a comma separated list in the config.
bool PreflightIsDismissed(std::string_view dismissed_csv, std::string_view id);
std::string PreflightDismiss(std::string_view dismissed_csv, std::string_view id);
int PreflightDismissedCount(std::string_view dismissed_csv);

// Exposed for tests.
unsigned int ParsePagefileMaxMb(std::string_view paging_files_entry, bool& system_managed_out);
unsigned int ParseWaveSampleRateFromBlob(const unsigned char* data, std::size_t size);
bool IsKnownOverlayProcess(std::string_view exe_name);
std::string DefenderExclusionCommand(const std::vector<std::string>& dirs);

}  // namespace lilith
