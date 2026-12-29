// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lilith_config.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace lilith {

struct ImportOptions {
    bool settings = true;
    bool profiles = true;
    bool saves = true;
    bool mods = true;
    bool shader_replacements = true;
};

struct ImportSummary {
    bool ok = false;
    int settings_imported = 0;
    int profiles_imported = 0;
    int files_copied = 0;
    int files_skipped = 0;
    int saves_copied = 0;
    int mods_copied = 0;
    int shader_replacements_copied = 0;
    std::vector<std::string> sources_read;
    std::string message;
    std::string error;
};

// Imports selected categories of settings and data from another launcher
// folder into `cfg_inout`, the compatibility profile, and its data directory.
// Never modifies or deletes the source directory, and never copies foreign
// launcher paths, executables, scripts, archives, caches, or logs.
ImportSummary ImportFromLauncherDirectory(
    const std::filesystem::path& source_dir,
    LauncherConfig& cfg_inout,
    const std::filesystem::path& target_data_root,
    const ImportOptions& options = {});

}  // namespace lilith
