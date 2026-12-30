// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_mods.hpp"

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

}  // namespace lilith
