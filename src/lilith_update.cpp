// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilith_update.hpp"

#include "lilith_config.hpp"
#include "lilith_json.hpp"
#include "lilith_multiplayer.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace lilith {

namespace {

std::string ToLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool IsHexString(std::string_view s, std::size_t expected_len) {
    if (s.size() != expected_len) return false;
    for (char c : s) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

bool HexToBytes(std::string_view hex, std::uint8_t* out, std::size_t n) {
    if (hex.size() != n * 2) return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < n; ++i) {
        const int hi = nibble(hex[i * 2]);
        const int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

struct ParsedVersion {
    std::vector<long long> numbers;
    std::string prerelease;
};

ParsedVersion ParseVersion(std::string_view v) {
    ParsedVersion out;
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.remove_prefix(1);
    const std::size_t dash = v.find('-');
    const std::string_view core = (dash == std::string_view::npos) ? v : v.substr(0, dash);
    if (dash != std::string_view::npos) out.prerelease = std::string(v.substr(dash + 1));
    std::size_t i = 0;
    while (i < core.size()) {
        while (i < core.size() && core[i] == '.') ++i;
        if (i >= core.size()) break;
        long long n = 0;
        bool any = false;
        while (i < core.size() && std::isdigit(static_cast<unsigned char>(core[i]))) {
            n = n * 10 + (core[i] - '0');
            any = true;
            ++i;
        }
        if (!any) break;
        out.numbers.push_back(n);
    }
    return out;
}

bool VersionIsNewer(std::string_view candidate, std::string_view current) {
    const ParsedVersion a = ParseVersion(candidate);
    const ParsedVersion b = ParseVersion(current);
    const std::size_t n = std::max(a.numbers.size(), b.numbers.size());
    for (std::size_t i = 0; i < n; ++i) {
        const long long av = i < a.numbers.size() ? a.numbers[i] : 0;
        const long long bv = i < b.numbers.size() ? b.numbers[i] : 0;
        if (av != bv) return av > bv;
    }
    if (a.prerelease.empty() && b.prerelease.empty()) return false;
    if (a.prerelease.empty()) return true;
    if (b.prerelease.empty()) return false;
    return a.prerelease > b.prerelease;
}

std::string NormalizeSlashes(std::string_view s) {
    std::string out(s);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

bool SleepBetweenAttempts(int delay_ms) {
    if (delay_ms <= 0) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
    return true;
}

// Replaces dst with a copy of src, retrying when the OS reports a sharing/lock error.
bool ReplaceFileWithRetry(
    const std::filesystem::path& src,
    const std::filesystem::path& dst,
    int retry_attempts,
    int retry_delay_ms,
    int& attempts_used_out,
    std::string& error_out) {
    attempts_used_out = 0;
    std::error_code ec;
    std::filesystem::create_directories(dst.parent_path(), ec);
    if (ec) {
        error_out = "cannot create directory for " + dst.string() + ": " + ec.message();
        return false;
    }
    const std::filesystem::path tmp = dst.parent_path() / (dst.filename().string() + ".update-tmp");
    std::filesystem::remove(tmp, ec);
    ec.clear();
    std::filesystem::copy_file(src, tmp, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        error_out = "cannot stage " + dst.string() + ": " + ec.message();
        return false;
    }
    const int total_attempts = std::max(1, retry_attempts + 1);
    std::string last_reason = "replace failed";
    for (int attempt = 1; attempt <= total_attempts; ++attempt) {
        attempts_used_out = attempt;
        ec.clear();
        bool moved = false;
#if defined(_WIN32)
        if (MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            moved = true;
        } else {
            const DWORD err = GetLastError();
            last_reason = "win32 error " + std::to_string(static_cast<unsigned long>(err));
            if (err == ERROR_SHARING_VIOLATION) last_reason += " (sharing violation)";
            else if (err == ERROR_ACCESS_DENIED) last_reason += " (access denied)";
            // A running executable can be renamed even though it cannot be replaced in place.
            if ((err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED) && attempt == 1) {
                std::error_code oec;
                const std::filesystem::path old = dst.parent_path() / (dst.filename().string() + ".old");
                std::filesystem::remove(old, oec);
                if (MoveFileExW(dst.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                    if (MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_WRITE_THROUGH)) {
                        DeleteFileW(old.c_str());
                        moved = true;
                    } else {
                        MoveFileExW(old.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING);
                    }
                }
            }
        }
#else
        std::filesystem::rename(tmp, dst, ec);
        if (!ec) {
            moved = true;
        } else {
            last_reason = ec.message();
        }
#endif
        if (moved) {
            error_out.clear();
            return true;
        }
        if (attempt < total_attempts) SleepBetweenAttempts(retry_delay_ms);
    }
    std::filesystem::remove(tmp, ec);
    error_out = "file locked: " + dst.string() + " (" + last_reason + ")";
    return false;
}

bool RemoveFileWithRetry(
    const std::filesystem::path& path,
    int retry_attempts,
    int retry_delay_ms,
    std::string& error_out) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return true;
    const int total_attempts = std::max(1, retry_attempts + 1);
    std::string last_reason;
    for (int attempt = 1; attempt <= total_attempts; ++attempt) {
        ec.clear();
#if defined(_WIN32)
        if (DeleteFileW(path.c_str())) return true;
        last_reason = "win32 error " + std::to_string(static_cast<unsigned long>(GetLastError()));
#else
        if (std::filesystem::remove(path, ec)) return true;
        last_reason = ec.message();
#endif
        if (attempt < total_attempts) SleepBetweenAttempts(retry_delay_ms);
    }
    error_out = "file locked: " + path.string() + " (" + last_reason + ")";
    return false;
}

std::string SanitizePathComponent(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_') out.push_back(c);
        else out.push_back('_');
    }
    if (out.empty()) out = "unknown";
    return out;
}

}  // namespace

const char* UpdateChannelName(UpdateChannel channel) {
    return channel == UpdateChannel::kNightly ? "nightly" : "stable";
}

UpdateChannel ParseUpdateChannelOrDefault(std::string_view name) {
    const std::string low = ToLowerAscii(std::string(name));
    if (low == "nightly") return UpdateChannel::kNightly;
    return UpdateChannel::kStable;
}

bool IsSafeUpdateRelativePath(std::string_view rel) {
    if (rel.empty() || rel.size() > 512) return false;
    if (rel.front() == '/' || rel.front() == '\\') return false;
    if (rel.find(':') != std::string_view::npos) return false;
    std::size_t start = 0;
    while (start <= rel.size()) {
        const std::size_t end = rel.find_first_of("/\\", start);
        const std::string_view part = rel.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

bool ParseUpdateManifest(std::string_view json_text, UpdateManifest& out, std::string& error) {
    out = UpdateManifest{};
    json::Value val;
    std::string perr;
    if (!json::Parse(json_text, val, perr) || !val.IsObject()) {
        error = "Malformed update manifest JSON" + (perr.empty() ? std::string() : (": " + perr));
        return false;
    }
    UpdateManifest m;
    const json::Value* schema = val.Find("schema");
    if (!schema || !schema->IsString() || schema->string_val != "lilith.update.v1") {
        error = "Unsupported update manifest schema";
        return false;
    }
    m.schema = schema->string_val;
    const json::Value* version = val.Find("version");
    if (!version || !version->IsString() || version->string_val.empty()) {
        error = "Update manifest is missing version";
        return false;
    }
    m.version = version->string_val;
    if (const json::Value* ch = val.Find("channel"); ch && ch->IsString()) {
        if (ch->string_val != "stable" && ch->string_val != "nightly") {
            error = "Update manifest channel must be stable or nightly";
            return false;
        }
        m.channel = ParseUpdateChannelOrDefault(ch->string_val);
    }
    if (const json::Value* pub = val.Find("published"); pub && pub->IsString()) m.published = pub->string_val;
    if (const json::Value* notes = val.Find("notes_url"); notes && notes->IsString()) m.notes_url = notes->string_val;
    if (const json::Value* sig = val.Find("signature"); sig && sig->IsString()) m.signature_hex = sig->string_val;
    const json::Value* files = val.Find("files");
    if (!files || !files->IsArray() || files->array_val.empty()) {
        error = "Update manifest has no files";
        return false;
    }
    if (files->array_val.size() > 256) {
        error = "Update manifest lists too many files";
        return false;
    }
    std::vector<std::string> seen;
    for (const auto& f : files->array_val) {
        if (!f.IsObject()) {
            error = "Update manifest file entry is not an object";
            return false;
        }
        UpdateFileEntry e;
        const json::Value* p = f.Find("path");
        const json::Value* u = f.Find("url");
        const json::Value* s = f.Find("sha256");
        if (!p || !p->IsString() || !u || !u->IsString() || !s || !s->IsString()) {
            error = "Update manifest file entry needs path, url and sha256";
            return false;
        }
        e.path = NormalizeSlashes(p->string_val);
        e.url = u->string_val;
        e.sha256 = ToLowerAscii(s->string_val);
        if (!IsSafeUpdateRelativePath(e.path)) {
            error = "Unsafe path in update manifest: " + e.path;
            return false;
        }
        if (!IsHexString(e.sha256, 64)) {
            error = "Invalid sha256 for " + e.path;
            return false;
        }
        if (e.url.rfind("https://", 0) != 0) {
            error = "Update file URL must use https: " + e.path;
            return false;
        }
        if (const json::Value* sz = f.Find("size"); sz && sz->IsNumber()) {
            e.size = sz->AsUintOr(0);
        }
        if (std::find(seen.begin(), seen.end(), ToLowerAscii(e.path)) != seen.end()) {
            error = "Duplicate path in update manifest: " + e.path;
            return false;
        }
        seen.push_back(ToLowerAscii(e.path));
        m.files.push_back(std::move(e));
    }
    m.valid = true;
    out = std::move(m);
    error.clear();
    return true;
}

std::string CanonicalUpdatePayload(const UpdateManifest& m) {
    std::string out;
    out += "lilith.update.v1\n";
    out += "channel:" + std::string(UpdateChannelName(m.channel)) + "\n";
    out += "version:" + m.version + "\n";
    out += "published:" + m.published + "\n";
    out += "notes_url:" + m.notes_url + "\n";
    for (const auto& f : m.files) {
        out += "file:" + f.path + "|" + std::to_string(f.size) + "|" + f.sha256 + "|" + f.url + "\n";
    }
    return out;
}

bool ParseEd25519PublicKeyHex(std::string_view hex, std::array<std::uint8_t, 32>& out) {
    return HexToBytes(hex, out.data(), out.size());
}

bool VerifyUpdateManifestSignature(
    const UpdateManifest& manifest,
    const std::array<std::uint8_t, 32>& public_key,
    std::string& error) {
    if (!manifest.valid || manifest.version.empty() || manifest.files.empty()) {
        error = "Update manifest is not valid";
        return false;
    }
    if (manifest.signature_hex.empty()) {
        error = "Update manifest has no signature";
        return false;
    }
    std::array<std::uint8_t, 64> sig{};
    if (!HexToBytes(manifest.signature_hex, sig.data(), sig.size())) {
        error = "Update manifest signature is not valid hex";
        return false;
    }
    const std::string payload = CanonicalUpdatePayload(manifest);
    if (!VerifyEd25519Signature(public_key, reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size(), sig)) {
        error = "Update manifest signature did not verify";
        return false;
    }
    error.clear();
    return true;
}

const std::array<std::uint8_t, 32>& LauncherUpdatePublicKey() {
    // Placeholder Ed25519 release key (RFC 8032 test vector 1 public key).
    // Replace with the production signing key before publishing signed manifests.
    static const std::array<std::uint8_t, 32> kKey = [] {
        std::array<std::uint8_t, 32> key{};
        ParseEd25519PublicKeyHex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", key);
        return key;
    }();
    return kKey;
}

ChannelRelease SelectReleaseForChannel(
    std::string_view releases_json,
    std::string_view current_version,
    UpdateChannel channel) {
    ChannelRelease res;
    res.channel = channel;
    res.current_version = std::string(current_version);
    json::Value val;
    std::string perr;
    if (!json::Parse(releases_json, val, perr) || !val.IsArray()) {
        res.error = "Malformed releases JSON";
        return res;
    }
    const json::Value* chosen = nullptr;
    const json::Value* fallback = nullptr;
    for (const auto& rel : val.array_val) {
        if (!rel.IsObject()) continue;
        if (rel.Find("draft") && rel.Find("draft")->AsBoolOr(false)) continue;
        const bool prerelease = rel.Find("prerelease") && rel.Find("prerelease")->AsBoolOr(false);
        if (channel == UpdateChannel::kNightly) {
            if (prerelease && chosen == nullptr) chosen = &rel;
            if (!prerelease && fallback == nullptr) fallback = &rel;
        } else {
            if (!prerelease && chosen == nullptr) chosen = &rel;
        }
    }
    if (chosen == nullptr) chosen = fallback;
    if (chosen == nullptr) {
        res.ok = true;
        res.latest_version = std::string(current_version);
        return res;
    }
    const json::Value* tag = chosen->Find("tag_name");
    res.latest_version = (tag && tag->IsString()) ? tag->string_val : std::string();
    const json::Value* url = chosen->Find("html_url");
    res.release_url = (url && url->IsString()) ? url->string_val
                                               : "https://github.com/Blackwall-xs/blackwall-lilith/releases";
    if (const json::Value* assets = chosen->Find("assets"); assets && assets->IsArray()) {
        for (const auto& a : assets->array_val) {
            if (!a.IsObject()) continue;
            const json::Value* name = a.Find("name");
            const json::Value* dl = a.Find("browser_download_url");
            if (!name || !name->IsString() || !dl || !dl->IsString()) continue;
            const std::string low = ToLowerAscii(name->string_val);
            if (low == "update-manifest.json") res.manifest_asset_url = dl->string_val;
            else if (low == "update-manifest.sig" || low == "update-manifest.json.sig") res.signature_asset_url = dl->string_val;
        }
    }
    res.ok = true;
    if (!res.latest_version.empty()) {
        res.update_available = VersionIsNewer(res.latest_version, current_version);
        // Release tags may carry a suffix (v0.0.3-nightly.1); treat an equal numeric version
        // with a different tag as available only on nightly.
        if (!res.update_available && channel == UpdateChannel::kNightly &&
            res.latest_version != current_version) {
            const ParsedVersion a = ParseVersion(res.latest_version);
            const ParsedVersion b = ParseVersion(current_version);
            res.update_available = a.numbers == b.numbers;
        }
    }
    return res;
}

bool VerifyUpdateFilesInStage(
    const UpdateManifest& manifest,
    const std::filesystem::path& stage_dir,
    std::string& error) {
    if (!manifest.valid || manifest.files.empty()) {
        error = "Update manifest is empty";
        return false;
    }
    for (const auto& f : manifest.files) {
        if (!IsSafeUpdateRelativePath(f.path)) {
            error = "Unsafe update path: " + f.path;
            return false;
        }
        const std::filesystem::path p = stage_dir / std::filesystem::path(f.path);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(p, ec)) {
            error = "Missing staged file: " + f.path;
            return false;
        }
        const std::uintmax_t sz = std::filesystem::file_size(p, ec);
        if (ec) {
            error = "Cannot read staged file size: " + f.path;
            return false;
        }
        if (f.size != 0 && static_cast<std::uint64_t>(sz) != f.size) {
            error = "Size mismatch for " + f.path;
            return false;
        }
        std::ifstream in(p, std::ios::binary);
        if (!in) {
            error = "Cannot open staged file: " + f.path;
            return false;
        }
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::string hash = ComputeSha256Hex(bytes);
        if (ToLowerAscii(hash) != f.sha256) {
            error = "SHA-256 mismatch for " + f.path;
            return false;
        }
    }
    error.clear();
    return true;
}

bool ApplyUpdateFromStage(
    const UpdateManifest& manifest,
    std::string_view current_version,
    const std::filesystem::path& stage_dir,
    const std::filesystem::path& install_dir,
    const std::filesystem::path& backup_root,
    int lock_retry_attempts,
    int lock_retry_delay_ms,
    UpdateApplyResult& result) {
    result = UpdateApplyResult{};
    std::string err;
    if (!VerifyUpdateFilesInStage(manifest, stage_dir, err)) {
        result.error = err;
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(install_dir, ec)) {
        result.error = "Install folder does not exist: " + install_dir.string();
        return false;
    }
    const std::string stamp = SanitizePathComponent(manifest.published.empty() ? "backup" : manifest.published);
    const std::filesystem::path backup_dir =
        backup_root / (SanitizePathComponent(std::string(current_version)) + "-" + stamp);
    std::filesystem::create_directories(backup_dir / "files", ec);
    if (ec) {
        result.error = "Cannot create backup folder: " + ec.message();
        return false;
    }
    result.backup_dir = backup_dir;
    UpdateBackupInfo backup;
    backup.version = std::string(current_version);
    backup.created_utc = manifest.published;
    std::vector<std::string> newly_added;
    // Back up every file the update will overwrite, and note which ones are new.
    for (const auto& f : manifest.files) {
        const std::filesystem::path dst = install_dir / std::filesystem::path(f.path);
        if (std::filesystem::exists(dst, ec)) {
            const std::filesystem::path bkp = backup_dir / "files" / std::filesystem::path(f.path);
            std::filesystem::create_directories(bkp.parent_path(), ec);
            if (ec) {
                result.error = "Cannot create backup folder for " + f.path + ": " + ec.message();
                return false;
            }
            std::filesystem::copy_file(dst, bkp, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                result.error = "Cannot back up " + f.path + ": " + ec.message();
                return false;
            }
            backup.files.push_back(f.path);
        } else {
            backup.added.push_back(f.path);
            newly_added.push_back(f.path);
        }
    }
    std::vector<std::string> applied;
    auto was_applied = [&](const std::string& rel) {
        return std::find(applied.begin(), applied.end(), rel) != applied.end();
    };
    auto rollback_now = [&](const std::string& reason) {
        result.lock_reason = reason;
        std::string rerr;
        bool restored = true;
        for (const auto& rel : newly_added) {
            if (!was_applied(rel)) continue;
            std::string rerr_one;
            if (!RemoveFileWithRetry(install_dir / std::filesystem::path(rel), lock_retry_attempts,
                                     lock_retry_delay_ms, rerr_one)) {
                restored = false;
                rerr = rerr_one;
            }
        }
        for (const auto& rel : backup.files) {
            if (!was_applied(rel)) continue;
            const std::filesystem::path bkp = backup_dir / "files" / std::filesystem::path(rel);
            const std::filesystem::path dst = install_dir / std::filesystem::path(rel);
            int used = 0;
            std::string rerr_one;
            if (!ReplaceFileWithRetry(bkp, dst, lock_retry_attempts, lock_retry_delay_ms, used, rerr_one)) {
                restored = false;
                rerr = rerr_one;
            }
        }
        result.rolled_back = restored;
        result.error = reason + (restored ? " (restored previous version)" : (" (rollback failed: " + rerr + ")"));
    };
    for (const auto& f : manifest.files) {
        const std::filesystem::path src = stage_dir / std::filesystem::path(f.path);
        const std::filesystem::path dst = install_dir / std::filesystem::path(f.path);
        int used = 0;
        std::string rerr;
        if (!ReplaceFileWithRetry(src, dst, lock_retry_attempts, lock_retry_delay_ms, used, rerr)) {
            result.attempts_used = used;
            rollback_now(rerr);
            return false;
        }
        applied.push_back(f.path);
        result.attempts_used = std::max(result.attempts_used, static_cast<std::size_t>(used));
    }
    // Persist backup metadata so the UI can offer a rollback later.
    json::Value meta = json::Value::MakeObject();
    meta.Set("schema", json::Value::MakeString("lilith.update.backup.v1"));
    meta.Set("version", json::Value::MakeString(backup.version));
    meta.Set("created_utc", json::Value::MakeString(backup.created_utc));
    json::Value files_val = json::Value::MakeArray();
    for (const auto& f : backup.files) files_val.array_val.push_back(json::Value::MakeString(f));
    json::Value added_val = json::Value::MakeArray();
    for (const auto& f : backup.added) added_val.array_val.push_back(json::Value::MakeString(f));
    meta.Set("files", std::move(files_val));
    meta.Set("added", std::move(added_val));
    std::string werr;
    if (!AtomicWriteFile(backup_dir / "backup.json", json::Serialize(meta, 2) + "\n", werr)) {
        result.error = "Update applied but backup metadata write failed: " + werr;
        return false;
    }
    result.ok = true;
    result.error.clear();
    return true;
}

std::filesystem::path LatestUpdateBackup(const std::filesystem::path& backup_root) {
    std::error_code ec;
    if (!std::filesystem::is_directory(backup_root, ec)) return {};
    std::filesystem::path best;
    for (const auto& entry : std::filesystem::directory_iterator(backup_root, ec)) {
        if (ec) break;
        if (!entry.is_directory(ec)) continue;
        if (!std::filesystem::is_regular_file(entry.path() / "backup.json", ec)) continue;
        if (best.empty() || entry.path().filename().string() > best.filename().string()) best = entry.path();
    }
    return best;
}

bool RollbackUpdate(
    const std::filesystem::path& backup_dir,
    const std::filesystem::path& install_dir,
    int lock_retry_attempts,
    int lock_retry_delay_ms,
    std::string& error) {
    std::ifstream in(backup_dir / "backup.json", std::ios::binary);
    if (!in) {
        error = "Backup metadata not found in " + backup_dir.string();
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    json::Value val;
    std::string perr;
    if (!json::Parse(text, val, perr) || !val.IsObject()) {
        error = "Backup metadata is malformed";
        return false;
    }
    const json::Value* schema = val.Find("schema");
    if (!schema || !schema->IsString() || schema->string_val != "lilith.update.backup.v1") {
        error = "Unsupported backup metadata schema";
        return false;
    }
    auto collect = [&](const char* key) {
        std::vector<std::string> out;
        if (const json::Value* arr = val.Find(key); arr && arr->IsArray()) {
            for (const auto& item : arr->array_val) {
                if (item.IsString()) out.push_back(NormalizeSlashes(item.string_val));
            }
        }
        return out;
    };
    for (const auto& rel : collect("added")) {
        if (!IsSafeUpdateRelativePath(rel)) continue;
        if (!RemoveFileWithRetry(install_dir / std::filesystem::path(rel), lock_retry_attempts,
                                 lock_retry_delay_ms, error)) {
            return false;
        }
    }
    for (const auto& rel : collect("files")) {
        if (!IsSafeUpdateRelativePath(rel)) continue;
        const std::filesystem::path bkp = backup_dir / "files" / std::filesystem::path(rel);
        const std::filesystem::path dst = install_dir / std::filesystem::path(rel);
        int used = 0;
        if (!ReplaceFileWithRetry(bkp, dst, lock_retry_attempts, lock_retry_delay_ms, used, error)) {
            return false;
        }
    }
    error.clear();
    return true;
}
#if defined(_WIN32)

namespace {

std::wstring WidenAscii(std::string_view s) {
    return std::wstring(s.begin(), s.end());
}

bool ParseHttpsUrl(const std::string& url, std::wstring& host, std::wstring& path, std::string& error) {
    if (url.rfind("https://", 0) != 0) {
        error = "URL must use https";
        return false;
    }
    const std::size_t host_start = 8;
    const std::size_t slash = url.find('/', host_start);
    const std::string host_part = url.substr(host_start, slash == std::string::npos ? std::string::npos : slash - host_start);
    if (host_part.empty()) {
        error = "URL is missing a host";
        return false;
    }
    host = WidenAscii(host_part);
    path = WidenAscii(slash == std::string::npos ? "/" : url.substr(slash));
    return true;
}

bool WinHttpGetBytes(const std::string& url, std::size_t max_bytes, std::vector<std::uint8_t>& out, std::string& error) {
    out.clear();
    std::wstring host;
    std::wstring path;
    if (!ParseHttpsUrl(url, host, path, error)) return false;
    HINTERNET hSession = WinHttpOpen(L"Blackwall-Launcher/" LILITH_VERSION_STRING,
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        error = "WinHttpOpen failed";
        return false;
    }
    WinHttpSetTimeouts(hSession, 8000, 8000, 15000, 15000);
    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        error = "Could not connect to update host";
        return false;
    }
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        WINHTTP_FLAG_SECURE);
    if (!hReq) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error = "Could not open HTTP request";
        return false;
    }
    const wchar_t* hdr = L"Accept: application/octet-stream\r\nUser-Agent: Blackwall-Launcher\r\n";
    BOOL sent = WinHttpSendRequest(hReq, hdr, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hReq, nullptr);
    DWORD status = 0;
    std::string failure;
    if (sent) {
        DWORD sz = sizeof(status);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status != 200) {
            failure = "HTTP " + std::to_string(status);
        } else {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                if (out.size() + avail > max_bytes) {
                    failure = "Download exceeded maximum allowed size";
                    break;
                }
                std::vector<std::uint8_t> chunk(avail);
                DWORD read = 0;
                if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) break;
                out.insert(out.end(), chunk.begin(), chunk.begin() + read);
            }
        }
    } else {
        failure = "Network request failed";
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    if (!failure.empty()) {
        error = failure;
        out.clear();
        return false;
    }
    error.clear();
    return true;
}

}  // namespace

bool HttpGetUrlBytes(const std::string& url, std::size_t max_bytes, std::vector<std::uint8_t>& out, std::string& error) {
    return WinHttpGetBytes(url, max_bytes, out, error);
}

bool HttpDownloadUrlToFile(const std::string& url, const std::filesystem::path& dest, std::size_t max_bytes, std::string& error) {
    std::vector<std::uint8_t> bytes;
    if (!WinHttpGetBytes(url, max_bytes, bytes, error)) return false;
    std::error_code ec;
    std::filesystem::create_directories(dest.parent_path(), ec);
    if (ec) {
        error = "Cannot create directory: " + ec.message();
        return false;
    }
    std::ofstream out(dest, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "Cannot open download destination: " + dest.string();
        return false;
    }
    if (!bytes.empty()) out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        error = "Cannot write download file: " + dest.string();
        return false;
    }
    error.clear();
    return true;
}

ChannelRelease CheckGitHubReleaseForChannel(
    std::string_view repo_slug,
    std::string_view current_version,
    UpdateChannel channel) {
    ChannelRelease res;
    res.channel = channel;
    res.current_version = std::string(current_version);
    const std::string url = "https://api.github.com/repos/" + std::string(repo_slug) + "/releases?per_page=30";
    std::vector<std::uint8_t> bytes;
    std::string err;
    if (!WinHttpGetBytes(url, 1024 * 1024, bytes, err)) {
        res.error = err;
        return res;
    }
    const std::string body(bytes.begin(), bytes.end());
    ChannelRelease parsed = SelectReleaseForChannel(body, current_version, channel);
    if (!parsed.ok) {
        res.error = parsed.error;
        return res;
    }
    return parsed;
}

bool DownloadAndStageRelease(
    const ChannelRelease& release,
    const std::array<std::uint8_t, 32>& public_key,
    const std::filesystem::path& stage_root,
    UpdateManifest& manifest_out,
    std::filesystem::path& stage_dir_out,
    std::string& error) {
    manifest_out = UpdateManifest{};
    stage_dir_out.clear();
    if (release.manifest_asset_url.empty() || release.signature_asset_url.empty()) {
        error = "Release has no signed update manifest";
        return false;
    }
    std::vector<std::uint8_t> man_bytes;
    if (!HttpGetUrlBytes(release.manifest_asset_url, 1024 * 1024, man_bytes, error)) return false;
    std::vector<std::uint8_t> sig_bytes;
    if (!HttpGetUrlBytes(release.signature_asset_url, 16 * 1024, sig_bytes, error)) return false;
    std::string sig_text(sig_bytes.begin(), sig_bytes.end());
    while (!sig_text.empty() && std::isspace(static_cast<unsigned char>(sig_text.back()))) sig_text.pop_back();
    while (!sig_text.empty() && std::isspace(static_cast<unsigned char>(sig_text.front()))) sig_text.erase(sig_text.begin());
    UpdateManifest manifest;
    if (!ParseUpdateManifest(std::string(man_bytes.begin(), man_bytes.end()), manifest, error)) return false;
    manifest.signature_hex = sig_text;
    if (!VerifyUpdateManifestSignature(manifest, public_key, error)) return false;
    if (!release.latest_version.empty() && manifest.version != release.latest_version) {
        error = "Manifest version does not match release tag";
        return false;
    }
    if (manifest.channel != release.channel) {
        error = "Manifest channel does not match requested channel";
        return false;
    }
    const std::filesystem::path stage_dir = stage_root / SanitizePathComponent(manifest.version);
    std::error_code ec;
    std::filesystem::remove_all(stage_dir, ec);
    std::filesystem::create_directories(stage_dir, ec);
    if (ec) {
        error = "Cannot create update stage folder: " + ec.message();
        return false;
    }
    for (const auto& f : manifest.files) {
        const std::filesystem::path dest = stage_dir / std::filesystem::path(f.path);
        const std::size_t cap = f.size > 0 ? static_cast<std::size_t>(f.size) + 4096 : 256u * 1024u * 1024u;
        if (!HttpDownloadUrlToFile(f.url, dest, cap, error)) {
            std::filesystem::remove_all(stage_dir, ec);
            return false;
        }
    }
    if (!VerifyUpdateFilesInStage(manifest, stage_dir, error)) {
        std::filesystem::remove_all(stage_dir, ec);
        return false;
    }
    manifest_out = std::move(manifest);
    stage_dir_out = stage_dir;
    error.clear();
    return true;
}

#else

bool HttpGetUrlBytes(const std::string& url, std::size_t max_bytes, std::vector<std::uint8_t>& out, std::string& error) {
    (void)url;
    (void)max_bytes;
    out.clear();
    error = "Network updates are only supported on Windows.";
    return false;
}

bool HttpDownloadUrlToFile(const std::string& url, const std::filesystem::path& dest, std::size_t max_bytes, std::string& error) {
    (void)url;
    (void)dest;
    (void)max_bytes;
    error = "Network updates are only supported on Windows.";
    return false;
}

ChannelRelease CheckGitHubReleaseForChannel(
    std::string_view repo_slug,
    std::string_view current_version,
    UpdateChannel channel) {
    (void)repo_slug;
    ChannelRelease res;
    res.channel = channel;
    res.current_version = std::string(current_version);
    res.error = "Update check is only supported on Windows in this build.";
    return res;
}

bool DownloadAndStageRelease(
    const ChannelRelease& release,
    const std::array<std::uint8_t, 32>& public_key,
    const std::filesystem::path& stage_root,
    UpdateManifest& manifest_out,
    std::filesystem::path& stage_dir_out,
    std::string& error) {
    (void)release;
    (void)public_key;
    (void)stage_root;
    manifest_out = UpdateManifest{};
    stage_dir_out.clear();
    error = "Update install is only supported on Windows in this build.";
    return false;
}

#endif  // _WIN32

}  // namespace lilith
