// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lilith_config.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace lilith {

struct ImportSummary {
    bool ok = false;
    int settings_imported = 0;
    int profiles_imported = 0;
    int files_copied = 0;
    int files_skipped = 0;
    std::vector<std::string> sources_read;
    std::string message;
    std::string error;
};

// Imports settings, named profiles, and safe data files (such as settings.ini,
// menu_style.ini, JSON configs, and save files) from another launcher folder
// into `cfg_inout` and `<target_data_root>/profiles/compatibility/data`.
// Never modifies or deletes the source directory, and never copies executables,
// DLLs, or game package archives.
ImportSummary ImportFromLauncherDirectory(
    const std::filesystem::path& source_dir,
    LauncherConfig& cfg_inout,
    const std::filesystem::path& target_data_root);

}  // namespace lilith
