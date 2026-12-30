// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_shaders.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <system_error>

namespace lilith {

namespace {

constexpr char kDstorageMagic[16] = {'B', 'W', ' ', 'd', 's', 't', 'o', 'r', 'a', 'g', 'e', '\0', '\0', '\0', '\0', '\0'};
constexpr std::streamsize kDstorageHeader = 48;  // 16-byte magic + 32-byte decoder identity

bool ReadU64(const char*& p, std::uint64_t& out) {
    while (*p == ' ' || *p == '	') ++p;
    if (*p < '0' || *p > '9') return false;
    std::uint64_t v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + static_cast<std::uint64_t>(*p - '0');
        ++p;
    }
    out = v;
    return true;
}

bool Expect(const char*& p, std::string_view lit) {
    const std::size_t n = lit.size();
    if (std::string_view(p, n) != lit) return false;
    p += n;
    return true;
}

bool StartsWith(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

std::string Trim(std::string_view s) {
    std::size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    std::size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return std::string(s.substr(a, b - a));
}

bool ReadStoreHeaderOk(const std::filesystem::path& file, std::string& reason) {
    std::ifstream ifs(file, std::ios::binary);
    if (!ifs.is_open()) {
        reason = "cannot open file";
        return false;
    }
    char header[kDstorageHeader] = {};
    if (!ifs.read(header, kDstorageHeader)) {
        reason = "truncated store header";
        return false;
    }
    if (std::memcmp(header, kDstorageMagic, 16) != 0) {
        reason = "not a decoded-texture store file";
        return false;
    }
    // Identity bytes change only when the decoder changes; a foreign or
    // legacy identity is cleared by the runtime on open, so flag it here.
    bool all_zero = true;
    for (std::streamsize i = 16; i < kDstorageHeader; ++i) {
        if (header[i] != 0) {
            all_zero = false;
            break;
        }
    }
    if (all_zero) {
        reason = "empty decoder identity";
        return false;
    }
    reason.clear();
    return true;
}

}  // namespace

void PrepareProgress::Reset() {
    *this = PrepareProgress{};
}

double PrepareProgress::Fraction() const {
    if (total == 0 || done == 0) return 0.0;
    const double f = static_cast<double>(done) / static_cast<double>(total);
    return f > 1.0 ? 1.0 : f;
}

bool PrepareProgress::FeedLine(std::string_view raw) {
    const std::string line = Trim(raw);
    if (line.empty()) return false;
    if (StartsWith(line, "PROGRESS ")) {
        const char* p = line.c_str() + 8;
        std::uint64_t d = 0, t = 0;
        if (ReadU64(p, d) && Expect(p, "/") && ReadU64(p, t)) {
            done = d;
            total = t;
            saw_progress = true;
            return true;
        }
        return false;
    }
    if (StartsWith(line, "containers")) {
        saw_scanning = true;
        return true;
    }
    if (StartsWith(line, "check ")) {
        const char* p = line.c_str() + 6;
        auto skip_ws = [](const char*& q) {
            while (*q == ' ' || *q == '\t') ++q;
        };
        skip_ws(p);
        std::uint64_t r = 0, w = 0, a = 0;
        bool ok = Expect(p, "ready=") && ReadU64(p, r);
        skip_ws(p);
        ok = ok && Expect(p, "waiting=") && ReadU64(p, w);
        skip_ws(p);
        ok = ok && Expect(p, "ahead=") && ReadU64(p, a);
        if (!ok) return false;
        ready_count = r;
        waiting_count = w;
        ahead_count = a;
        saw_check = true;
        return true;
    }
    if (StartsWith(line, "control ")) {
        return true;
    }
    if (StartsWith(line, "cache_dir")) {
        std::size_t pos = line.find(' ');
        while (pos != std::string::npos && line[pos] == ' ') ++pos;
        if (pos != std::string::npos) cache_dir = Trim(line.substr(pos));
        saw_cache_dir = true;
        return true;
    }
    if (StartsWith(line, "stalled")) {
        stalled = true;
        return true;
    }
    if (StartsWith(line, "timing ")) {
        const char* p = line.c_str() + 7;
        while (*p == ' ' || *p == '	') ++p;
        std::uint64_t wall_v = 0, scan_v = 0, dedup_v = 0, enq_v = 0, shader_v = 0, pipe_v = 0;
        const bool ok = Expect(p, "wall_ms=") && ReadU64(p, wall_v) && Expect(p, " scan_ms=") && ReadU64(p, scan_v) &&
                        Expect(p, " dedup_ms=") && ReadU64(p, dedup_v) && Expect(p, " enqueue_ms=") && ReadU64(p, enq_v) &&
                        Expect(p, " shader_worker_ms=") && ReadU64(p, shader_v) && Expect(p, " pipeline_worker_ms=") &&
                        ReadU64(p, pipe_v);
        if (ok) {
            wall_ms = wall_v;
            shader_worker_ms = shader_v;
            pipeline_worker_ms = pipe_v;
            return true;
        }
        return false;
    }
    if (StartsWith(line, "prepared ")) {
        const char* p = line.c_str() + 9;
        std::uint64_t d = 0, t = 0;
        if (ReadU64(p, d) && Expect(p, "/") && ReadU64(p, t)) {
            done = d;
            total = t;
            saw_summary = true;
            const std::size_t paren = line.find('(');
            if (paren != std::string::npos) {
                const char* q = line.c_str() + paren + 1;
                std::uint64_t c = 0, m = 0, pip = 0, sk = 0;
                if (ReadU64(q, c) && Expect(q, " cached, ") && ReadU64(q, m) && Expect(q, " newly translated, ") &&
                    ReadU64(q, pip) && Expect(q, " pipelines, ") && ReadU64(q, sk)) {
                    cached = c;
                    translated = m;
                    pipelines = pip;
                    skipped = sk;
                }
            }
            return true;
        }
    }
    return false;
}

ShaderPrepState DeriveShaderPrepState(const PrepareProgress& progress) {
    if (progress.saw_summary || (progress.saw_check && progress.waiting_count == 0)) {
        return ShaderPrepState::kReady;
    }
    if (progress.saw_check || progress.saw_progress || progress.saw_scanning || progress.saw_cache_dir) {
        return ShaderPrepState::kWaiting;
    }
    return ShaderPrepState::kUnknown;
}

std::string FormatShaderThreadsCommand(int worker_cap) {
    if (worker_cap < 0) worker_cap = 0;
    return "threads " + std::to_string(worker_cap);
}

std::string FormatShaderQuietCommand(bool quiet) {
    return quiet ? "quiet on" : "quiet off";
}

DirUsage ScanDirectoryUsage(const std::filesystem::path& dir, std::size_t max_files) {
    DirUsage u;
    if (dir.empty()) return u;
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) return u;
    std::filesystem::recursive_directory_iterator it(
        dir, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec) return u;
    for (; it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            ec.clear();
            break;
        }
        std::error_code fec;
        if (it->is_regular_file(fec) && !fec) {
            ++u.files;
            u.bytes += it->file_size(fec);
            if (u.files >= max_files) break;
        }
    }
    return u;
}

ShaderCacheBreakdown ScanShaderCacheBreakdown(
    const std::filesystem::path& compat_cache_dir,
    const std::filesystem::path& package_dir,
    const std::filesystem::path& shader_replace_dir) {
    ShaderCacheBreakdown b;
    b.prepared_pipelines = ScanDirectoryUsage(compat_cache_dir / "pipelines");
    b.translated_shaders = ScanDirectoryUsage(compat_cache_dir / "shaders");
    b.images = ScanDirectoryUsage(compat_cache_dir / "images", 4000);
    b.dstorage = ScanDirectoryUsage(compat_cache_dir / "dstorage");
    if (!shader_replace_dir.empty()) {
        std::error_code ec;
        b.shader_replace_configured = std::filesystem::exists(shader_replace_dir, ec);
        if (b.shader_replace_configured) b.shader_replace = ScanDirectoryUsage(shader_replace_dir, 4000);
    }
    if (!package_dir.empty()) {
        std::error_code ec;
        b.package_present = std::filesystem::exists(package_dir, ec);
        if (b.package_present) b.package_base = ScanDirectoryUsage(package_dir, 4000);
    }
    return b;
}

bool IsDstorageCacheFileName(std::string_view name) {
    if (name == "data.bin" || name == "index.bin") return true;
    if (StartsWith(name, "zlib-")) {
        return name.size() > 9 && (name.substr(name.size() - 4) == ".dat" || name.substr(name.size() - 4) == ".idx");
    }
    return false;
}

DstorageCheck CheckDecodedTextureCache(const std::filesystem::path& dstorage_dir) {
    DstorageCheck c;
    if (dstorage_dir.empty()) return c;
    std::error_code ec;
    if (!std::filesystem::exists(dstorage_dir, ec) || !std::filesystem::is_directory(dstorage_dir, ec)) return c;
    std::vector<std::filesystem::path> entries;
    for (const auto& ent : std::filesystem::directory_iterator(dstorage_dir, ec)) {
        if (ec) break;
        std::error_code fec;
        if (!ent.is_regular_file(fec) || fec) continue;
        if (!IsDstorageCacheFileName(ent.path().filename().string())) continue;
        entries.push_back(ent.path());
    }
    std::sort(entries.begin(), entries.end());
    for (const auto& file : entries) {
        ++c.files;
        std::error_code sec;
        const std::uint64_t fsize = std::filesystem::file_size(file, sec);
        if (!sec) c.bytes += fsize;
        std::string reason;
        if (ReadStoreHeaderOk(file, reason)) {
            ++c.compatible;
        } else {
            ++c.incompatible;
            c.problems.push_back(file.filename().string() + ": " + reason);
        }
    }
    if (c.files == 0) c.state = DstorageState::kNone;
    else if (c.incompatible == 0) c.state = DstorageState::kCompatible;
    else if (c.compatible == 0) c.state = DstorageState::kIncompatible;
    else c.state = DstorageState::kMixed;
    return c;
}

bool ClearIncompatibleDstorage(
    const std::filesystem::path& dstorage_dir,
    std::uint64_t& bytes_freed_out,
    std::string& error_out) {
    bytes_freed_out = 0;
    error_out.clear();
    if (dstorage_dir.empty()) return true;
    std::error_code ec;
    if (!std::filesystem::exists(dstorage_dir, ec) || !std::filesystem::is_directory(dstorage_dir, ec)) return true;
    std::vector<std::filesystem::path> to_remove;
    for (const auto& ent : std::filesystem::directory_iterator(dstorage_dir, ec)) {
        if (ec) break;
        std::error_code fec;
        if (!ent.is_regular_file(fec) || fec) continue;
        if (!IsDstorageCacheFileName(ent.path().filename().string())) continue;
        std::string reason;
        if (!ReadStoreHeaderOk(ent.path(), reason)) to_remove.push_back(ent.path());
    }
    for (const auto& file : to_remove) {
        std::error_code sec;
        const std::uint64_t fsize = std::filesystem::file_size(file, sec);
        std::error_code rec;
        std::filesystem::remove(file, rec);
        if (rec) {
            error_out = "Could not remove " + file.filename().string() + ": " + rec.message();
            return false;
        }
        if (!sec) bytes_freed_out += fsize;
    }
    return true;
}

}  // namespace lilith
