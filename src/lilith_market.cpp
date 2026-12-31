// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_market.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

#include "lilith_compat_ini.hpp"
#include "lilith_json.hpp"
#include "lilith_multiplayer.hpp"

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

std::string LowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string TrimAscii(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

bool StartsWith(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWithI(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    return LowerAscii(s.substr(s.size() - suffix.size())) == LowerAscii(suffix);
}

bool IsHex64(std::string_view s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

std::string FileExtLower(const std::string& name) {
    const std::size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return std::string();
    return LowerAscii(name.substr(dot));
}

std::string FileExtLowerUrl(const std::string& url) {
    std::string clean = url;
    const std::size_t cut = clean.find_first_of("?#");
    if (cut != std::string::npos) clean.resize(cut);
    const std::size_t slash = clean.find_last_of('/');
    if (slash != std::string::npos) clean = clean.substr(slash + 1);
    return FileExtLower(clean);
}

std::string DecodeHtmlEntities(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size();) {
        if (in[i] != '&') {
            out.push_back(in[i++]);
            continue;
        }
        const std::size_t semi = in.find(';', i);
        if (semi == std::string_view::npos || semi - i > 12) {
            out.push_back(in[i++]);
            continue;
        }
        const std::string_view ent = in.substr(i + 1, semi - i - 1);
        bool consumed = true;
        if (ent == "amp") out.push_back('&');
        else if (ent == "lt") out.push_back('<');
        else if (ent == "gt") out.push_back('>');
        else if (ent == "quot") out.push_back('"');
        else if (ent == "apos" || ent == "#39" || ent == "#039") out.push_back('\'');
        else if (ent == "nbsp") out.push_back(' ');
        else if (ent.size() >= 2 && ent[0] == '#') {
            unsigned long code = 0;
            const bool hex = ent[1] == 'x' || ent[1] == 'X';
            const std::string_view digits = ent.substr(hex ? 2 : 1);
            bool ok = !digits.empty();
            for (char c : digits) {
                if (hex) {
                    if (!std::isxdigit(static_cast<unsigned char>(c))) { ok = false; break; }
                    code = code * 16 + static_cast<unsigned long>(std::isdigit(static_cast<unsigned char>(c))
                                                                     ? c - '0'
                                                                     : (std::tolower(static_cast<unsigned char>(c)) - 'a' + 10));
                } else {
                    if (!std::isdigit(static_cast<unsigned char>(c))) { ok = false; break; }
                    code = code * 10 + static_cast<unsigned long>(c - '0');
                }
                if (code > 0x10FFFF) { ok = false; break; }
            }
            if (!ok || code == 0) {
                consumed = false;
            } else if (code < 0x80) {
                out.push_back(static_cast<char>(code));
            } else if (code < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else if (code < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (code >> 18)));
                out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
            if (!consumed) {
                out.push_back(in[i++]);
                continue;
            }
        } else {
            consumed = false;
        }
        if (!consumed) {
            out.push_back(in[i++]);
            continue;
        }
        i = semi + 1;
    }
    return out;
}

std::string CleanHtmlText(std::string_view raw) {
    std::string text;
    bool in_tag = false;
    for (char c : raw) {
        if (c == '<') { in_tag = true; continue; }
        if (c == '>') { in_tag = false; text.push_back(' '); continue; }
        if (!in_tag) text.push_back(c);
    }
    return TrimAscii(DecodeHtmlEntities(text));
}

// Captures the text between `open_marker` and the next `close_marker`.
bool TextAfter(std::string_view hay, std::string_view open_marker, std::string_view close_marker, std::string& out) {
    const std::size_t p = hay.find(open_marker);
    if (p == std::string_view::npos) return false;
    const std::size_t start = p + open_marker.size();
    const std::size_t end = hay.find(close_marker, start);
    if (end == std::string_view::npos) return false;
    out = CleanHtmlText(hay.substr(start, end - start));
    return !out.empty();
}

std::string JsonString(const json::Value& obj, const char* key) {
    if (!obj.IsObject()) return std::string();
    const json::Value* v = obj.Find(key);
    return (v != nullptr && v->IsString()) ? v->string_val : std::string();
}

std::uint64_t JsonU64(const json::Value& obj, const char* key, std::uint64_t fallback = 0) {
    if (!obj.IsObject()) return fallback;
    const json::Value* v = obj.Find(key);
    if (v == nullptr) return fallback;
    if (v->IsInt()) return v->int_val > 0 ? static_cast<std::uint64_t>(v->int_val) : 0ULL;
    if (v->type == json::Type::kDouble) return v->double_val > 0.0 ? static_cast<std::uint64_t>(v->double_val) : 0ULL;
    if (v->IsString()) {
        try {
            return static_cast<std::uint64_t>(std::stoull(v->string_val));
        } catch (...) {
            return fallback;
        }
    }
    return fallback;
}

std::string JsonIdString(const json::Value& obj, const char* key) {
    if (!obj.IsObject()) return std::string();
    const json::Value* v = obj.Find(key);
    if (v == nullptr) return std::string();
    if (v->IsString()) return v->string_val;
    if (v->IsInt()) return std::to_string(v->int_val);
    return std::string();
}

std::string MakeSourceId(const std::string& url) {
    const std::string low = LowerAscii(url);
    if (low.find("gta6-mods.fr") != std::string::npos) return "gta6-mods-fr";
    if (low.find("gta6modding.net") != std::string::npos) return "gta6modding";
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : low) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[24];
    std::snprintf(buf, sizeof(buf), "src-%016llx", static_cast<unsigned long long>(h));
    return buf;
}

std::string SourceDisplayName(const std::string& url) {
    const std::string rest = StartsWith(url, "https://") ? url.substr(8) : url;
    const std::size_t slash = rest.find('/');
    return slash == std::string::npos ? rest : rest.substr(0, slash);
}

void SplitUserSourceTokens(std::string_view text, std::vector<std::string>& out) {
    std::string cur;
    auto flush = [&]() {
        const std::string t = TrimAscii(cur);
        cur.clear();
        if (!t.empty()) out.push_back(t);
    };
    for (char c : text) {
        if (c == '\n' || c == '\r' || c == ';' || c == ',' || c == ' ' || c == '\t') {
            flush();
        } else {
            cur.push_back(c);
        }
    }
    flush();
}

std::string MarketStateKey(const MarketMod& mod) {
    if (!mod.id.empty() && !mod.source_id.empty()) return mod.source_id + ":" + mod.id;
    if (!mod.id.empty()) return mod.id;
    return LowerAscii(mod.name);
}

std::string StripLeadingV(std::string v) {
    while (!v.empty() && (v.front() == 'v' || v.front() == 'V')) v.erase(v.begin());
    return v;
}

std::filesystem::path MarketStatePath(const std::filesystem::path& mods_dir) {
    return mods_dir / "market-state.json";
}

#if defined(_WIN32)
std::wstring Widen(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

bool RunTarExtract(const std::filesystem::path& zip_path, const std::filesystem::path& out_dir) {
    std::wstring cmd = L"tar.exe -xf \"";
    cmd += zip_path.wstring();
    cmd += L"\" -C \"";
    cmd += out_dir.wstring();
    cmd += L"\"";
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
    const DWORD wait = WaitForSingleObject(pi.hProcess, 60000);
    if (wait == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 1);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return wait != WAIT_TIMEOUT && code == 0;
}
#endif

bool WriteBytesFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    if (!bytes.empty()) {
        ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    return static_cast<bool>(ofs);
}

void RecordState(MarketState& state, const std::string& key, const std::string& version, const std::string& sha256,
                 const std::string& name, const std::string& source, const std::string& page_url,
                 const std::vector<std::string>& files, const std::filesystem::path& mods_dir,
                 MarketState* state_inout) {
    MarketInstalledRecord rec;
    rec.version = version;
    rec.sha256 = sha256;
    rec.name = name;
    rec.source = source;
    rec.page_url = page_url;
    rec.files = files;
    state[key] = rec;
    if (state_inout != nullptr) *state_inout = state;
    std::string ignored;
    SaveMarketState(mods_dir, state, ignored);
}

MarketInstallResult InstallRecommendedArchive(const std::filesystem::path& src_file,
                                              const RecommendedMod& rec,
                                              const RecommendedLatest& latest,
                                              const std::filesystem::path& mods_dir,
                                              MarketState* state_inout) {
    MarketInstallResult res;
    std::error_code ec;
    std::filesystem::create_directories(mods_dir, ec);
    if (ec) {
        res.detail = "Could not create mods folder: " + ec.message();
        return res;
    }
    bool hash_ok = false;
    const std::string got = LowerAscii(ComputeFileSha256Hex(src_file, hash_ok));
    const std::string want = LowerAscii(latest.sha256);
    if (IsHex64(want) && (!hash_ok || got != want)) {
        res.detail = "SHA-256 mismatch: the file is not the expected release (got " + got.substr(0, 16) + "...).";
        return res;
    }
    const std::string ext = FileExtLower(src_file.filename().string());
    ModInstallOutcome inst;
    if (ext == ".zip") {
        inst = InstallArchiveFlatDlls(src_file, mods_dir);
    } else if (ext == ".dll" || ext == ".asi") {
        inst = InstallModFile(src_file, mods_dir);
    } else {
        res.detail = "Unsupported mod file type: " + ext + ". Use .zip, .dll or .asi.";
        return res;
    }
    if (!inst.ok) {
        res.detail = inst.error.empty() ? "The mod could not be installed." : inst.error;
        return res;
    }
    std::string sync_err;
    SyncLoadOrderWithMods(mods_dir, sync_err);
    MarketState state = LoadMarketState(mods_dir);
    RecordState(state, "rec:" + rec.id, latest.version.empty() ? std::string() : latest.version,
                hash_ok ? got : std::string(), rec.name, rec.source_label, rec.page_url, inst.installed, mods_dir,
                state_inout);
    res.status = MarketInstallStatus::kOk;
    res.files = inst.installed;
    res.detail = rec.name + (latest.version.empty() ? std::string() : " " + latest.version) + " installed.";
    return res;
}

}  // namespace

// --- Sources -----------------------------------------------------------------

std::vector<MarketSource> ParseUserSources(std::string_view text, std::string& error_out) {
    error_out.clear();
    std::vector<MarketSource> out;
    std::set<std::string> seen;
    std::vector<std::string> tokens;
    SplitUserSourceTokens(text, tokens);
    for (const std::string& raw : tokens) {
        if (!StartsWith(raw, "https://") || raw.size() <= 8) {
            if (error_out.empty()) error_out = "Only https:// source URLs are accepted: " + raw;
            continue;
        }
        const std::string low = LowerAscii(raw);
        if (!seen.insert(low).second) continue;
        MarketSource src;
        src.url = raw;
        src.id = MakeSourceId(raw);
        src.name = SourceDisplayName(raw);
        src.builtin = false;
        out.push_back(std::move(src));
    }
    return out;
}

std::string JoinUserSources(const std::vector<MarketSource>& sources) {
    std::string out;
    for (const auto& s : sources) {
        if (s.builtin) continue;
        if (!out.empty()) out += "\n";
        out += s.url;
    }
    return out;
}

std::vector<MarketSource> BuiltinMarketSources() {
    std::vector<MarketSource> out;
    out.push_back({"gta6-mods-fr", "gta6-mods.fr", "https://gta6-mods.fr/en/mods/", true});
    out.push_back({"gta6modding", "gta6modding.net", "https://gta6modding.net/en/mods", true});
    return out;
}

// --- Parsers -----------------------------------------------------------------

bool ParseMarketIndex(std::string_view json_text,
                      const MarketSource& source,
                      std::vector<MarketMod>& out,
                      std::string& error_out) {
    error_out.clear();
    json::Value root;
    std::string perr;
    if (!json::Parse(json_text, root, perr) || !root.IsObject()) {
        error_out = "Source is not a valid mod index JSON file.";
        return false;
    }
    const std::string schema = JsonString(root, "schema");
    if (!schema.empty() && schema != "lilith.mod-index/1") {
        error_out = "Unsupported mod index schema: " + schema;
        return false;
    }
    const json::Value* mods = root.Find("mods");
    if (mods == nullptr || !mods->IsArray()) {
        error_out = "Mod index has no mods array.";
        return false;
    }
    const std::string index_name = JsonString(root, "name");
    std::size_t skipped = 0;
    for (const auto& mv : mods->array_val) {
        if (!mv.IsObject()) { ++skipped; continue; }
        MarketMod m;
        m.id = JsonIdString(mv, "id");
        m.name = JsonString(mv, "name");
        if (m.id.empty() && m.name.empty()) { ++skipped; continue; }
        if (m.name.empty()) m.name = m.id;
        if (m.id.empty()) m.id = LowerAscii(m.name);
        for (char& c : m.id) {
            if (std::isspace(static_cast<unsigned char>(c))) c = '-';
        }
        m.version = StripLeadingV(TrimAscii(JsonString(mv, "version")));
        m.author = JsonString(mv, "author");
        m.summary = JsonString(mv, "summary");
        m.page_url = JsonString(mv, "page_url");
        m.download_url = JsonString(mv, "download_url");
        m.sha256 = LowerAscii(JsonString(mv, "sha256"));
        m.file_name = JsonString(mv, "file_name");
        m.source_id = source.id;
        m.source_name = index_name.empty() ? source.name : index_name;
        if (!m.page_url.empty() && !StartsWith(m.page_url, "https://")) { ++skipped; continue; }
        if (!m.download_url.empty()) {
            if (!StartsWith(m.download_url, "https://") || !IsHex64(m.sha256)) { ++skipped; continue; }
        } else {
            m.needs_browser = true;
        }
        out.push_back(std::move(m));
    }
    if (out.empty()) {
        error_out = skipped > 0 ? "Mod index has no valid entries." : "Mod index has no mods.";
        return false;
    }
    return true;
}

std::vector<MarketMod> ParseGta6ModsFrListing(std::string_view html, const MarketSource& source, int page) {
    std::vector<MarketMod> out;
    std::set<std::string> seen;
    static const char* const kItem = "jet-listing-grid__item";
    std::size_t pos = 0;
    while ((pos = html.find(kItem, pos)) != std::string_view::npos) {
        const std::size_t next = html.find(kItem, pos + 24);
        const std::string_view card = html.substr(pos, next == std::string_view::npos ? std::string_view::npos : next - pos);
        pos = (next == std::string_view::npos) ? html.size() : next;
        MarketMod m;
        const std::size_t idpos = card.find("jet-listing-dynamic-post-");
        if (idpos != std::string_view::npos) {
            std::size_t p = idpos + 25;
            while (p < card.size() && std::isdigit(static_cast<unsigned char>(card[p]))) {
                m.id.push_back(card[p]);
                ++p;
            }
        }
        if (m.id.empty() || !seen.insert(m.id).second) continue;
        // First link to a mod page (skip profiles, categories and the archive).
        std::size_t h = 0;
        while ((h = card.find("href=\"https://gta6-mods.fr/", h)) != std::string_view::npos) {
            const std::size_t start = h + 6;
            const std::size_t end = card.find('"', start);
            if (end == std::string_view::npos) break;
            const std::string href(card.substr(start, end - start));
            h = end;
            const std::string low = LowerAscii(href);
            if (low.find("/profile/") != std::string::npos || low.find("/categories/") != std::string::npos ||
                low.find("/mods/") != std::string::npos || low.find("/tag/") != std::string::npos) {
                continue;
            }
            m.page_url = href;
            break;
        }
        if (m.page_url.empty()) continue;
        const std::size_t title_pos = card.find("mod-title");
        if (title_pos != std::string_view::npos) {
            const std::size_t h3 = card.find("<h3", title_pos);
            const std::size_t gt = h3 == std::string_view::npos ? std::string_view::npos : card.find('>', h3);
            const std::size_t end = h3 == std::string_view::npos ? std::string_view::npos : card.find("</h3>", h3);
            if (gt != std::string_view::npos && end != std::string_view::npos) {
                m.name = CleanHtmlText(card.substr(gt + 1, end - gt - 1));
            }
        }
        if (m.name.empty()) {
            // Fall back to the slug in the page URL.
            std::string slug = m.page_url;
            const std::size_t slash = slug.find("/en/");
            if (slash != std::string::npos) slug = slug.substr(slash + 4);
            while (!slug.empty() && slug.back() == '/') slug.pop_back();
            m.name = slug;
        }
        const std::size_t ver_pos = card.find("mod-version");
        if (ver_pos != std::string_view::npos) {
            const std::size_t gt = card.find('>', ver_pos);
            const std::size_t div = gt == std::string_view::npos ? std::string_view::npos : card.find("elementor-heading-title", gt);
            const std::size_t dgt = div == std::string_view::npos ? std::string_view::npos : card.find('>', div);
            const std::size_t dend = dgt == std::string_view::npos ? std::string_view::npos : card.find('<', dgt + 1);
            if (dend != std::string_view::npos && dgt != std::string_view::npos) {
                m.version = StripLeadingV(TrimAscii(DecodeHtmlEntities(card.substr(dgt + 1, dend - dgt - 1))));
            }
        }
        std::size_t ap = 0;
        while ((ap = card.find("user-profile-link", ap)) != std::string_view::npos) {
            const std::size_t gt = card.find('>', ap + 17);
            const std::size_t end = gt == std::string_view::npos ? std::string_view::npos : card.find('<', gt);
            if (gt == std::string_view::npos || end == std::string_view::npos) break;
            const std::string author = CleanHtmlText(card.substr(gt + 1, end - gt - 1));
            if (!author.empty()) {
                m.author = author;
                break;
            }
            ap = end;
        }
        (void)page;
        m.source_id = source.id;
        m.source_name = source.name;
        m.needs_browser = true;
        out.push_back(std::move(m));
    }
    return out;
}

bool ParseGta6ModsFrModJson(std::string_view json_text, MarketMod& inout, std::string& error_out) {
    error_out.clear();
    json::Value root;
    std::string perr;
    if (!json::Parse(json_text, root, perr) || !root.IsObject()) {
        error_out = "Mod metadata is not valid JSON.";
        return false;
    }
    const std::string id = JsonIdString(root, "id");
    const std::string title = JsonString(root, "title");
    const std::string version = JsonString(root, "version");
    const std::string author = JsonString(root, "author");
    const std::string url = JsonString(root, "url");
    const std::string file_name = JsonString(root, "file_name");
    const std::uint64_t size = JsonU64(root, "file_size", 0);
    if (id.empty() && title.empty()) {
        error_out = "Mod metadata has no id or title.";
        return false;
    }
    if (!id.empty()) inout.id = id;
    if (!title.empty()) inout.name = title;
    if (!version.empty()) inout.version = StripLeadingV(version);
    if (!author.empty()) inout.author = author;
    if (!url.empty() && StartsWith(url, "https://")) inout.page_url = url;
    if (!file_name.empty()) inout.file_name = file_name;
    if (size > 0) inout.size_bytes = size;
    inout.needs_browser = true;
    return true;
}

std::vector<MarketMod> ParseGta6ModdingListing(std::string_view html, const MarketSource& source, int page) {
    std::vector<MarketMod> out;
    std::set<std::string> seen;
    static const char* const kAnchor = "g6m-mods-carte__lien";
    std::size_t pos = 0;
    while ((pos = html.find(kAnchor, pos)) != std::string_view::npos) {
        const std::size_t anchor_pos = pos;
        const std::size_t next = html.find(kAnchor, anchor_pos + 24);
        const std::string_view card = html.substr(anchor_pos, next == std::string_view::npos ? std::string_view::npos : next - anchor_pos);
        pos = (next == std::string_view::npos) ? html.size() : next;
        MarketMod m;
        // The anchor tag's href sits just before the class name.
        const std::size_t abs = html.rfind("href=\"", anchor_pos);
        if (abs == std::string_view::npos) continue;
        const std::size_t hstart = abs + 6;
        const std::size_t hend = html.find('"', hstart);
        if (hend == std::string_view::npos) continue;
        const std::string href_str(html.substr(hstart, hend - hstart));
        if (!StartsWith(href_str, "/en/mods/")) continue;
        std::string slug = href_str.substr(9);
        while (!slug.empty() && slug.back() == '/') slug.pop_back();
        // Title text after the anchor's `>`.
        const std::size_t gt = html.find('>', anchor_pos);
        const std::size_t close = gt == std::string_view::npos ? std::string_view::npos : html.find("</a>", gt);
        if (gt == std::string_view::npos || close == std::string_view::npos) continue;
        m.name = CleanHtmlText(html.substr(gt + 1, close - gt - 1));
        if (m.name.empty()) continue;
        m.page_url = std::string(kGta6ModdingBase) + href_str;
        m.source_id = source.id;
        m.source_name = source.name;
        m.needs_browser = true;
        std::string text;
        const std::size_t user_pos = card.find("g6m-role-username");
        if (user_pos != std::string_view::npos) {
            const std::size_t ugt = card.find('>', user_pos);
            const std::size_t uend = ugt == std::string_view::npos ? std::string_view::npos : card.find('<', ugt);
            if (ugt != std::string_view::npos && uend != std::string_view::npos) {
                m.author = CleanHtmlText(card.substr(ugt + 1, uend - ugt - 1));
            }
        }
        if (TextAfter(card, "g6m-mods-carte__resume\">", "</p>", text)) m.summary = text;
        if (TextAfter(card, "g6m-mods-carte__version\">", "</li>", text)) {
            m.version = StripLeadingV(TrimAscii(text));
        }
        const std::size_t modid = card.find("data-g6m-mod=\"");
        if (modid != std::string_view::npos) {
            std::size_t p = modid + 14;
            while (p < card.size() && std::isdigit(static_cast<unsigned char>(card[p]))) {
                m.id.push_back(card[p]);
                ++p;
            }
        }
        if (m.id.empty()) m.id = slug;
        if (!seen.insert(m.id).second) continue;
        (void)page;
        out.push_back(std::move(m));
    }
    return out;
}

bool ParseGta6ModdingModPage(std::string_view html, MarketMod& inout, std::string& error_out) {
    error_out.clear();
    const std::string low = LowerAscii(html);
    bool any = false;
    // SHA-256 checksum line.
    const std::size_t sha_pos = low.find("sha-256 checksum");
    if (sha_pos != std::string::npos) {
        std::size_t p = sha_pos;
        while (p < low.size()) {
            if (std::isxdigit(static_cast<unsigned char>(low[p]))) {
                std::size_t e = p;
                while (e < low.size() && std::isxdigit(static_cast<unsigned char>(low[e]))) ++e;
                if (e - p == 64) {
                    inout.sha256 = low.substr(p, 64);
                    any = true;
                    break;
                }
                p = e;
            } else {
                ++p;
            }
        }
    }
    // Version: "Version 0.8.0." (first "version <digit>" in the page text).
    std::size_t ver_pos = 0;
    while ((ver_pos = low.find("version ", ver_pos)) != std::string::npos) {
        std::size_t p = ver_pos + 8;
        while (p < low.size() && std::isspace(static_cast<unsigned char>(low[p]))) ++p;
        if (p < low.size() && std::isdigit(static_cast<unsigned char>(low[p]))) {
            std::string v;
            while (p < low.size()) {
                const char c = low[p];
                if (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '+' || c == '_') {
                    v.push_back(c);
                    ++p;
                } else {
                    break;
                }
            }
            while (!v.empty() && (v.back() == '.' || v.back() == '-')) v.pop_back();
            if (!v.empty()) {
                inout.version = v;
                any = true;
                break;
            }
        }
        ver_pos += 8;
    }
    // File name from the download file row.
    std::string fname;
    if (TextAfter(html, "font-semibold truncate\">", "</p>", fname) && fname.find('.') != std::string::npos) {
        inout.file_name = TrimAscii(fname);
        any = true;
    } else if (TextAfter(html, "g6m-scan__nom\">", "</span>", fname) && fname.find('.') != std::string::npos) {
        inout.file_name = TrimAscii(fname);
        any = true;
    }
    const bool needs = html.find("Log in to download") != std::string_view::npos ||
                       html.find("Members-only download") != std::string_view::npos ||
                       html.find("data-g6m-guest-cta") != std::string_view::npos;
    inout.needs_browser = needs || inout.download_url.empty();
    if (!any) {
        error_out = "Mod page has no version or checksum.";
        return false;
    }
    return true;
}

// --- GitHub releases ---------------------------------------------------------

bool ParseGitHubLatestRelease(std::string_view json_text, GitHubRelease& out, std::string& error_out) {
    error_out.clear();
    out = GitHubRelease{};
    json::Value root;
    std::string perr;
    if (!json::Parse(json_text, root, perr) || !root.IsObject()) {
        error_out = "Release data is not valid JSON.";
        return false;
    }
    out.tag = JsonString(root, "tag_name");
    out.version = StripLeadingV(TrimAscii(out.tag));
    if (out.version.empty()) {
        error_out = "Release has no tag.";
        return false;
    }
    const json::Value* assets = root.Find("assets");
    if (assets != nullptr && assets->IsArray()) {
        for (const auto& av : assets->array_val) {
            if (!av.IsObject()) continue;
            GitHubAsset a;
            a.name = JsonString(av, "name");
            a.url = JsonString(av, "browser_download_url");
            a.size = JsonU64(av, "size", 0);
            const std::string digest = LowerAscii(JsonString(av, "digest"));
            if (StartsWith(digest, "sha256:")) a.sha256 = digest.substr(7);
            out.assets.push_back(std::move(a));
        }
    }
    return true;
}

const GitHubAsset* PickWindowsZipAsset(const GitHubRelease& rel) {
    const GitHubAsset* best = nullptr;
    for (const auto& a : rel.assets) {
        if (!EndsWithI(a.name, ".zip")) continue;
        if (!StartsWith(a.url, "https://")) continue;
        const std::string low = LowerAscii(a.name);
        if (low.find("windows") != std::string::npos || low.find("win64") != std::string::npos ||
            low.find("win") != std::string::npos) {
            return &a;
        }
        if (best == nullptr) best = &a;
    }
    return best;
}

std::string ParseGitHubRepoFromUrl(std::string_view url) {
    std::string s(url);
    std::string rest;
    if (StartsWith(s, "https://github.com/")) rest = s.substr(19);
    else if (StartsWith(s, "http://github.com/")) rest = s.substr(18);
    else if (StartsWith(s, "github:")) rest = s.substr(7);
    else return std::string();
    const std::size_t cut = rest.find_first_of("?#");
    if (cut != std::string::npos) rest.resize(cut);
    std::vector<std::string> parts;
    std::string cur;
    for (char c : rest) {
        if (c == '/') {
            if (!cur.empty()) parts.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) parts.push_back(cur);
    if (parts.size() < 2) return std::string();
    std::string owner = parts[0];
    std::string repo = parts[1];
    if (!repo.empty() && repo.size() > 4 && EndsWithI(repo, ".git")) repo.resize(repo.size() - 4);
    for (char c : owner + repo) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.')) return std::string();
    }
    return owner + "/" + repo;
}

// --- Recommended mods --------------------------------------------------------

std::vector<RecommendedMod> RecommendedCompatibilityMods() {
    std::vector<RecommendedMod> out;
    {
        RecommendedMod m;
        m.id = "truekeys";
        m.name = "TrueKeys";
        m.description =
            "Native keyboard and mouse controls for Compatibility mode: keys send the game's own actions and prompts "
            "show key caps. Installs and updates from GitHub releases (SHA-256 verified).";
        m.source_label = "GitHub releases";
        m.page_url = "https://github.com/FiveNine/truekeys";
        out.push_back(std::move(m));
    }
    {
        RecommendedMod m;
        m.id = "native-controls";
        m.name = "Native Controls";
        m.description =
            "Keyboard and mouse controls built for GTA VI: native aim, menu mouse and key prompts. The site needs a "
            "free account login to download, so the launcher opens the page and installs the file from your Downloads "
            "folder after it is verified against the site's SHA-256.";
        m.source_label = "gta6modding.net";
        m.page_url = kNativeControlsPage;
        m.manual_note =
            "Download needs a free gta6modding.net login. Sign in on the page, download the zip, then press Install "
            "again and the launcher picks it up from your Downloads folder.";
        out.push_back(std::move(m));
    }
    return out;
}

const RecommendedMod* FindRecommendedMod(std::string_view id) {
    // Static storage so the returned pointer stays valid after the call.
    static const std::vector<RecommendedMod> recs = RecommendedCompatibilityMods();
    const std::string key = LowerAscii(id);
    for (const auto& r : recs) {
        if (LowerAscii(r.id) == key) return &r;
    }
    return nullptr;
}

std::string RecommendedIdForModName(std::string_view name) {
    const std::string low = LowerAscii(name);
    if (low.find("truekey") != std::string::npos) return "truekeys";
    if (low.find("native-control") != std::string::npos || low.find("nativecontrol") != std::string::npos ||
        low.find("native_control") != std::string::npos || low.find("native-controls") != std::string::npos) {
        return "native-controls";
    }
    return std::string();
}

// --- Installed state ---------------------------------------------------------

MarketState LoadMarketState(const std::filesystem::path& mods_dir) {
    MarketState state;
    if (mods_dir.empty()) return state;
    std::ifstream ifs(MarketStatePath(mods_dir), std::ios::binary);
    if (!ifs.is_open()) return state;
    std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (text.size() > 512ULL * 1024ULL) return state;
    json::Value root;
    std::string perr;
    if (!json::Parse(text, root, perr) || !root.IsObject()) return state;
    const json::Value* inst = root.Find("installed");
    if (inst == nullptr || !inst->IsObject()) return state;
    for (const auto& kv : inst->object_val) {
        if (!kv.second.IsObject()) continue;
        MarketInstalledRecord rec;
        rec.version = JsonString(kv.second, "version");
        rec.sha256 = JsonString(kv.second, "sha256");
        rec.name = JsonString(kv.second, "name");
        rec.source = JsonString(kv.second, "source");
        rec.page_url = JsonString(kv.second, "page_url");
        if (const json::Value* files = kv.second.Find("files"); files != nullptr && files->IsArray()) {
            for (const auto& f : files->array_val) {
                if (f.IsString() && !f.string_val.empty()) rec.files.push_back(f.string_val);
            }
        }
        state[kv.first] = std::move(rec);
    }
    return state;
}

bool SaveMarketState(const std::filesystem::path& mods_dir, const MarketState& state, std::string& error_out) {
    error_out.clear();
    if (mods_dir.empty()) {
        error_out = "Mods folder is empty.";
        return false;
    }
    json::Value root = json::Value::MakeObject();
    root.Set("schema", json::Value::MakeString("lilith.market-state/1"));
    json::Value inst = json::Value::MakeObject();
    for (const auto& [key, rec] : state) {
        json::Value obj = json::Value::MakeObject();
        obj.Set("version", json::Value::MakeString(rec.version));
        obj.Set("sha256", json::Value::MakeString(rec.sha256));
        obj.Set("name", json::Value::MakeString(rec.name));
        obj.Set("source", json::Value::MakeString(rec.source));
        obj.Set("page_url", json::Value::MakeString(rec.page_url));
        json::Value files = json::Value::MakeArray();
        for (const auto& f : rec.files) files.array_val.push_back(json::Value::MakeString(f));
        obj.Set("files", std::move(files));
        inst.Set(key, std::move(obj));
    }
    root.Set("installed", std::move(inst));
    std::error_code ec;
    std::filesystem::create_directories(mods_dir, ec);
    return AtomicWriteFile(MarketStatePath(mods_dir), json::Serialize(root, 2) + "\n", error_out);
}

bool IsMarketRecordInstalled(const std::filesystem::path& mods_dir,
                             const MarketInstalledRecord& rec,
                             bool* enabled_out) {
    bool any = false;
    bool enabled = false;
    for (const auto& f : rec.files) {
        std::error_code ec;
        const std::filesystem::path on = mods_dir / std::filesystem::path(f);
        if (std::filesystem::exists(on, ec)) {
            any = true;
            enabled = true;
            continue;
        }
        const std::filesystem::path off = mods_dir / std::filesystem::path(f + ".disabled");
        if (std::filesystem::exists(off, ec)) any = true;
    }
    if (enabled_out != nullptr) *enabled_out = enabled;
    return any;
}

// --- Installation ------------------------------------------------------------

ModInstallOutcome InstallArchiveFlatDlls(const std::filesystem::path& zip_path,
                                         const std::filesystem::path& mods_dir) {
    ModInstallOutcome out;
    std::error_code ec;
    if (mods_dir.empty()) {
        out.error = "Mods folder is empty.";
        return out;
    }
    if (!std::filesystem::exists(zip_path, ec) || !std::filesystem::is_regular_file(zip_path, ec)) {
        out.error = "Archive does not exist.";
        return out;
    }
    if (FileExtLower(zip_path.filename().string()) != ".zip") {
        out.error = "Not a zip archive.";
        return out;
    }
    std::filesystem::create_directories(mods_dir, ec);
    if (ec) {
        out.error = "Could not create mods folder: " + ec.message();
        return out;
    }
#if defined(_WIN32)
    const std::filesystem::path temp_dir = mods_dir / ".lilith_market_extract";
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);
    if (ec) {
        out.error = "Could not create temporary extraction folder.";
        return out;
    }
    if (!RunTarExtract(zip_path, temp_dir)) {
        std::filesystem::remove_all(temp_dir, ec);
        out.error = "Archive extraction failed.";
        return out;
    }
    std::set<std::string> copied;
    for (const auto& ent : std::filesystem::recursive_directory_iterator(
             temp_dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) break;
        if (!ent.is_regular_file(ec)) continue;
        const std::string fname = ent.path().filename().string();
        const std::string ext = FileExtLower(fname);
        if (ext != ".dll" && ext != ".asi") continue;
        if (fname.empty() || fname[0] == '.') continue;
        const std::filesystem::path dst = mods_dir / fname;
        std::error_code cec;
        std::filesystem::copy_file(ent.path(), dst, std::filesystem::copy_options::overwrite_existing, cec);
        if (cec) {
            std::filesystem::remove_all(temp_dir, ec);
            out.error = "Could not copy " + fname + ": " + cec.message();
            return out;
        }
        copied.insert(fname);
    }
    std::filesystem::remove_all(temp_dir, ec);
    for (const auto& f : copied) out.installed.push_back(f);
    if (out.installed.empty()) {
        out.error = "No .dll or .asi files were found in the archive.";
        return out;
    }
    out.ok = true;
    return out;
#else
    (void)zip_path;
    out.error = "Archive install is only supported on Windows.";
    return out;
#endif
}

namespace {

std::string EffectiveExt(const MarketMod& mod) {
    std::string ext = FileExtLower(mod.file_name);
    if (ext != ".zip" && ext != ".dll" && ext != ".asi") ext = FileExtLowerUrl(mod.download_url);
    if (ext != ".zip" && ext != ".dll" && ext != ".asi") ext = ".zip";
    return ext;
}

MarketInstallResult InstallMarketBytes(const MarketMod& mod,
                                       const std::vector<std::uint8_t>& bytes,
                                       const std::filesystem::path& mods_dir,
                                       MarketState* state_inout) {
    MarketInstallResult res;
    std::error_code ec;
    std::filesystem::create_directories(mods_dir, ec);
    if (ec) {
        res.detail = "Could not create mods folder: " + ec.message();
        return res;
    }
    const std::string got = LowerAscii(ComputeSha256Hex(bytes));
    if (!mod.sha256.empty()) {
        if (!IsHex64(mod.sha256) || got != LowerAscii(mod.sha256)) {
            res.detail = "SHA-256 mismatch: download was discarded.";
            return res;
        }
    }
    const std::filesystem::path tmp = mods_dir / (".lilith_market_tmp" + EffectiveExt(mod));
    if (!WriteBytesFile(tmp, bytes)) {
        res.detail = "Could not write the download temp file.";
        return res;
    }
    const ModInstallOutcome inst = InstallModFile(tmp, mods_dir);
    std::filesystem::remove(tmp, ec);
    if (!inst.ok) {
        res.detail = inst.error.empty() ? "The mod could not be installed." : inst.error;
        return res;
    }
    std::string sync_err;
    SyncLoadOrderWithMods(mods_dir, sync_err);
    MarketState state = LoadMarketState(mods_dir);
    RecordState(state, MarketStateKey(mod), mod.version, got, mod.name, mod.source_name, mod.page_url, inst.installed,
                mods_dir, state_inout);
    res.status = MarketInstallStatus::kOk;
    res.files = inst.installed;
    res.detail = mod.name + " installed.";
    return res;
}

}  // namespace

MarketInstallResult InstallMarketMod(const MarketMod& mod,
                                     const std::filesystem::path& mods_dir,
                                     bool offline,
                                     MarketState* state_inout) {
    MarketInstallResult res;
    if (mod.download_url.empty() || mod.needs_browser) {
        res.status = MarketInstallStatus::kNeedsBrowser;
        res.detail = "This site needs a browser login to download. The page will open in your browser.";
        return res;
    }
    if (offline) {
        res.status = MarketInstallStatus::kOffline;
        res.detail = "Offline mode is on; downloads are skipped.";
        return res;
    }
#if defined(_WIN32)
    std::vector<std::uint8_t> body;
    std::string herr;
    if (!HttpGetUrl(mod.download_url, {"User-Agent: LilithLauncher/" LILITH_VERSION_STRING}, 64ULL * 1024ULL * 1024ULL,
                    body, herr)) {
        res.detail = "Download failed: " + herr;
        return res;
    }
    return InstallMarketBytes(mod, body, mods_dir, state_inout);
#else
    (void)mods_dir;
    (void)state_inout;
    res.detail = "Mod downloads are only supported on Windows.";
    return res;
#endif
}

MarketInstallResult InstallMarketModFromFile(const MarketMod& mod,
                                             const std::filesystem::path& src_file,
                                             const std::filesystem::path& mods_dir,
                                             MarketState* state_inout) {
    MarketInstallResult res;
    std::error_code ec;
    if (!std::filesystem::exists(src_file, ec) || !std::filesystem::is_regular_file(src_file, ec)) {
        res.detail = "Downloaded mod file was not found.";
        return res;
    }
    if (mod.size_bytes > 0) {
        const std::uint64_t sz = static_cast<std::uint64_t>(std::filesystem::file_size(src_file, ec));
        if (!ec && sz != mod.size_bytes) {
            res.detail = "File size does not match the site record (" + std::to_string(sz) + " vs " +
                         std::to_string(mod.size_bytes) + " bytes).";
            return res;
        }
    }
    bool hash_ok = false;
    const std::string got = LowerAscii(ComputeFileSha256Hex(src_file, hash_ok));
    if (!mod.sha256.empty()) {
        if (!IsHex64(mod.sha256) || !hash_ok || got != LowerAscii(mod.sha256)) {
            res.detail = "SHA-256 mismatch: the file does not match the expected checksum.";
            return res;
        }
    }
    std::ifstream ifs(src_file, std::ios::binary);
    if (!ifs.is_open()) {
        res.detail = "Could not read the downloaded mod file.";
        return res;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return InstallMarketBytes(mod, bytes, mods_dir, state_inout);
}

MarketInstallResult InstallRecommendedMod(const RecommendedMod& rec,
                                          const RecommendedLatest& latest,
                                          const std::filesystem::path& mods_dir,
                                          bool offline,
                                          MarketState* state_inout) {
    MarketInstallResult res;
    if (latest.needs_browser || latest.download_url.empty()) {
        res.status = MarketInstallStatus::kNeedsBrowser;
        res.detail = rec.manual_note.empty() ? "This site needs a browser login to download." : rec.manual_note;
        return res;
    }
    if (offline) {
        res.status = MarketInstallStatus::kOffline;
        res.detail = "Offline mode is on; downloads are skipped.";
        return res;
    }
    if (!IsHex64(latest.sha256)) {
        res.detail = "The release has no SHA-256 checksum, so it was not downloaded.";
        return res;
    }
#if defined(_WIN32)
    std::vector<std::uint8_t> body;
    std::string herr;
    if (!HttpGetUrl(latest.download_url, {"User-Agent: LilithLauncher/" LILITH_VERSION_STRING, "Accept: application/octet-stream"},
                    64ULL * 1024ULL * 1024ULL, body, herr)) {
        res.detail = "Download failed: " + herr;
        return res;
    }
    std::error_code ec;
    std::filesystem::create_directories(mods_dir, ec);
    const std::filesystem::path tmp = mods_dir / ".lilith_market_rec.zip";
    if (!WriteBytesFile(tmp, body)) {
        res.detail = "Could not write the download temp file.";
        return res;
    }
    res = InstallRecommendedArchive(tmp, rec, latest, mods_dir, state_inout);
    std::filesystem::remove(tmp, ec);
    return res;
#else
    (void)mods_dir;
    (void)state_inout;
    res.detail = "Mod downloads are only supported on Windows.";
    return res;
#endif
}

MarketInstallResult InstallRecommendedFromFile(const RecommendedMod& rec,
                                               const RecommendedLatest& latest,
                                               const std::filesystem::path& src_file,
                                               const std::filesystem::path& mods_dir,
                                               MarketState* state_inout) {
    return InstallRecommendedArchive(src_file, rec, latest, mods_dir, state_inout);
}

std::vector<std::filesystem::path> DefaultDownloadDirs() {
    std::vector<std::filesystem::path> out;
#if defined(_WIN32)
    auto env_path = [](const wchar_t* name) -> std::filesystem::path {
        wchar_t buf[1024];
        const DWORD n = GetEnvironmentVariableW(name, buf, 1024);
        if (n == 0 || n >= 1024) return {};
        return std::filesystem::path(buf);
    };
    const auto profile = env_path(L"USERPROFILE");
    if (!profile.empty()) out.push_back(profile / "Downloads");
    const auto one = env_path(L"OneDrive");
    if (!one.empty()) out.push_back(one / "Downloads");
#else
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        out.emplace_back(std::filesystem::path(home) / "Downloads");
    }
#endif
    return out;
}

std::filesystem::path FindDownloadedModFile(const std::string& file_name,
                                            const std::vector<std::filesystem::path>& dirs) {
    if (file_name.empty()) return {};
    const std::string want_low = LowerAscii(file_name);
    const std::string want_ext = FileExtLower(file_name);
    std::string stem = file_name;
    const std::size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) stem.resize(dot);
    std::string prefix;
    for (char c : LowerAscii(stem)) {
        if (std::isdigit(static_cast<unsigned char>(c))) break;
        prefix.push_back(c);
    }
    if (prefix.size() < 4) prefix = LowerAscii(stem);
    std::filesystem::path fallback;
    std::filesystem::file_time_type fallback_time{};
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (dir.empty() || !std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) continue;
        for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!ent.is_regular_file(ec)) continue;
            const std::string name = ent.path().filename().string();
            const std::string low = LowerAscii(name);
            if (low == want_low) return ent.path();
            if (!prefix.empty() && FileExtLower(name) == want_ext && StartsWith(low, prefix)) {
                std::error_code tec;
                const auto t = ent.last_write_time(tec);
                if (!tec && (fallback.empty() || t > fallback_time)) {
                    fallback = ent.path();
                    fallback_time = t;
                }
            }
        }
    }
    return fallback;
}

bool DisableOtherRecommendedMods(const std::filesystem::path& mods_dir,
                                 std::string_view keep_id,
                                 std::vector<std::string>& changed_out,
                                 std::string& error_out) {
    changed_out.clear();
    error_out.clear();
    if (mods_dir.empty()) {
        error_out = "Mods folder is empty.";
        return false;
    }
    const std::string keep = LowerAscii(keep_id);
    const auto mods = ListCompatMods(mods_dir);
    for (const auto& m : mods) {
        if (!m.enabled) continue;
        const std::string rid = RecommendedIdForModName(m.name);
        if (rid.empty() || rid == keep) continue;
        std::string terr;
        if (!ToggleCompatMod(m, false, terr)) {
            error_out = terr.empty() ? ("Could not disable " + m.name) : terr;
            return false;
        }
        changed_out.push_back(m.name);
    }
    return true;
}

bool EnableRecommendedMod(const std::filesystem::path& mods_dir,
                          std::string_view id,
                          bool enable,
                          std::vector<std::string>& changed_out,
                          std::string& error_out) {
    changed_out.clear();
    error_out.clear();
    if (mods_dir.empty()) {
        error_out = "Mods folder is empty.";
        return false;
    }
    const std::string want = LowerAscii(id);
    bool found = false;
    bool any_enabled = false;
    const ModEntry* first_disabled = nullptr;
    const auto mods = ListCompatMods(mods_dir);
    for (const auto& m : mods) {
        if (RecommendedIdForModName(m.name) != want) continue;
        found = true;
        if (m.enabled) {
            any_enabled = true;
        } else if (first_disabled == nullptr) {
            first_disabled = &m;
        }
    }
    if (!found) {
        const RecommendedMod* rec = FindRecommendedMod(want);
        error_out = std::string("Not installed: ") + (rec != nullptr ? rec->name : want);
        return false;
    }
    if (enable) {
        // Enable one entry only; a stale `.disabled` copy next to an enabled
        // file must not be enabled on top of it.
        if (!any_enabled && first_disabled != nullptr) {
            std::string terr;
            if (!ToggleCompatMod(*first_disabled, true, terr)) {
                error_out = terr.empty() ? ("Could not toggle " + first_disabled->name) : terr;
                return false;
            }
            changed_out.push_back(first_disabled->name);
        }
    } else {
        for (const auto& m : mods) {
            if (!m.enabled || RecommendedIdForModName(m.name) != want) continue;
            std::string terr;
            if (!ToggleCompatMod(m, false, terr)) {
                error_out = terr.empty() ? ("Could not toggle " + m.name) : terr;
                return false;
            }
            changed_out.push_back(m.name);
        }
    }
    if (enable) {
        std::vector<std::string> others;
        if (!DisableOtherRecommendedMods(mods_dir, want, others, error_out)) return false;
        for (const auto& n : others) {
            if (std::find(changed_out.begin(), changed_out.end(), n) == changed_out.end()) changed_out.push_back(n);
        }
    }
    std::string sync_err;
    SyncLoadOrderWithMods(mods_dir, sync_err);
    return true;
}

// --- Network -----------------------------------------------------------------

bool HttpGetUrl(const std::string& url,
                const std::vector<std::string>& headers,
                std::size_t max_bytes,
                std::vector<std::uint8_t>& body,
                std::string& error_out) {
    body.clear();
    error_out.clear();
    if (!StartsWith(url, "https://")) {
        error_out = "Only https URLs are allowed.";
        return false;
    }
#if defined(_WIN32)
    std::string rest = url.substr(8);
    const std::size_t frag = rest.find('#');
    if (frag != std::string::npos) rest.resize(frag);
    const std::size_t slash = rest.find('/');
    std::string host = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    const std::string path = (slash == std::string::npos) ? "/" : rest.substr(slash);
    // Drop any userinfo part.
    const std::size_t at = host.rfind('@');
    if (at != std::string::npos) host = host.substr(at + 1);
    if (host.empty()) {
        error_out = "Malformed URL.";
        return false;
    }
    const std::wstring whost = Widen(host);
    const std::wstring wpath = Widen(path);
    HINTERNET hSession = WinHttpOpen(L"LilithLauncher/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (hSession == nullptr) {
        error_out = "WinHttpOpen failed.";
        return false;
    }
    WinHttpSetTimeouts(hSession, 10000, 10000, 15000, 20000);
    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
    HINTERNET hConnect = WinHttpConnect(hSession, whost.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConnect == nullptr) {
        WinHttpCloseHandle(hSession);
        error_out = "Could not connect to server.";
        return false;
    }
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", wpath.c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    bool ok = false;
    if (hReq != nullptr) {
        WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
        std::string header_block;
        for (const auto& h : headers) {
            if (h.empty()) continue;
            header_block += h;
            header_block += "\r\n";
        }
        if (!header_block.empty()) {
            const std::wstring wh = Widen(header_block);
            WinHttpAddRequestHeaders(hReq, wh.c_str(), static_cast<DWORD>(wh.size()),
                                     WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        }
        if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hReq, nullptr)) {
            DWORD status = 0;
            DWORD sz = sizeof(status);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                &status, &sz, WINHTTP_NO_HEADER_INDEX);
            if (status == 200) {
                ok = true;
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hReq, &avail)) {
                    if (avail == 0) break;
                    if (body.size() + avail > max_bytes) {
                        ok = false;
                        error_out = "Download exceeds the size limit.";
                        break;
                    }
                    std::vector<std::uint8_t> chunk(avail);
                    DWORD read = 0;
                    if (!WinHttpReadData(hReq, chunk.data(), avail, &read) || read == 0) {
                        ok = false;
                        error_out = "Failed reading HTTPS response.";
                        break;
                    }
                    chunk.resize(read);
                    body.insert(body.end(), chunk.begin(), chunk.end());
                }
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
    if (!ok) body.clear();
    return ok;
#else
    (void)headers;
    (void)max_bytes;
    error_out = "Network downloads are only supported on Windows.";
    return false;
#endif
}

namespace {

const char* const kBrowserUa =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

bool GetText(const std::string& url,
             const std::vector<std::string>& headers,
             std::size_t max_bytes,
             std::string& text_out,
             std::string& error_out) {
    std::vector<std::uint8_t> body;
    if (!HttpGetUrl(url, headers, max_bytes, body, error_out)) return false;
    text_out.assign(reinterpret_cast<const char*>(body.data()), body.size());
    return true;
}

}  // namespace

bool FetchRecommendedLatest(std::string_view id, RecommendedLatest& out, std::string& error_out) {
    error_out.clear();
    out = RecommendedLatest{};
    const std::string key = LowerAscii(id);
    out.id = key;
    if (key == "truekeys") {
        const std::string url = std::string("https://api.github.com/repos/") + kTrueKeysRepo + "/releases/latest";
        std::string text;
        if (!GetText(url, {"User-Agent: LilithLauncher/" LILITH_VERSION_STRING, "Accept: application/vnd.github+json"},
                     2ULL * 1024ULL * 1024ULL, text, error_out)) {
            return false;
        }
        GitHubRelease rel;
        if (!ParseGitHubLatestRelease(text, rel, error_out)) return false;
        const GitHubAsset* asset = PickWindowsZipAsset(rel);
        if (asset == nullptr) {
            error_out = "The latest TrueKeys release has no zip asset.";
            return false;
        }
        out.version = rel.version;
        out.file_name = asset->name;
        out.download_url = asset->url;
        out.sha256 = asset->sha256;
        out.size_bytes = asset->size;
        out.needs_browser = false;
        if (out.sha256.size() != 64) {
            error_out = "The latest TrueKeys release has no SHA-256 digest.";
            return false;
        }
        return true;
    }
    if (key == "native-controls") {
        std::string text;
        if (!GetText(kNativeControlsPage, {std::string("User-Agent: ") + kBrowserUa,
                                           "Accept: text/html,application/xhtml+xml", "Cookie: g6m_nav=1"},
                     4ULL * 1024ULL * 1024ULL, text, error_out)) {
            return false;
        }
        MarketMod page;
        if (!ParseGta6ModdingModPage(text, page, error_out)) return false;
        out.version = page.version;
        out.file_name = page.file_name;
        out.sha256 = page.sha256;
        out.download_url.clear();
        out.needs_browser = true;
        return !out.version.empty();
    }
    error_out = "Unknown recommended mod: " + key;
    return false;
}

bool FetchMarketSourcePage(const MarketSource& source, int page, std::vector<MarketMod>& out, std::string& error_out) {
    out.clear();
    error_out.clear();
    if (!StartsWith(source.url, "https://")) {
        error_out = "Source must be an https URL.";
        return false;
    }
    const std::string low = LowerAscii(source.url);
    if (low.find("gta6-mods.fr") != std::string::npos) {
        std::string url = source.url;
        if (page > 1) {
            while (!url.empty() && url.back() == '/') url.pop_back();
            url += "/page/" + std::to_string(page) + "/";
        }
        std::string text;
        if (!GetText(url, {std::string("User-Agent: ") + kBrowserUa, "Accept: text/html,application/xhtml+xml"}, 4ULL * 1024ULL * 1024ULL,
                     text, error_out)) {
            return false;
        }
        out = ParseGta6ModsFrListing(text, source, page);
        if (out.empty()) {
            error_out = page > 1 ? "No more mods." : "No mods were found on the page.";
            return false;
        }
        return true;
    }
    if (low.find("gta6modding.net") != std::string::npos) {
        std::string url = source.url;
        if (page > 1) url += (url.find('?') == std::string::npos ? "?page=" : "&page=") + std::to_string(page);
        std::string text;
        if (!GetText(url, {std::string("User-Agent: ") + kBrowserUa, "Accept: text/html,application/xhtml+xml", "Cookie: g6m_nav=1"},
                     4ULL * 1024ULL * 1024ULL, text, error_out)) {
            return false;
        }
        out = ParseGta6ModdingListing(text, source, page);
        if (out.empty()) {
            error_out = page > 1 ? "No more mods." : "No mods were found on the page.";
            return false;
        }
        return true;
    }
    const std::string repo = ParseGitHubRepoFromUrl(source.url);
    if (!repo.empty()) {
        const std::string url = "https://api.github.com/repos/" + repo + "/releases/latest";
        std::string text;
        if (!GetText(url, {"User-Agent: LilithLauncher/" LILITH_VERSION_STRING, "Accept: application/vnd.github+json"},
                     2ULL * 1024ULL * 1024ULL, text, error_out)) {
            return false;
        }
        GitHubRelease rel;
        if (!ParseGitHubLatestRelease(text, rel, error_out)) return false;
        const GitHubAsset* asset = PickWindowsZipAsset(rel);
        MarketMod m;
        m.id = repo;
        const std::size_t slash = repo.find('/');
        m.name = slash == std::string::npos ? repo : repo.substr(slash + 1);
        m.version = rel.version;
        m.author = slash == std::string::npos ? std::string() : repo.substr(0, slash);
        m.page_url = "https://github.com/" + repo;
        m.source_id = source.id;
        m.source_name = source.name;
        if (asset != nullptr && IsHex64(asset->sha256) && StartsWith(asset->url, "https://")) {
            m.download_url = asset->url;
            m.sha256 = asset->sha256;
            m.file_name = asset->name;
            m.size_bytes = asset->size;
            m.needs_browser = false;
        } else {
            m.needs_browser = true;
        }
        out.push_back(std::move(m));
        return true;
    }
    // Custom lilith.mod-index/1 JSON source.
    std::string text;
    if (!GetText(source.url, {"User-Agent: LilithLauncher/" LILITH_VERSION_STRING, "Accept: application/json"},
                 8ULL * 1024ULL * 1024ULL, text, error_out)) {
        return false;
    }
    return ParseMarketIndex(text, source, out, error_out);
}

bool EnrichMarketMod(MarketMod& mod, std::string& error_out) {
    error_out.clear();
    const std::string low = LowerAscii(mod.page_url);
    if (low.find("gta6-mods.fr") != std::string::npos && !mod.id.empty()) {
        bool digits = true;
        for (char c : mod.id) {
            if (!std::isdigit(static_cast<unsigned char>(c))) { digits = false; break; }
        }
        if (!digits) {
            error_out = "Mod id is not numeric.";
            return false;
        }
        const std::string url = std::string(kGta6ModsFrBase) + "/en/wp-json/sixmods/v1/mod/" + mod.id;
        std::string text;
        if (!GetText(url, {"User-Agent: LilithLauncher/" LILITH_VERSION_STRING, "Accept: application/json"},
                     512ULL * 1024ULL, text, error_out)) {
            return false;
        }
        return ParseGta6ModsFrModJson(text, mod, error_out);
    }
    if (low.find("gta6modding.net") != std::string::npos) {
        std::string text;
        if (!GetText(mod.page_url, {std::string("User-Agent: ") + kBrowserUa, "Accept: text/html,application/xhtml+xml",
                                    "Cookie: g6m_nav=1"},
                     4ULL * 1024ULL * 1024ULL, text, error_out)) {
            return false;
        }
        return ParseGta6ModdingModPage(text, mod, error_out);
    }
    error_out = "This source has no extra metadata.";
    return false;
}

}  // namespace lilith
