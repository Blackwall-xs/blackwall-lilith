// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shader preparation progress parsing, cache breakdown and decoded-texture
// cache (DirectStorage store) compatibility checks for the Shaders screen.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lilith {

// Parsed runtime output of `prepare-shaders`, covering the two preparation
// steps: DXIL translation (PROGRESS done/total) and pipeline compilation
// (the pipeline count reported in the final summary line).
struct PrepareProgress {
    bool saw_cache_dir = false;
    bool saw_scanning = false;
    bool saw_progress = false;
    bool saw_summary = false;
    bool stalled = false;
    std::uint64_t done = 0;
    std::uint64_t total = 0;
    std::uint64_t cached = 0;
    std::uint64_t translated = 0;
    std::uint64_t pipelines = 0;
    std::uint64_t skipped = 0;
    std::uint64_t wall_ms = 0;
    std::uint64_t shader_worker_ms = 0;
    std::uint64_t pipeline_worker_ms = 0;
    bool saw_check = false;
    std::uint64_t ready_count = 0;
    std::uint64_t waiting_count = 0;
    std::uint64_t ahead_count = 0;
    std::string cache_dir;

    // Feeds one captured stdout line. Returns true when the line was recognized.
    bool FeedLine(std::string_view line);
    void Reset();
    double Fraction() const;
};

// Shader preparation state derived from the helper check output.
enum class ShaderPrepState {
    kUnknown,
    kWaiting,
    kReady,
};

ShaderPrepState DeriveShaderPrepState(const PrepareProgress& progress);

// Stdin line protocol sent to the running warm-up helper.
std::string FormatShaderThreadsCommand(int worker_cap);
std::string FormatShaderQuietCommand(bool quiet);

struct DirUsage {
    std::uint64_t files = 0;
    std::uint64_t bytes = 0;
};

// Walks a directory tree (bounded by max_files) and sums file count and size.
DirUsage ScanDirectoryUsage(const std::filesystem::path& dir, std::size_t max_files = 20000);

struct ShaderCacheBreakdown {
    DirUsage prepared_pipelines;   // <cache>/pipelines
    DirUsage translated_shaders;   // <cache>/shaders
    DirUsage images;               // <cache>/images
    DirUsage dstorage;             // <cache>/dstorage
    DirUsage shader_replace;       // configured shader replacement folder
    DirUsage package_base;         // title package folder (bounded scan)
    bool package_present = false;
    bool shader_replace_configured = false;
};

// Scans the compatibility cache root plus package/shader-replace folders.
ShaderCacheBreakdown ScanShaderCacheBreakdown(
    const std::filesystem::path& compat_cache_dir,
    const std::filesystem::path& package_dir,
    const std::filesystem::path& shader_replace_dir);

enum class DstorageState {
    kNone,          // no decoded-texture cache files present
    kCompatible,    // every store file carries the expected header
    kMixed,         // some store files are readable, others are not
    kIncompatible,  // only unreadable or foreign store files are present
};

struct DstorageCheck {
    DstorageState state = DstorageState::kNone;
    std::uint32_t files = 0;
    std::uint32_t compatible = 0;
    std::uint32_t incompatible = 0;
    std::uint64_t bytes = 0;
    std::vector<std::string> problems;  // one entry per incompatible file
};

// True for the decoded-texture store files: data.bin, index.bin and the
// numbered zlib-<n>.dat / zlib-<n>.idx pairs.
bool IsDstorageCacheFileName(std::string_view name);

// Validates the store header (magic + identity) of every decoded-texture
// cache file before the folder is opened or cleared. Read-only.
DstorageCheck CheckDecodedTextureCache(const std::filesystem::path& dstorage_dir);

// Deletes only the incompatible store files reported by CheckDecodedTextureCache.
bool ClearIncompatibleDstorage(
    const std::filesystem::path& dstorage_dir,
    std::uint64_t& bytes_freed_out,
    std::string& error_out);

}  // namespace lilith
