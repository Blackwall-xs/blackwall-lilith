// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_mods.hpp"

#include "lilith_compat_ini.hpp"
#include "lilith_config.hpp"
#include "lilith_json.hpp"
#include "lilith_multiplayer.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <set>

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

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string ExtensionLower(std::string_view name) {
    // Use the final path component so dotted folders do not confuse us.
    const std::size_t slash = name.find_last_of("/\\");
    const std::string_view base = (slash == std::string_view::npos) ? name : name.substr(slash + 1);
    const std::size_t dot = base.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0) return {};
    return Lower(base.substr(dot));
}

bool IsNestedArchiveExt(std::string_view ext) {
    static const char* const kExt[] = {".zip", ".7z", ".rar", ".tar", ".gz", ".tgz", ".bz2", ".xz", ".cab", ".iso", ".img"};
    for (const char* e : kExt) {
        if (ext == e) return true;
    }
    return false;
}

bool IsScriptOrBinaryExt(std::string_view ext) {
    static const char* const kExt[] = {".exe",  ".bat", ".cmd", ".ps1", ".psm1", ".psd1", ".vbs", ".vbe",
                                       ".js",   ".jse", ".wsf", ".wsh", ".py",  ".pyw",  ".sh",  ".bash",
                                       ".msi",  ".lnk", ".scr", ".com", ".cpl", ".reg",  ".hta", ".jar",
                                       ".dll_", ".so",  ".dylib"};
    for (const char* e : kExt) {
        if (ext == e) return true;
    }
    return false;
}

std::string NormalizeRelative(std::string_view name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '\\') out += '/';
        else out += c;
    }
    while (!out.empty() && out.front() == '/') out.erase(out.begin());
    while (out.size() >= 2 && out[0] == '.' && out[1] == '/') out.erase(0, 2);
    return out;
}

}  // namespace

bool IsSafeArchiveEntryPath(std::string_view name) {
    if (name.empty()) return false;
    if (name.find('\0') != std::string_view::npos) return false;
    if (name[0] == '/' || name[0] == '\\') return false;
    if (name.size() >= 2 && name[1] == ':') return false;
    // Walk path components: no empty, "." or ".." segments after normalization.
    std::string norm = NormalizeRelative(name);
    std::size_t start = 0;
    while (start <= norm.size()) {
        const std::size_t pos = norm.find('/', start);
        const std::string part = norm.substr(start, pos == std::string::npos ? std::string::npos : pos - start);
        if (pos == std::string::npos) {
            if (part.empty()) break;  // trailing slash (directory entry)
            if (part == "." || part == "..") return false;
            break;
        }
        if (part.empty() || part == "." || part == "..") return false;
        start = pos + 1;
    }
    return true;
}

bool IsAllowedModFileExtension(std::string_view name) {
    static const char* const kExt[] = {".dll", ".asi", ".ini", ".json", ".txt", ".cfg",
                                       ".xml", ".lua", ".toml", ".yaml", ".yml", ".md"};
    const std::string ext = ExtensionLower(name);
    for (const char* e : kExt) {
        if (ext == e) return true;
    }
    return false;
}

bool IsRejectedModEntryName(std::string_view name) {
    const std::string ext = ExtensionLower(name);
    if (IsScriptOrBinaryExt(ext) || IsNestedArchiveExt(ext)) return true;
    return false;
}

std::vector<std::string> ListZipEntryNames(const std::filesystem::path& zip_path, std::string& error_out) {
    std::vector<std::string> names;
    error_out.clear();
    std::ifstream ifs(zip_path, std::ios::binary);
    if (!ifs.is_open()) {
        error_out = "Could not open archive.";
        return names;
    }
    ifs.seekg(0, std::ios::end);
    const std::streamoff size_off = ifs.tellg();
    if (size_off <= 22 || size_off > 512LL * 1024LL * 1024LL) {
        error_out = "Archive is empty or too large.";
        return names;
    }
    const std::size_t size = static_cast<std::size_t>(size_off);
    ifs.seekg(0, std::ios::beg);
    std::vector<unsigned char> data(size);
    ifs.read(reinterpret_cast<char*>(data.data()), size_off);
    if (!ifs) {
        error_out = "Could not read archive.";
        return names;
    }
    auto rd16 = [&](std::size_t off) -> std::uint32_t {
        return (off + 1 < size) ? (static_cast<std::uint32_t>(data[off]) | (static_cast<std::uint32_t>(data[off + 1]) << 8)) : 0U;
    };
    auto rd32 = [&](std::size_t off) -> std::uint32_t {
        return (off + 3 < size) ? (static_cast<std::uint32_t>(data[off]) | (static_cast<std::uint32_t>(data[off + 1]) << 8) |
                                    (static_cast<std::uint32_t>(data[off + 2]) << 16) | (static_cast<std::uint32_t>(data[off + 3]) << 24))
                                : 0U;
    };
    // Find End Of Central Directory: scan backwards over the comment window.
    std::size_t eocd = std::string::npos;
    const std::size_t min_pos = size > 65557 ? size - 65557 : 0;
    for (std::size_t p = size - 22;; --p) {
        if (rd32(p) == 0x06054b50U) {
            eocd = p;
            break;
        }
        if (p == min_pos) break;
    }
    if (eocd == std::string::npos) {
        error_out = "Not a zip archive (no end of central directory).";
        return names;
    }
    const std::uint32_t total = rd16(eocd + 10);
    const std::uint32_t cd_size = rd32(eocd + 12);
    const std::uint32_t cd_off = rd32(eocd + 16);
    if (total == 0 || total > 4096 || static_cast<std::uint64_t>(cd_off) + cd_size > size) {
        error_out = "Zip central directory is malformed.";
        return names;
    }
    std::size_t p = cd_off;
    for (std::uint32_t i = 0; i < total; ++i) {
        if (p + 46 > size || rd32(p) != 0x02014b50U) {
            error_out = "Zip central directory entry is malformed.";
            names.clear();
            return names;
        }
        const std::uint32_t name_len = rd16(p + 28);
        const std::uint32_t extra_len = rd16(p + 30);
        const std::uint32_t comment_len = rd16(p + 32);
        if (p + 46 + name_len > size) {
            error_out = "Zip entry name runs past the archive.";
            names.clear();
            return names;
        }
        names.emplace_back(reinterpret_cast<const char*>(data.data() + p + 46), name_len);
        p += 46 + name_len + extra_len + comment_len;
    }
    return names;
}

ArchivePlan PlanModArchive(const std::vector<std::string>& entry_names) {
    ArchivePlan plan;
    bool has_mod_binary = false;
    for (const auto& raw : entry_names) {
        if (raw.empty()) continue;
        const bool is_dir_entry = raw.back() == '/' || raw.back() == '\\';
        std::string norm = NormalizeRelative(raw);
        if (is_dir_entry) {
            // Directory entries still need a safe path.
            if (!IsSafeArchiveEntryPath(norm + "x")) {
                plan.error = "Archive entry has an unsafe path: " + raw;
                plan.unpack.clear();
                return plan;
            }
            continue;
        }
        if (!IsSafeArchiveEntryPath(norm)) {
            plan.error = "Archive entry has an unsafe path: " + raw;
            plan.unpack.clear();
            return plan;
        }
        const std::string ext = ExtensionLower(norm);
        if (IsNestedArchiveExt(ext)) {
            plan.error = "Archive contains another archive, which is not installed: " + norm;
            plan.unpack.clear();
            return plan;
        }
        if (IsRejectedModEntryName(norm)) {
            plan.skipped.push_back(norm);
            continue;
        }
        if (!IsAllowedModFileExtension(norm)) {
            plan.skipped.push_back(norm);
            continue;
        }
        if (ext == ".dll" || ext == ".asi") has_mod_binary = true;
        if (std::find(plan.unpack.begin(), plan.unpack.end(), norm) == plan.unpack.end()) {
            plan.unpack.push_back(norm);
        }
    }
    if (!has_mod_binary) {
        plan.error = "Archive has no .dll or .asi mod files.";
        plan.unpack.clear();
    }
    return plan;
}

namespace {

bool CopyFileInto(const std::filesystem::path& src, const std::filesystem::path& dst, std::string& error_out) {
    std::error_code ec;
    if (dst.has_parent_path()) std::filesystem::create_directories(dst.parent_path(), ec);
    std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        error_out = "Could not write " + dst.filename().string() + ": " + ec.message();
        return false;
    }
    return true;
}

#if defined(_WIN32)
bool RunTarExtract(const std::filesystem::path& zip_path, const std::filesystem::path& dest_dir) {
    std::wstring cmd = L"tar.exe -xf \"" + zip_path.wstring() + L"\" -C \"" + dest_dir.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutable_cmd(cmd.begin(), cmd.end());
    mutable_cmd.push_back(L'\0');
    if (!CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, 30000);
    if (wait == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 1);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return wait != WAIT_TIMEOUT && code == 0;
}
#endif

}  // namespace

ModInstallOutcome InstallModFile(const std::filesystem::path& src_file, const std::filesystem::path& mods_dir) {
    ModInstallOutcome out;
    std::error_code ec;
    if (mods_dir.empty()) {
        out.error = "Mods folder is empty.";
        return out;
    }
    if (!std::filesystem::exists(src_file, ec) || !std::filesystem::is_regular_file(src_file, ec)) {
        out.error = "Selected file does not exist.";
        return out;
    }
    const std::string ext = ExtensionLower(src_file.filename().string());
    std::filesystem::create_directories(mods_dir, ec);
    if (ec) {
        out.error = "Could not create mods folder: " + ec.message();
        return out;
    }
    if (ext == ".dll" || ext == ".asi") {
        std::string cerr;
        if (!CopyFileInto(src_file, mods_dir / src_file.filename(), cerr)) {
            out.error = cerr;
            return out;
        }
        out.installed.push_back(src_file.filename().string());
        out.ok = true;
        return out;
    }
    if (ext != ".zip") {
        out.error = "Unsupported mod file type: " + ext + ". Use .dll, .asi or .zip.";
        return out;
    }
    std::string zerr;
    const std::vector<std::string> names = ListZipEntryNames(src_file, zerr);
    if (!zerr.empty()) {
        out.error = zerr;
        return out;
    }
    ArchivePlan plan = PlanModArchive(names);
    out.skipped = plan.skipped;
    if (!plan.error.empty()) {
        out.error = plan.error;
        return out;
    }
#if defined(_WIN32)
    const std::filesystem::path temp_dir = mods_dir / ".lilith_extract_tmp";
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);
    if (ec) {
        out.error = "Could not create temporary extraction folder.";
        return out;
    }
    const bool extracted = RunTarExtract(src_file, temp_dir);
    if (!extracted) {
        std::filesystem::remove_all(temp_dir, ec);
        out.error = "Archive extraction failed.";
        return out;
    }
    const std::filesystem::path temp_root = std::filesystem::weakly_canonical(temp_dir, ec);
    for (const auto& rel : plan.unpack) {
        const std::filesystem::path from = temp_dir / std::filesystem::path(rel);
        std::error_code fec;
        const std::filesystem::path canon = std::filesystem::weakly_canonical(from, fec);
        if (fec || !std::filesystem::exists(from, fec)) continue;
        std::string root_str = temp_root.generic_string();
        std::string file_str = canon.generic_string();
        if (file_str.size() <= root_str.size() || file_str.compare(0, root_str.size(), root_str) != 0) continue;
        std::string cerr;
        if (!CopyFileInto(from, mods_dir / std::filesystem::path(rel), cerr)) {
            out.error = cerr;
            std::filesystem::remove_all(temp_dir, ec);
            return out;
        }
        out.installed.push_back(rel);
    }
    std::filesystem::remove_all(temp_dir, ec);
#else
    out.error = "Archive install is only supported on Windows.";
    return out;
#endif
    if (out.installed.empty()) {
        out.error = "No installable mod files were found in the archive.";
        return out;
    }
    out.ok = true;
    return out;
}

ModHostStatus DetectModHosts(const std::filesystem::path& mods_dir) {
    ModHostStatus st;
    std::error_code ec;
    if (mods_dir.empty() || !std::filesystem::exists(mods_dir, ec) || !std::filesystem::is_directory(mods_dir, ec)) {
        return st;
    }
    static const char* const kHostHints[] = {"loader", "host", "hook", "shim", "proxy",
                                             "dinput", "version", "winmm", "dsound", "xinput", "dxgi"};
    for (const auto& ent : std::filesystem::directory_iterator(mods_dir, ec)) {
        if (ec) break;
        if (!ent.is_regular_file(ec)) continue;
        const std::string fname = ent.path().filename().string();
        if (!fname.empty() && fname[0] == '.') continue;
        const std::string low = Lower(fname);
        if (low.size() >= 9 && low.compare(low.size() - 9, 9, ".disabled") == 0) continue;
        const std::string ext = ExtensionLower(fname);
        if (ext == ".asi") {
            st.asi_mods.push_back(fname);
            continue;
        }
        if (ext == ".dll") {
            st.host_dlls.push_back(fname);
            const std::string stem = low.substr(0, low.size() - 4);
            for (const char* hint : kHostHints) {
                if (stem.find(hint) != std::string::npos) {
                    if (!st.asi_loader_present) {
                        st.asi_loader_present = true;
                        st.asi_loader_name = fname;
                    }
                    break;
                }
            }
        }
    }
    std::sort(st.asi_mods.begin(), st.asi_mods.end());
    std::sort(st.host_dlls.begin(), st.host_dlls.end());
    return st;
}

std::string ComputeFileSha256Hex(const std::filesystem::path& path, bool& ok) {
    ok = false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return {};
    ifs.seekg(0, std::ios::end);
    const std::streamoff sz = ifs.tellg();
    if (sz < 0 || sz > 256LL * 1024LL * 1024LL) return {};
    ifs.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(sz));
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(bytes.data()), sz)) return {};
    ok = true;
    return ComputeSha256Hex(bytes);
}

std::vector<ToolManifestEntry> LoadToolManifest(const std::filesystem::path& manifest_path, std::string& error_out) {
    std::vector<ToolManifestEntry> out;
    error_out.clear();
    std::ifstream ifs(manifest_path, std::ios::binary);
    if (!ifs.is_open()) return out;
    std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    json::Value root;
    std::string perr;
    if (!json::Parse(text, root, perr) || !root.IsObject()) {
        error_out = "Tool manifest is not valid JSON.";
        return out;
    }
    const json::Value* tools = root.Find("tools");
    if (tools == nullptr || !tools->IsArray()) {
        error_out = "Tool manifest has no tools array.";
        return out;
    }
    for (const auto& t : tools->array_val) {
        if (!t.IsObject()) continue;
        ToolManifestEntry e;
        const json::Value* id = t.Find("id");
        const json::Value* name = t.Find("name");
        const json::Value* url = t.Find("url");
        const json::Value* sha = t.Find("sha256");
        if (id == nullptr || !id->IsString() || id->string_val.empty()) continue;
        e.id = id->string_val;
        e.name = (name != nullptr && name->IsString() && !name->string_val.empty()) ? name->string_val : e.id;
        if (url != nullptr && url->IsString()) e.url = url->string_val;
        if (sha != nullptr && sha->IsString()) e.sha256 = Lower(sha->string_val);
        if (e.sha256.size() != 64) continue;
        bool hex_ok = true;
        for (char c : e.sha256) {
            if (!std::isxdigit(static_cast<unsigned char>(c))) {
                hex_ok = false;
                break;
            }
        }
        if (!hex_ok || e.url.rfind("https://", 0) != 0) continue;
        out.push_back(std::move(e));
    }
    return out;
}

ToolUpdateResult CheckToolUpdate(const ToolManifestEntry& entry, const std::filesystem::path& target_file, bool offline) {
    ToolUpdateResult res;
    if (entry.url.rfind("https://", 0) != 0 || entry.sha256.size() != 64) {
        res.state = ToolUpdateState::kInvalidManifest;
        res.detail = "Manifest entry needs an https url and a 64-character sha256.";
        return res;
    }
    bool hash_ok = false;
    const std::string local_hash = ComputeFileSha256Hex(target_file, hash_ok);
    if (hash_ok && Lower(local_hash) == Lower(entry.sha256)) {
        res.state = ToolUpdateState::kUpToDate;
        res.detail = "Installed file matches the manifest SHA-256.";
        return res;
    }
    if (offline) {
        res.state = ToolUpdateState::kOffline;
        res.detail = hash_ok ? "Update due, but offline mode is on." : "Not installed yet, but offline mode is on.";
        return res;
    }
    res.state = ToolUpdateState::kUpdateAvailable;
    res.detail = "Verified update available from manifest.";
    return res;
}

#if defined(_WIN32)
namespace {

bool HttpGetHttps(const std::string& url, std::vector<std::uint8_t>& body_out, std::string& error_out) {
    if (url.rfind("https://", 0) != 0) {
        error_out = "Only https URLs are allowed.";
        return false;
    }
    const std::string rest = url.substr(8);
    const std::size_t slash = rest.find('/');
    const std::string host = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    const std::string path = (slash == std::string::npos) ? "/" : rest.substr(slash);
    if (host.empty()) {
        error_out = "Malformed URL.";
        return false;
    }
    const std::wstring whost(host.begin(), host.end());
    const std::wstring wpath(path.begin(), path.end());
    HINTERNET hSession = WinHttpOpen(L"LilithLauncher/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        error_out = "WinHttpOpen failed.";
        return false;
    }
    WinHttpSetTimeouts(hSession, 8000, 8000, 8000, 8000);
    HINTERNET hConnect = WinHttpConnect(hSession, whost.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        error_out = "Could not connect.";
        return false;
    }
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", wpath.c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    bool ok = false;
    if (hReq != nullptr) {
        if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hReq, nullptr)) {
            DWORD status = 0;
            DWORD sz = sizeof(status);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
            if (status == 200) {
                DWORD avail = 0;
                ok = true;
                while (WinHttpQueryDataAvailable(hReq, &avail)) {
                    if (avail == 0) break;
                    std::vector<std::uint8_t> chunk(avail);
                    DWORD read = 0;
                    if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) {
                        ok = false;
                        break;
                    }
                    chunk.resize(read);
                    if (body_out.size() + chunk.size() > 256ULL * 1024ULL * 1024ULL) {
                        ok = false;
                        error_out = "Download exceeds the size limit.";
                        break;
                    }
                    body_out.insert(body_out.end(), chunk.begin(), chunk.end());
                }
                if (ok && body_out.empty()) ok = false;
            } else {
                error_out = "HTTP " + std::to_string(status);
            }
        } else {
            error_out = "Network request failed.";
        }
        WinHttpCloseHandle(hReq);
    } else {
        error_out = "Could not open HTTP request.";
    }
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

}  // namespace
#endif

bool DownloadVerifiedToolUpdate(const ToolManifestEntry& entry, const std::filesystem::path& target_file, std::string& error_out) {
    error_out.clear();
    if (entry.url.rfind("https://", 0) != 0 || entry.sha256.size() != 64) {
        error_out = "Manifest entry needs an https url and a 64-character sha256.";
        return false;
    }
#if defined(_WIN32)
    std::vector<std::uint8_t> body;
    if (!HttpGetHttps(entry.url, body, error_out)) return false;
    const std::string got = ComputeSha256Hex(body);
    if (Lower(got) != Lower(entry.sha256)) {
        error_out = "SHA-256 mismatch: download was discarded.";
        return false;
    }
    std::error_code ec;
    if (target_file.has_parent_path()) std::filesystem::create_directories(target_file.parent_path(), ec);
    const std::filesystem::path tmp = target_file.string() + ".download";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            error_out = "Could not write download temp file.";
            return false;
        }
        ofs.write(reinterpret_cast<const char*>(body.data()), static_cast<std::streamsize>(body.size()));
        if (!ofs) {
            error_out = "Could not write download temp file.";
            return false;
        }
    }
    std::filesystem::rename(tmp, target_file, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        error_out = "Could not place the verified file.";
        return false;
    }
    return true;
#else
    (void)target_file;
    error_out = "Tool downloads are only supported on Windows.";
    return false;
#endif
}

namespace {

std::string TrimModText(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return std::string(s.substr(a, b - a));
}

bool IsHex64(std::string_view s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

std::string StripDisabledSuffix(std::string name) {
    if (name.size() >= 9) {
        const std::string tail = Lower(name.substr(name.size() - 9));
        if (tail == ".disabled") name = name.substr(0, name.size() - 9);
    }
    return name;
}

std::uint64_t DirBytes(const std::filesystem::path& p) {
    std::error_code ec;
    std::uint64_t total = 0;
    if (!std::filesystem::exists(p, ec)) return 0;
    if (std::filesystem::is_regular_file(p, ec)) {
        return static_cast<std::uint64_t>(std::filesystem::file_size(p, ec));
    }
    for (std::filesystem::recursive_directory_iterator it(p, std::filesystem::directory_options::skip_permission_denied, ec), end;
         it != end && !ec; it.increment(ec)) {
        std::error_code fec;
        if (it->is_regular_file(fec) && !fec) {
            total += static_cast<std::uint64_t>(it->file_size(fec));
        }
    }
    return total;
}

bool InsideModsDir(const std::filesystem::path& mods_dir, const std::filesystem::path& candidate) {
    if (mods_dir.empty() || candidate.empty()) return false;
    std::error_code ec;
    const std::filesystem::path base = std::filesystem::weakly_canonical(mods_dir, ec);
    if (ec) return false;
    const std::filesystem::path full = std::filesystem::weakly_canonical(candidate, ec);
    if (ec) return false;
    auto bi = base.begin();
    auto fi = full.begin();
    for (; bi != base.end(); ++bi, ++fi) {
        if (fi == full.end()) return false;
        if (Lower(bi->string()) != Lower(fi->string())) return false;
    }
    return true;
}

std::string ModKey(const std::filesystem::path& mod_path, bool is_dir) {
    (void)is_dir;
    return StripDisabledSuffix(mod_path.filename().string());
}

std::filesystem::path ModManifestPath(const std::filesystem::path& mod_path, bool is_dir, const std::filesystem::path& mods_dir) {
    if (is_dir) return mod_path / "lilith-mod.json";
    return mods_dir / (mod_path.filename().string() + ".mod.json");
}

std::filesystem::path ResolveInsideMod(const ModManifest& manifest,
                                       const std::string& rel,
                                       const std::filesystem::path& mod_path,
                                       bool is_dir,
                                       const std::filesystem::path& mods_dir) {
    (void)manifest;
    if (rel.empty() || !IsSafeModRelativePath(rel)) return {};
    std::filesystem::path base = is_dir ? mod_path : mods_dir;
    std::filesystem::path out = base / rel;
    if (!InsideModsDir(mods_dir, out)) return {};
    std::error_code ec;
    if (!std::filesystem::is_regular_file(out, ec) || ec) return {};
    return out;
}

std::filesystem::path FindReadmeInDir(const std::filesystem::path& dir) {
    static const char* const kNames[] = {"README.md", "readme.md", "README.txt", "readme.txt", "Readme.txt", "README"};
    for (const char* n : kNames) {
        std::error_code ec;
        const std::filesystem::path p = dir / n;
        if (std::filesystem::is_regular_file(p, ec) && !ec) return p;
    }
    return {};
}

std::vector<std::string> ReadOrderFile(const std::filesystem::path& mods_dir) {
    std::vector<std::string> out;
    std::ifstream ifs(mods_dir / "load-order.txt");
    if (!ifs.is_open()) return out;
    std::string line;
    while (std::getline(ifs, line)) {
        std::string t = TrimModText(line);
        if (t.empty() || t[0] == '#') continue;
        out.push_back(std::move(t));
    }
    return out;
}

}  // namespace

bool IsSafeModRelativePath(std::string_view rel) {
    if (rel.empty() || rel.size() > 260) return false;
    if (rel.find('\0') != std::string_view::npos) return false;
    if (rel.find(':') != std::string_view::npos) return false;
    if (rel.front() == '/' || rel.front() == '\\') return false;
    std::size_t start = 0;
    while (start <= rel.size()) {
        std::size_t end = rel.find_first_of("/\\", start);
        const std::string_view part = (end == std::string_view::npos) ? rel.substr(start) : rel.substr(start, end - start);
        if (part == ".." || part == ".") return false;
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

ModManifest LoadModManifest(const std::filesystem::path& mod_path,
                            bool is_dir,
                            const std::filesystem::path& mods_dir,
                            std::string& error_out) {
    error_out.clear();
    ModManifest m;
    m.name = StripDisabledSuffix(mod_path.filename().string());
    if (!is_dir) {
        const std::string ext = ExtensionLower(m.name);
        if (ext.size() < m.name.size() && !ext.empty()) m.name = m.name.substr(0, m.name.size() - ext.size());
    }
    const std::filesystem::path mp = ModManifestPath(mod_path, is_dir, mods_dir);
    if (!InsideModsDir(mods_dir, mp)) {
        error_out = "Mod manifest path escapes the mods folder.";
        return m;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(mp, ec) || ec) return m;
    std::ifstream ifs(mp, std::ios::binary);
    if (!ifs.is_open()) return m;
    std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (text.size() > 256ULL * 1024ULL) {
        error_out = "Mod manifest is too large.";
        return m;
    }
    json::Value root;
    std::string perr;
    if (!json::Parse(text, root, perr) || !root.IsObject()) {
        error_out = "Mod manifest is not valid JSON.";
        return m;
    }
    auto str = [&](const char* key) -> std::string {
        const json::Value* v = root.Find(key);
        return (v != nullptr && v->IsString()) ? v->string_val : std::string();
    };
    const std::string jname = str("name");
    if (!jname.empty()) m.name = jname;
    m.version = str("version");
    m.author = str("author");
    m.description = str("description");
    m.source_url = str("source");
    m.readme = str("readme");
    m.preview = str("preview");
    if (const json::Value* conflicts = root.Find("conflicts"); conflicts != nullptr && conflicts->IsArray()) {
        for (const auto& c : conflicts->array_val) {
            if (c.IsString() && !c.string_val.empty()) m.conflicts.push_back(c.string_val);
        }
    }
    m.has_manifest = true;
    m.manifest_path = mp;
    return m;
}

bool LoadModReadme(const ModManifest& manifest,
                   const std::filesystem::path& mod_path,
                   bool is_dir,
                   const std::filesystem::path& mods_dir,
                   std::string& text_out,
                   std::filesystem::path& resolved_out) {
    text_out.clear();
    resolved_out.clear();
    std::filesystem::path file;
    if (!manifest.readme.empty()) {
        file = ResolveInsideMod(manifest, manifest.readme, mod_path, is_dir, mods_dir);
    }
    if (file.empty() && is_dir) file = FindReadmeInDir(mod_path);
    if (file.empty()) return false;
    std::ifstream ifs(file, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::string data((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    constexpr std::size_t kMaxReadme = 64 * 1024;
    if (data.size() > kMaxReadme) {
        data.resize(kMaxReadme);
        data += "\n\n[readme truncated]";
    }
    text_out = std::move(data);
    resolved_out = file;
    return true;
}

bool ResolveModPreviewPath(const ModManifest& manifest,
                           const std::filesystem::path& mod_path,
                           bool is_dir,
                           const std::filesystem::path& mods_dir,
                           std::filesystem::path& out_path) {
    out_path.clear();
    if (!manifest.preview.empty()) {
        out_path = ResolveInsideMod(manifest, manifest.preview, mod_path, is_dir, mods_dir);
        return !out_path.empty();
    }
    if (!is_dir) return false;
    static const char* const kPreviews[] = {"preview.bmp", "banner.bmp", "preview.png", "preview.jpg", "preview.webp"};
    for (const char* n : kPreviews) {
        std::error_code ec;
        const std::filesystem::path p = mod_path / n;
        if (std::filesystem::is_regular_file(p, ec) && !ec) {
            out_path = p;
            return true;
        }
    }
    return false;
}

std::vector<ModPack> LoadModPacks(const std::filesystem::path& path, std::string& error_out) {
    std::vector<ModPack> out;
    error_out.clear();
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return out;
    std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (text.size() > 256ULL * 1024ULL) {
        error_out = "Packs file is too large.";
        return out;
    }
    json::Value root;
    std::string perr;
    if (!json::Parse(text, root, perr) || !root.IsObject()) {
        error_out = "Packs file is not valid JSON.";
        return out;
    }
    const json::Value* packs = root.Find("packs");
    if (packs == nullptr || !packs->IsArray()) {
        error_out = "Packs file has no packs array.";
        return out;
    }
    std::set<std::string> seen_ids;
    for (const auto& pv : packs->array_val) {
        if (!pv.IsObject()) continue;
        ModPack p;
        const json::Value* id = pv.Find("id");
        const json::Value* name = pv.Find("name");
        const json::Value* mods = pv.Find("mods");
        if (id == nullptr || !id->IsString() || id->string_val.empty()) continue;
        p.id = id->string_val;
        const std::string id_low = Lower(p.id);
        if (!seen_ids.insert(id_low).second) continue;
        p.name = (name != nullptr && name->IsString() && !name->string_val.empty()) ? name->string_val : p.id;
        if (mods != nullptr && mods->IsArray()) {
            for (const auto& mv : mods->array_val) {
                if (mv.IsString() && !mv.string_val.empty()) p.mods.push_back(mv.string_val);
            }
        }
        out.push_back(std::move(p));
    }
    return out;
}

bool ApplyModPack(const ModPack& pack,
                  const std::filesystem::path& mods_dir,
                  bool enable,
                  std::vector<std::string>& changed_out,
                  std::string& error_out) {
    changed_out.clear();
    error_out.clear();
    if (mods_dir.empty()) {
        error_out = "Mods folder is empty.";
        return false;
    }
    std::vector<std::string> missing;
    for (const auto& wanted : pack.mods) {
        const std::string want = Lower(StripDisabledSuffix(wanted));
        const auto mods = ListCompatMods(mods_dir);
        bool found = false;
        for (const auto& m : mods) {
            if (Lower(StripDisabledSuffix(m.name)) == want || Lower(StripDisabledSuffix(m.file_name)) == want ||
                Lower(m.name) == Lower(wanted) || Lower(m.file_name) == Lower(wanted)) {
                found = true;
                if (m.enabled != enable) {
                    std::string terr;
                    if (ToggleCompatMod(m, enable, terr)) {
                        changed_out.push_back(m.name);
                    } else {
                        error_out = terr;
                    }
                }
                break;
            }
        }
        if (!found) missing.push_back(wanted);
    }
    std::string sync_err;
    SyncLoadOrderWithMods(mods_dir, sync_err);
    if (error_out.empty() && !sync_err.empty()) error_out = sync_err;
    if (!missing.empty() && error_out.empty()) {
        std::string list;
        for (const auto& n : missing) {
            if (!list.empty()) list += ", ";
            list += n;
        }
        error_out = "Not installed: " + list;
    }
    return error_out.empty();
}

std::vector<std::string> LoadLoadOrder(const std::filesystem::path& mods_dir) {
    if (mods_dir.empty()) return {};
    return ReadOrderFile(mods_dir);
}

bool SyncLoadOrderWithMods(const std::filesystem::path& mods_dir, std::string& error_out) {
    error_out.clear();
    if (mods_dir.empty()) {
        error_out = "Mods folder is empty.";
        return false;
    }
    const auto mods = ListCompatMods(mods_dir);
    std::set<std::string> enabled;
    std::vector<std::pair<std::string, std::string>> enabled_list;  // lower -> file_name
    for (const auto& m : mods) {
        if (!m.enabled) continue;
        if (!m.is_dir) {
            const std::string ext = ExtensionLower(m.file_name);
            if (ext != ".dll" && ext != ".asi") continue;
        } else {
            // A folder mod only takes a load-order slot when it carries a plugin binary.
            bool has_binary = false;
            std::error_code dec;
            for (const auto& sub : std::filesystem::recursive_directory_iterator(
                     m.full_path, std::filesystem::directory_options::skip_permission_denied, dec)) {
                if (dec) break;
                if (!sub.is_regular_file(dec)) continue;
                const std::string ext = ExtensionLower(sub.path().filename().string());
                if (ext == ".dll" || ext == ".asi") {
                    has_binary = true;
                    break;
                }
            }
            if (!has_binary) continue;
        }
        const std::string name = StripDisabledSuffix(m.file_name);
        enabled.insert(Lower(name));
        enabled_list.emplace_back(Lower(name), name);
    }
    std::vector<std::string> order;
    std::set<std::string> used;
    for (const auto& entry : ReadOrderFile(mods_dir)) {
        const std::string name = StripDisabledSuffix(entry);
        const std::string low = Lower(name);
        if (enabled.count(low) && used.insert(low).second) order.push_back(name);
    }
    std::sort(enabled_list.begin(), enabled_list.end());
    for (const auto& [low, name] : enabled_list) {
        if (used.insert(low).second) order.push_back(name);
    }
    std::string text;
    for (const auto& n : order) text += n + "\n";
    return AtomicWriteFile(mods_dir / "load-order.txt", text, error_out);
}

int LoadOrderIndex(const std::filesystem::path& mods_dir, std::string_view file_name) {
    if (mods_dir.empty()) return -1;
    const std::string want = Lower(StripDisabledSuffix(std::string(file_name)));
    const auto order = ReadOrderFile(mods_dir);
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (Lower(StripDisabledSuffix(order[i])) == want) return static_cast<int>(i);
    }
    return -1;
}

std::vector<ModConflict> DetectModConflicts(const std::filesystem::path& mods_dir) {
    std::vector<ModConflict> conflicts;
    if (mods_dir.empty()) return conflicts;
    const auto mods = ListCompatMods(mods_dir);
    struct Entry {
        std::string file_name;
        std::string name;
        std::string display;
        ModManifest manifest;
    };
    std::vector<Entry> entries;
    for (const auto& m : mods) {
        if (!m.enabled) continue;
        std::string ignored;
        ModManifest manifest = LoadModManifest(m.full_path, m.is_dir, mods_dir, ignored);
        std::string display = manifest.has_manifest ? manifest.name : m.name;
        if (display.empty()) display = m.name;
        entries.push_back({m.file_name, m.name, display, std::move(manifest)});
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        for (std::size_t j = i + 1; j < entries.size(); ++j) {
            const auto& a = entries[i];
            const auto& b = entries[j];
            if (Lower(a.display) == Lower(b.display) || Lower(a.name) == Lower(b.name)) {
                conflicts.push_back({a.file_name, b.file_name, "duplicate mod name"});
                continue;
            }
            auto declared = [&](const Entry& from, const Entry& to) {
                for (const auto& c : from.manifest.conflicts) {
                    const std::string cl = Lower(c);
                    if (cl == Lower(to.display) || cl == Lower(to.name) || cl == Lower(to.file_name)) return true;
                }
                return false;
            };
            if (declared(a, b) || declared(b, a)) {
                conflicts.push_back({a.file_name, b.file_name, "declared conflict"});
            }
        }
    }
    return conflicts;
}

int CompareModVersions(std::string_view a, std::string_view b) {
    auto next_part = [](std::string_view s, std::size_t& pos) -> long long {
        while (pos < s.size() && !std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        long long v = 0;
        while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
            v = v * 10 + (s[pos] - '0');
            ++pos;
        }
        return v;
    };
    std::size_t pa = 0, pb = 0;
    while (pa < a.size() || pb < b.size()) {
        const bool has_a = pa < a.size();
        const bool has_b = pb < b.size();
        const long long va = has_a ? next_part(a, pa) : 0;
        const long long vb = has_b ? next_part(b, pb) : 0;
        if (va != vb) return va < vb ? -1 : 1;
        if (!has_a && !has_b) break;
    }
    return 0;
}

bool ParseModUpdateJson(std::string_view text, ModUpdateInfo& out, std::string& error_out) {
    out = ModUpdateInfo{};
    error_out.clear();
    json::Value root;
    std::string perr;
    if (!json::Parse(text, root, perr) || !root.IsObject()) {
        error_out = "Update source is not valid JSON.";
        return false;
    }
    auto str = [&](const char* key) -> std::string {
        const json::Value* v = root.Find(key);
        return (v != nullptr && v->IsString()) ? v->string_val : std::string();
    };
    ModUpdateInfo parsed;
    parsed.version = str("version");
    parsed.download_url = str("url");
    parsed.sha256 = Lower(str("sha256"));
    parsed.notes = str("notes");
    if (parsed.version.empty()) {
        error_out = "Update source has no version.";
        return false;
    }
    if (parsed.download_url.rfind("https://", 0) != 0) {
        error_out = "Update download url must be https.";
        return false;
    }
    if (!IsHex64(parsed.sha256)) {
        error_out = "Update source needs a 64-character sha256.";
        return false;
    }
    out = std::move(parsed);
    return true;
}

ModUpdateCheck CheckModUpdate(const ModManifest& manifest, bool offline, bool allow_network) {
    ModUpdateCheck res;
    if (manifest.source_url.empty()) {
        res.state = ModUpdateState::kNotConfigured;
        res.detail = "No update source declared in the mod manifest.";
        return res;
    }
    if (manifest.source_url.rfind("https://", 0) != 0) {
        res.state = ModUpdateState::kError;
        res.detail = "Update source must be an https URL.";
        return res;
    }
    if (offline) {
        res.state = ModUpdateState::kSkippedOffline;
        res.detail = "Offline mode is on; update check skipped.";
        return res;
    }
    if (!allow_network) {
        res.state = ModUpdateState::kSkippedOffline;
        res.detail = "Update checks are opt-in; not checked.";
        return res;
    }
#if defined(_WIN32)
    std::vector<std::uint8_t> body;
    std::string herr;
    if (!HttpGetHttps(manifest.source_url, body, herr)) {
        res.state = ModUpdateState::kError;
        res.detail = "Update check failed: " + herr;
        return res;
    }
    std::string perr;
    if (!ParseModUpdateJson(std::string_view(reinterpret_cast<const char*>(body.data()), body.size()), res.info, perr)) {
        res.state = ModUpdateState::kError;
        res.detail = perr;
        return res;
    }
    if (!manifest.version.empty() && CompareModVersions(manifest.version, res.info.version) >= 0) {
        res.state = ModUpdateState::kUpToDate;
        res.detail = "Installed " + manifest.version + " is current (source has " + res.info.version + ").";
        return res;
    }
    res.state = ModUpdateState::kUpdateAvailable;
    res.detail = "Update available: " + (manifest.version.empty() ? std::string("older") : manifest.version) + " -> " +
                 res.info.version;
    return res;
#else
    res.state = ModUpdateState::kError;
    res.detail = "Mod update checks are only supported on Windows.";
    return res;
#endif
}

bool StageModUpdate(const ModManifest& manifest,
                    const std::filesystem::path& mod_path,
                    bool is_dir,
                    const std::filesystem::path& mods_dir,
                    const ModUpdateInfo& info,
                    std::string& error_out) {
    (void)manifest;
    error_out.clear();
    if (info.download_url.rfind("https://", 0) != 0 || !IsHex64(info.sha256)) {
        error_out = "Update info needs an https url and a 64-character sha256.";
        return false;
    }
    if (mods_dir.empty() || mod_path.empty() || !InsideModsDir(mods_dir, mod_path)) {
        error_out = "Mod path is outside the mods folder.";
        return false;
    }
#if defined(_WIN32)
    std::vector<std::uint8_t> body;
    if (!HttpGetHttps(info.download_url, body, error_out)) return false;
    const std::string got = ComputeSha256Hex(body);
    if (Lower(got) != Lower(info.sha256)) {
        error_out = "SHA-256 mismatch: update was discarded.";
        return false;
    }
    std::error_code ec;
    const std::filesystem::path disabled_dir = mods_dir / "disabled";
    std::filesystem::create_directories(disabled_dir, ec);
    if (ec) {
        error_out = "Could not create the disabled folder: " + ec.message();
        return false;
    }
    // Preserve the extension so InstallModFile picks the right path.
    std::string dl_ext = ExtensionLower(info.download_url);
    const std::size_t q = dl_ext.find_first_of("?#");
    if (q != std::string::npos) dl_ext.resize(q);
    if (dl_ext != ".zip" && dl_ext != ".dll" && dl_ext != ".asi") dl_ext = is_dir ? ".zip" : ExtensionLower(mod_path.filename().string());
    if (dl_ext != ".zip" && dl_ext != ".dll" && dl_ext != ".asi") dl_ext = ".zip";
    const std::filesystem::path tmp = mods_dir / (".lilith_update_tmp" + dl_ext);
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            error_out = "Could not write the update temp file.";
            return false;
        }
        ofs.write(reinterpret_cast<const char*>(body.data()), static_cast<std::streamsize>(body.size()));
        if (!ofs) {
            std::filesystem::remove(tmp, ec);
            error_out = "Could not write the update temp file.";
            return false;
        }
    }
    // Stage the installed mod in mods/disabled/ before the swap.
    const std::string old_name = mod_path.filename().string();
    const std::filesystem::path backup = disabled_dir / (old_name + ".old");
    std::filesystem::remove_all(backup, ec);
    std::filesystem::rename(mod_path, backup, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        error_out = "Could not stage the installed mod in disabled/: " + ec.message();
        return false;
    }
    const ModInstallOutcome inst = InstallModFile(tmp, mods_dir);
    std::filesystem::remove(tmp, ec);
    if (!inst.ok) {
        std::filesystem::rename(backup, mod_path, ec);
        error_out = "Update install failed, previous mod restored: " + inst.error;
        return false;
    }
    std::string sync_err;
    SyncLoadOrderWithMods(mods_dir, sync_err);
    if (!sync_err.empty()) {
        error_out = sync_err;
        return false;
    }
    return true;
#else
    (void)mod_path;
    (void)is_dir;
    (void)info;
    error_out = "Mod updates are only supported on Windows.";
    return false;
#endif
}

ModTidyPlan PlanModTidy(const std::filesystem::path& mods_dir) {
    ModTidyPlan plan;
    std::error_code ec;
    if (mods_dir.empty() || !std::filesystem::exists(mods_dir, ec) || !std::filesystem::is_directory(mods_dir, ec)) {
        return plan;
    }
    auto add_item = [&](const std::filesystem::path& p, const std::string& reason) {
        ModTidyItem it;
        it.path = p;
        it.bytes = DirBytes(p);
        it.reason = reason;
        plan.total_bytes += it.bytes;
        plan.items.push_back(std::move(it));
    };
    std::set<std::string> root_names;
    for (const auto& ent : std::filesystem::directory_iterator(mods_dir, ec)) {
        if (ec) break;
        root_names.insert(Lower(ent.path().filename().string()));
    }
    for (const auto& ent : std::filesystem::directory_iterator(mods_dir, ec)) {
        if (ec) break;
        const std::string fname = ent.path().filename().string();
        const std::string low = Lower(fname);
        const bool is_dir = ent.is_directory(ec);
        if (is_dir && low == "disabled") {
            for (const auto& old : std::filesystem::directory_iterator(ent.path(), ec)) {
                if (ec) break;
                add_item(old.path(), "unused backup in disabled/");
            }
            continue;
        }
        if (low.rfind(".lilith_", 0) == 0 || (low.size() >= 4 && low.compare(low.size() - 4, 4, ".tmp") == 0) ||
            (low.size() >= 9 && low.compare(low.size() - 9, 9, ".download") == 0) ||
            (low.size() >= 5 && low.compare(low.size() - 5, 5, ".part") == 0)) {
            add_item(ent.path(), "temporary file");
            continue;
        }
        const std::string mod_ext = ExtensionLower(fname);
        if (!is_dir && low.size() > 9 && low.compare(low.size() - 9, 9, ".mod.json") == 0) {
            const std::string base = fname.substr(0, fname.size() - 9);
            const std::string base_low = Lower(base);
            if (!root_names.count(base_low) && !root_names.count(base_low + ".disabled")) {
                add_item(ent.path(), "orphan manifest sidecar");
            }
            continue;
        }
        if (is_dir) {
            bool has_mod_file = false;
            std::error_code dec;
            bool any_entry = false;
            for (const auto& sub : std::filesystem::recursive_directory_iterator(ent.path(),
                                                                                std::filesystem::directory_options::skip_permission_denied, dec)) {
                any_entry = true;
                if (sub.is_regular_file(dec)) {
                    const std::string ext = ExtensionLower(sub.path().filename().string());
                    if (ext == ".dll" || ext == ".asi" || ext == ".ini" || ext == ".json" || ext == ".lua" || ext == ".xml" ||
                        ext == ".txt" || ext == ".md" || ext == ".toml" || ext == ".yaml" || ext == ".yml" || ext == ".cfg") {
                        has_mod_file = true;
                        break;
                    }
                }
            }
            if (!any_entry && !dec) {
                add_item(ent.path(), "empty folder");
            } else if (!has_mod_file) {
                add_item(ent.path(), "folder without mod files");
            }
            continue;
        }
        (void)mod_ext;
    }
    return plan;
}

bool MoveModTidy(const ModTidyPlan& plan,
                 const std::filesystem::path& mods_dir,
                 const std::filesystem::path& backup_root,
                 std::filesystem::path& moved_to_out,
                 std::uint64_t& bytes_out,
                 std::string& error_out) {
    moved_to_out.clear();
    bytes_out = 0;
    error_out.clear();
    if (plan.items.empty()) return true;
    if (mods_dir.empty() || backup_root.empty()) {
        error_out = "Mods folder or backup folder is empty.";
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(backup_root, ec);
    if (ec) {
        error_out = "Could not create the backup folder: " + ec.message();
        return false;
    }
    for (const auto& item : plan.items) {
        std::error_code fec;
        if (!std::filesystem::exists(item.path, fec) || fec) continue;
        std::filesystem::path rel = std::filesystem::relative(item.path, mods_dir, fec);
        if (fec || rel.empty()) rel = item.path.filename();
        std::filesystem::path dst = backup_root / rel;
        std::filesystem::create_directories(dst.parent_path(), fec);
        if (std::filesystem::exists(dst, fec)) {
            int suffix = 1;
            std::filesystem::path base = dst;
            while (std::filesystem::exists(dst, fec)) {
                dst = base.string() + "." + std::to_string(suffix++);
            }
        }
        std::filesystem::rename(item.path, dst, fec);
        if (fec) {
            error_out = "Could not move " + item.path.filename().string() + ": " + fec.message();
            return false;
        }
        bytes_out += item.bytes;
    }
    moved_to_out = backup_root;
    return true;
}

}  // namespace lilith
