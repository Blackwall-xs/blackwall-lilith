// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lilith {

enum class UpdateChannel {
    kStable,
    kNightly,
};

const char* UpdateChannelName(UpdateChannel channel);
UpdateChannel ParseUpdateChannelOrDefault(std::string_view name);

struct UpdateFileEntry {
    std::string path;
    std::string url;
    std::string sha256;
    std::uint64_t size = 0;
};

struct UpdateManifest {
    bool valid = false;
    std::string schema;
    UpdateChannel channel = UpdateChannel::kStable;
    std::string version;
    std::string published;
    std::string notes_url;
    std::vector<UpdateFileEntry> files;
    std::string signature_hex;
};

// Parses a `lilith.update.v1` manifest JSON. Pure, no network.
bool ParseUpdateManifest(std::string_view json, UpdateManifest& out, std::string& error);

// Canonical bytes covered by the detached Ed25519 signature.
std::string CanonicalUpdatePayload(const UpdateManifest& manifest);

// Verifies the manifest signature (hex, 128 chars) against a raw 32-byte Ed25519 key.
bool VerifyUpdateManifestSignature(
    const UpdateManifest& manifest,
    const std::array<std::uint8_t, 32>& public_key,
    std::string& error);

bool ParseEd25519PublicKeyHex(
    std::string_view hex,
    std::array<std::uint8_t, 32>& out);

// Embedded release signing key for launcher update manifests.
const std::array<std::uint8_t, 32>& LauncherUpdatePublicKey();

struct ChannelRelease {
    bool ok = false;
    bool update_available = false;
    UpdateChannel channel = UpdateChannel::kStable;
    std::string current_version;
    std::string latest_version;
    std::string release_url;
    std::string manifest_asset_url;
    std::string signature_asset_url;
    std::string error;
};

// Picks the newest release for the requested channel from GitHub's /releases JSON
// (stable skips prereleases; nightly prefers prereleases and falls back to stable).
ChannelRelease SelectReleaseForChannel(
    std::string_view releases_json,
    std::string_view current_version,
    UpdateChannel channel);

#if defined(_WIN32)
ChannelRelease CheckGitHubReleaseForChannel(
    std::string_view repo_slug,
    std::string_view current_version,
    UpdateChannel channel);
#endif

struct UpdateBackupInfo {
    std::string version;
    std::string created_utc;
    std::vector<std::string> files;  // existing files backed up and restored on rollback
    std::vector<std::string> added;  // files created by the update, removed on rollback
};

struct UpdateApplyResult {
    bool ok = false;
    bool rolled_back = false;
    bool signature_verified = false;
    std::string error;
    std::string lock_reason;
    std::filesystem::path backup_dir;
    std::size_t attempts_used = 0;
};

bool IsSafeUpdateRelativePath(std::string_view rel);

// Checks every manifest file exists under stage_dir and matches its sha256/size.
bool VerifyUpdateFilesInStage(
    const UpdateManifest& manifest,
    const std::filesystem::path& stage_dir,
    std::string& error);

// Backs up the currently installed files, swaps in the staged files, retrying locked
// targets, and restores the backup if a swap cannot finish. Offline and deterministic.
bool ApplyUpdateFromStage(
    const UpdateManifest& manifest,
    std::string_view current_version,
    const std::filesystem::path& stage_dir,
    const std::filesystem::path& install_dir,
    const std::filesystem::path& backup_root,
    int lock_retry_attempts,
    int lock_retry_delay_ms,
    UpdateApplyResult& result);

// Newest directory under backup_root holding a backup.json (empty if none).
std::filesystem::path LatestUpdateBackup(const std::filesystem::path& backup_root);

// Restores the files recorded in backup_dir/backup.json into install_dir.
bool RollbackUpdate(
    const std::filesystem::path& backup_dir,
    const std::filesystem::path& install_dir,
    int lock_retry_attempts,
    int lock_retry_delay_ms,
    std::string& error);

#if defined(_WIN32)
// HTTPS GET helper (follows redirects); returns body bytes or writes to file.
bool HttpGetUrlBytes(
    const std::string& url,
    std::size_t max_bytes,
    std::vector<std::uint8_t>& out,
    std::string& error);
bool HttpDownloadUrlToFile(
    const std::string& url,
    const std::filesystem::path& dest,
    std::size_t max_bytes,
    std::string& error);

// Fetches manifest + signature assets, verifies the signature and file hashes, and
// stages the files under stage_root. Returns false and fills result.error on failure.
bool DownloadAndStageRelease(
    const ChannelRelease& release,
    const std::array<std::uint8_t, 32>& public_key,
    const std::filesystem::path& stage_root,
    UpdateManifest& manifest_out,
    std::filesystem::path& stage_dir_out,
    std::string& error);
#endif

}  // namespace lilith
