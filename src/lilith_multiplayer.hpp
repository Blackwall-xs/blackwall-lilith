// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lilith {

inline constexpr std::uint32_t kFasterMpMinBuild = 214;
inline constexpr const char* kFasterMpHostDll = "sixm_host.dll";
inline constexpr const char* kFasterMpClientDll = "sixm.dll";
inline constexpr const char* kFasterMpBaseUrl = "https://fastermp.app/downloads";
inline constexpr const char* kFasterMpServersUrl = "https://fastermp.app/api/servers";

struct FasterMpManifest {
    std::uint32_t build = 0;
    std::string sha256;
    std::string host_sha256;
};

struct FasterMpStatus {
    bool supported_platform = false;
    bool installed = false;
    bool enabled = false;
};

struct FasterMpServer {
    std::string name;
    std::string description;
    std::vector<std::string> tags;
    std::uint32_t players = 0;
    std::uint32_t max_players = 0;
    std::string join;
    std::string fingerprint;
    std::string mode;  // "free", "story", or "any"
};

struct FasterMpJoinChoice {
    std::string join;
    std::string fingerprint;
    std::string mode;  // "free", "story", or "any"
};

// Returns the Ed25519 public release key published by FasterMP.
const std::array<std::uint8_t, 32>& GetFasterMpReleaseKey();

// Pure crypto helpers (tested on Windows and Linux).
std::string ComputeSha256Hex(const std::uint8_t* data, std::size_t size);
std::string ComputeSha256Hex(const std::vector<std::uint8_t>& bytes);
bool VerifyEd25519Signature(
    const std::array<std::uint8_t, 32>& public_key,
    const std::uint8_t* message,
    std::size_t message_len,
    const std::array<std::uint8_t, 64>& signature);

// Pure validation & parsing helpers (tested on Windows and Linux).
bool ValidateFasterMpPlayerName(std::string_view name);
bool ValidateFasterMpAddress(std::string_view join);
bool ValidateFasterMpFingerprint(std::string_view hex);
std::string FasterMpModeOfServerName(std::string_view name);

bool ParseFasterMpServersJson(
    std::string_view json_body,
    std::vector<FasterMpServer>& out_servers,
    std::string& error_out);

bool VerifyFasterMpManifest(
    const std::array<std::uint8_t, 32>& public_key,
    std::string_view manifest_bytes,
    std::string_view signature_hex,
    std::uint32_t min_build,
    FasterMpManifest& out_manifest,
    std::string& error_out);

// Mod detection (Multiplayer page owns FasterMP DLLs instead of Mods tab).
bool IsFasterMpFileName(std::string_view file_name);
FasterMpStatus GetFasterMpStatus(const std::vector<std::filesystem::path>& mods_dirs);

// Player name & launch-join handoff storage.
std::filesystem::path GetFasterMpDataDir();
std::string LoadFasterMpPlayerName(const std::filesystem::path& data_dir = {});
bool SaveFasterMpPlayerName(
    std::string_view name,
    std::string& error_out,
    const std::filesystem::path& data_dir = {});
bool SaveFasterMpJoinChoice(
    const std::optional<FasterMpJoinChoice>& choice,
    std::string& error_out,
    const std::filesystem::path& data_dir = {});
bool HasFasterMpJoinFile(const std::filesystem::path& data_dir = {});

// Network operations (HTTPS only, no redirects, strict size caps; Windows WinHTTP).
bool FetchFasterMpServers(
    std::vector<FasterMpServer>& out_servers,
    std::string& error_out);

// Installs or re-enables FasterMP DLLs in `mods_dirs` (prefers existing sibling dir,
// otherwise creates `default_mods_dir`). Verifies Ed25519 signature, MZ header,
// minimum build, and SHA-256 of both DLLs before writing anything to disk.
bool InstallOrEnableFasterMp(
    const std::vector<std::filesystem::path>& mods_dirs,
    const std::filesystem::path& default_mods_dir,
    std::string& error_out);

}  // namespace lilith
