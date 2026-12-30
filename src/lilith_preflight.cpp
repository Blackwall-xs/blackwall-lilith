// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_preflight.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <tlhelp32.h>
#endif

namespace lilith {

namespace {

std::string ToLower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string Trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

std::vector<std::string> SplitCsv(std::string_view csv) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= csv.size()) {
        std::size_t pos = csv.find(',', start);
        const std::string_view piece = (pos == std::string_view::npos)
                                           ? csv.substr(start)
                                           : csv.substr(start, pos - start);
        std::string id = Trim(piece);
        if (!id.empty()) out.push_back(id);
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return out;
}

std::string FormatGb(unsigned long long bytes) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    return buf;
}

}  // namespace

const char* PreflightStatusName(PreflightStatus status) {
    switch (status) {
        case PreflightStatus::kPass: return "PASS";
        case PreflightStatus::kWarn: return "WARN";
        case PreflightStatus::kFail: return "FAIL";
        case PreflightStatus::kInfo: return "INFO";
    }
    return "INFO";
}

bool IsKnownOverlayProcess(std::string_view exe_name) {
    const std::string n = ToLower(exe_name);
    static const char* const kNames[] = {
        "rtss.exe",
        "rtsshooksloader.exe",
        "rtsshooksloader64.exe",
        "rtsshaxx64.exe",
        "msiafterburner.exe",
        "obs32.exe",
        "obs64.exe",
        "overwolf.exe",
        "gameoverlayui.exe",
        "nvidia overlay.exe",
        "nvidia share.exe",
        "amdow.exe",
    };
    for (const char* k : kNames) {
        if (n == k) return true;
    }
    return false;
}

unsigned int ParsePagefileMaxMb(std::string_view paging_files_entry, bool& system_managed_out) {
    system_managed_out = false;
    const std::string entry = Trim(paging_files_entry);
    if (entry.empty()) return 0;
    // Format: "C:\pagefile.sys <initial_mb> <maximum_mb>"; 0 0 means system managed.
    std::istringstream iss(entry);
    std::string path;
    unsigned long long initial = 0, maximum = 0;
    iss >> path >> initial >> maximum;
    if (maximum == 0 && initial == 0) {
        // No explicit sizes: only the path is listed, Windows manages the size.
        system_managed_out = true;
        return 0;
    }
    if (maximum == 0) return static_cast<unsigned int>(initial);
    return static_cast<unsigned int>(maximum);
}

unsigned int ParseWaveSampleRateFromBlob(const unsigned char* data, std::size_t size) {
    // WAVEFORMATEX: wFormatTag(2) nChannels(2) nSamplesPerSec(4) ...
    if (data == nullptr || size < 12) return 0;
    const unsigned int rate = static_cast<unsigned int>(data[4]) |
                              (static_cast<unsigned int>(data[5]) << 8) |
                              (static_cast<unsigned int>(data[6]) << 16) |
                              (static_cast<unsigned int>(data[7]) << 24);
    if (rate < 8000 || rate > 768000) return 0;
    return rate;
}

std::string DefenderExclusionCommand(const std::vector<std::string>& dirs) {
    std::string cmd = "Add-MpPreference -ExclusionPath ";
    bool first = true;
    for (const auto& d : dirs) {
        if (d.empty()) continue;
        if (!first) cmd += ",";
        cmd += "\"";
        for (char c : d) {
            if (c == '"' || c == '`') cmd += "`";
            cmd += c;
        }
        cmd += "\"";
        first = false;
    }
    if (first) return "";
    return cmd;
}

bool PreflightIsDismissed(std::string_view dismissed_csv, std::string_view id) {
    for (const auto& item : SplitCsv(dismissed_csv)) {
        if (item == id) return true;
    }
    return false;
}

std::string PreflightDismiss(std::string_view dismissed_csv, std::string_view id) {
    if (id.empty() || PreflightIsDismissed(dismissed_csv, id)) return std::string(dismissed_csv);
    std::string out(dismissed_csv);
    if (!out.empty()) out += ",";
    out += std::string(id);
    return out;
}

int PreflightDismissedCount(std::string_view dismissed_csv) {
    return static_cast<int>(SplitCsv(dismissed_csv).size());
}

std::vector<PreflightItem> EvaluatePreflight(const PreflightInputs& in) {
    std::vector<PreflightItem> items;
    auto add = [&](std::string id, std::string title, std::string detail, PreflightStatus st,
                   bool dismissible, std::string action = "", std::string cmd = "") {
        PreflightItem it;
        it.id = std::move(id);
        it.title = std::move(title);
        it.detail = std::move(detail);
        it.status = st;
        it.dismissible = dismissible;
        it.action = std::move(action);
        it.copy_command = std::move(cmd);
        items.push_back(std::move(it));
    };

    // ReBAR / GPU upload heap.
    {
        PreflightItem it;
        it.id = "gpu_upload";
        it.title = "Resizable BAR / GPU upload heap";
        if (!in.doctor_valid) {
            it.status = PreflightStatus::kInfo;
            it.detail = "GPUUploadHeapSupported not reported (no host doctor report). Enable Resizable BAR and Above 4G Decoding in BIOS for upload heaps.";
        } else if (in.gpu_upload_heap_supported) {
            it.status = PreflightStatus::kPass;
            it.detail = "GPUUploadHeapSupported: yes. The ReBAR / GPU upload setting can use upload heaps.";
        } else {
            it.status = PreflightStatus::kWarn;
            it.detail = "GPUUploadHeapSupported: no. Enable Resizable BAR and Above 4G Decoding in BIOS for upload heaps.";
        }
        it.action = "rebar";
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // Windows 11 24H2 or newer.
    {
        PreflightItem it;
        it.id = "os_build";
        it.title = "Windows 11 24H2 or newer";
        char buf[160];
        if (in.os_build == 0) {
            it.status = PreflightStatus::kInfo;
            std::snprintf(buf, sizeof(buf), "Windows build could not be read.");
        } else if (in.os_build >= 26100) {
            it.status = PreflightStatus::kPass;
            std::snprintf(buf, sizeof(buf), "Windows build %u (24H2 is 26100 or newer).", in.os_build);
        } else {
            it.status = PreflightStatus::kWarn;
            std::snprintf(buf, sizeof(buf), "Windows build %u. 24H2 (26100) or newer has the newest WDDM and D3D12 fixes.", in.os_build);
        }
        it.detail = buf;
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // Pagefile on C:.
    {
        PreflightItem it;
        it.id = "pagefile";
        it.title = "Pagefile on C:";
        char buf[200];
        if (in.pagefile_system_managed) {
            it.status = PreflightStatus::kPass;
            std::snprintf(buf, sizeof(buf), "System managed. Windows grows it as needed (aim for 30 GB or more of room).");
        } else if (in.pagefile_max_mb == 0) {
            it.status = PreflightStatus::kWarn;
            std::snprintf(buf, sizeof(buf), "No C: pagefile found. Set at least 30 GB for the 24 GiB commit need.");
        } else if (in.pagefile_max_mb < 30ULL * 1024ULL) {
            it.status = PreflightStatus::kWarn;
            std::snprintf(buf, sizeof(buf), "C: pagefile max is %.1f GB. Raise it to 30 GB or more (24 GiB commit need).",
                          static_cast<double>(in.pagefile_max_mb) / 1024.0);
        } else {
            it.status = PreflightStatus::kPass;
            std::snprintf(buf, sizeof(buf), "C: pagefile max is %.1f GB.", static_cast<double>(in.pagefile_max_mb) / 1024.0);
        }
        it.detail = buf;
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // C: free space and DX cache.
    {
        PreflightItem it;
        it.id = "c_free";
        it.title = "C: free space and DX cache";
        const double free_gb = static_cast<double>(in.c_free_bytes) / (1024.0 * 1024.0 * 1024.0);
        it.status = (in.c_free_bytes != 0 && free_gb < 20.0) ? PreflightStatus::kWarn : PreflightStatus::kPass;
        it.detail = "C: " + FormatGb(in.c_free_bytes) + " free, DX shader cache " + FormatGb(in.dx_cache_bytes) +
                    (free_gb < 20.0 ? ". Keep at least 20 GB free for shader caches and pagefile growth." : ".");
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // Windows Defender folder exclusions.
    {
        PreflightItem it;
        it.id = "defender";
        it.title = "Windows Defender exclusions";
        if (!in.defender_checked) {
            it.status = PreflightStatus::kInfo;
            it.detail = "Defender exclusions could not be read. If shader loading is slow, exclude the launcher and runtime folders.";
        } else if (in.defender_excluded) {
            it.status = PreflightStatus::kPass;
            it.detail = "Launcher and runtime folders are excluded from Windows Defender scans.";
        } else {
            it.status = PreflightStatus::kWarn;
            it.detail = "Launcher or runtime folders are scanned by Windows Defender. Excluding them stops scan spikes while shaders load.";
            it.copy_command = in.defender_command;
        }
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // Default audio output sample rate.
    {
        PreflightItem it;
        it.id = "audio";
        it.title = "Audio output sample rate";
        char buf[160];
        if (in.audio_sample_rate == 0) {
            it.status = PreflightStatus::kInfo;
            std::snprintf(buf, sizeof(buf), "Default output format could not be read.");
        } else if (in.audio_sample_rate == 48000) {
            it.status = PreflightStatus::kPass;
            std::snprintf(buf, sizeof(buf), "Default output runs at 48000 Hz (no resampling).");
        } else {
            it.status = PreflightStatus::kWarn;
            std::snprintf(buf, sizeof(buf), "Default output runs at %u Hz. Set 48000 Hz in Windows sound settings to avoid CPU resampling.",
                          in.audio_sample_rate);
        }
        it.detail = buf;
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // Overlay processes.
    {
        PreflightItem it;
        it.id = "overlays";
        it.title = "Conflicting overlay processes";
        if (in.overlay_processes.empty()) {
            it.status = PreflightStatus::kPass;
            it.detail = "No known overlay hook processes are running.";
        } else {
            std::string list;
            for (const auto& p : in.overlay_processes) {
                if (!list.empty()) list += ", ";
                list += p;
            }
            it.status = PreflightStatus::kWarn;
            it.detail = "Running: " + list + ". Close them if the in-game overlay or present timing acts up.";
        }
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // CPU AVX2.
    {
        PreflightItem it;
        it.id = "cpu_avx2";
        it.title = "CPU AVX2";
        it.status = in.avx2 ? PreflightStatus::kPass : PreflightStatus::kWarn;
        it.detail = in.avx2 ? "AVX2 instructions are available." : "AVX2 is not available on this CPU; some fast paths will be skipped.";
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // D3D12 feature levels.
    {
        PreflightItem it;
        it.id = "d3d12_features";
        it.title = "D3D12 capabilities";
        std::string missing;
        auto flag = [&](bool ok, const char* name) {
            if (!ok) {
                if (!missing.empty()) missing += ", ";
                missing += name;
            }
        };
        flag(in.sm66, "Shader Model 6.6");
        flag(in.enhanced_barriers, "Enhanced Barriers");
        flag(in.mesh_shaders, "Mesh Shaders");
        flag(in.dxr11, "DXR 1.1");
        if (in.adapter_description.empty() && !in.doctor_valid) {
            it.status = PreflightStatus::kInfo;
            it.detail = "D3D12 capabilities could not be queried on this host.";
        } else if (missing.empty()) {
            it.status = PreflightStatus::kPass;
            it.detail = "Shader Model 6.6, Enhanced Barriers, Mesh Shaders and DXR 1.1 are supported.";
        } else {
            it.status = PreflightStatus::kWarn;
            it.detail = "Missing or unavailable: " + missing + ". The runtime falls back to slower paths.";
        }
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    // NVIDIA driver shader heap.
    {
        PreflightItem it;
        it.id = "shader_heap";
        it.title = "NVIDIA driver shader heap";
        if (in.gpu_vendor_id == 0x10DE) {
            it.status = PreflightStatus::kPass;
            it.detail = "NVIDIA driver " + (in.driver_version.empty() ? std::string("(version unknown)") : in.driver_version) +
                        " manages the driver shader heap; the launcher compiled-shader cache sits beside it.";
        } else {
            it.status = PreflightStatus::kInfo;
            it.detail = "Not an NVIDIA GPU; driver shader heap does not apply.";
        }
        it.dismissible = true;
        items.push_back(std::move(it));
    }

    return items;
}

#if defined(_WIN32)
namespace {

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

void ProbePagefile(PreflightInputs& in) {
    static constexpr char kMemKey[] = R"(SYSTEM\CurrentControlSet\Control\Session Manager\Memory Management)";
    DWORD type = 0;
    DWORD bytes = 0;
    if (RegGetValueA(HKEY_LOCAL_MACHINE, kMemKey, "PagingFiles", RRF_RT_REG_MULTI_SZ,
                     &type, nullptr, &bytes) != ERROR_SUCCESS || bytes == 0) {
        return;
    }
    std::vector<char> buf(static_cast<std::size_t>(bytes) + 2, '\0');
    if (RegGetValueA(HKEY_LOCAL_MACHINE, kMemKey, "PagingFiles", RRF_RT_REG_MULTI_SZ,
                     &type, buf.data(), &bytes) != ERROR_SUCCESS) {
        return;
    }
    // REG_MULTI_SZ: entries separated by NUL; prefer an entry on C:.
    std::size_t pos = 0;
    std::string first_entry;
    while (pos < buf.size() && buf[pos] != '\0') {
        const std::string entry(buf.data() + pos);
        pos += entry.size() + 1;
        if (first_entry.empty()) first_entry = entry;
        if (entry.size() >= 2 && (entry[0] == 'C' || entry[0] == 'c') && entry[1] == ':') {
            first_entry = entry;
            break;
        }
    }
    if (first_entry.empty()) return;
    bool sys_managed = false;
    const unsigned int mb = ParsePagefileMaxMb(first_entry, sys_managed);
    in.pagefile_system_managed = sys_managed;
    in.pagefile_max_mb = mb;
}

void ProbeDiskSpace(PreflightInputs& in) {
    ULARGE_INTEGER avail{};
    if (GetDiskFreeSpaceExW(L"C:\\", &avail, nullptr, nullptr)) {
        in.c_free_bytes = static_cast<unsigned long long>(avail.QuadPart);
    }
}

unsigned int ProbeAudioSampleRate() {
    static constexpr char kRenderKey[] = R"(SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render)";
    HKEY root = nullptr;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, kRenderKey, 0, KEY_READ, &root) != ERROR_SUCCESS) return 0;
    unsigned int rate = 0;
    for (DWORD i = 0;; ++i) {
        char subname[256];
        DWORD sublen = sizeof(subname);
        if (RegEnumKeyExA(root, i, subname, &sublen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        const std::string base = std::string(kRenderKey) + "\\" + subname;
        DWORD state = 0;
        DWORD state_size = sizeof(state);
        if (RegGetValueA(HKEY_LOCAL_MACHINE, base.c_str(), "DeviceState", RRF_RT_REG_DWORD,
                         nullptr, &state, &state_size) != ERROR_SUCCESS || state != 1) {
            continue;
        }
        const std::string props = base + "\\Properties";
        DWORD type = 0;
        DWORD blob_size = 0;
        static constexpr char kFormatValue[] = "{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0";
        if (RegGetValueA(HKEY_LOCAL_MACHINE, props.c_str(), kFormatValue, RRF_RT_REG_BINARY,
                         &type, nullptr, &blob_size) != ERROR_SUCCESS || blob_size < 12) {
            continue;
        }
        std::vector<unsigned char> blob(blob_size);
        if (RegGetValueA(HKEY_LOCAL_MACHINE, props.c_str(), kFormatValue, RRF_RT_REG_BINARY,
                         &type, blob.data(), &blob_size) != ERROR_SUCCESS) {
            continue;
        }
        const unsigned int r = ParseWaveSampleRateFromBlob(blob.data(), blob.size());
        if (r != 0) {
            rate = r;
            break;
        }
    }
    RegCloseKey(root);
    return rate;
}

void ProbeOverlayProcesses(PreflightInputs& in) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            const std::string name = WideToUtf8(pe.szExeFile);
            if (!name.empty() && IsKnownOverlayProcess(name)) {
                if (std::find(in.overlay_processes.begin(), in.overlay_processes.end(), name) == in.overlay_processes.end()) {
                    in.overlay_processes.push_back(name);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

void ProbeD3D12AndDxgi(PreflightInputs& in) {
#ifdef PF_AVX2_INSTRUCTIONS_AVAILABLE
    in.avx2 = IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != FALSE;
#else
    in.avx2 = IsProcessorFeaturePresent(40) != FALSE;
#endif

    IDXGIFactory4* factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void**>(&factory))) && factory != nullptr) {
        IDXGIAdapter1* best = nullptr;
        SIZE_T best_vram = 0;
        for (UINT i = 0;; ++i) {
            IDXGIAdapter1* adapter = nullptr;
            if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND) break;
            if (adapter == nullptr) continue;
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
                if (desc.DedicatedVideoMemory >= best_vram) {
                    best_vram = desc.DedicatedVideoMemory;
                    if (best != nullptr) best->Release();
                    best = adapter;
                    adapter = nullptr;
                }
            }
            if (adapter != nullptr) adapter->Release();
        }
        if (best != nullptr) {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(best->GetDesc1(&desc))) {
                in.adapter_description = WideToUtf8(desc.Description);
                in.gpu_vendor_id = desc.VendorId;
                if (in.vram_bytes == 0) {
                    in.vram_bytes = static_cast<unsigned long long>(desc.DedicatedVideoMemory);
                }
                // Driver version comes from the display class registry key.
                static constexpr char kDisplayClass[] = R"(SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318})";
                for (int idx = 0; idx < 8; ++idx) {
                    char ckey[200];
                    std::snprintf(ckey, sizeof(ckey), "%s" "\\" "%04d", kDisplayClass, idx);
                    char dver[64] = {};
                    DWORD dsize = sizeof(dver);
                    if (RegGetValueA(HKEY_LOCAL_MACHINE, ckey, "DriverVersion", RRF_RT_REG_SZ,
                                     nullptr, dver, &dsize) == ERROR_SUCCESS && dver[0] != 0) {
                        in.driver_version = dver;
                        break;
                    }
                }
            }
            best->Release();
        }
        factory->Release();
    }

    ID3D12Device* device = nullptr;
    if (SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
                                    reinterpret_cast<void**>(&device))) && device != nullptr) {
        D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_6};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm)))) {
            in.sm66 = static_cast<unsigned int>(sm.HighestShaderModel) >= static_cast<unsigned int>(D3D_SHADER_MODEL_6_6);
        }
        D3D12_FEATURE_DATA_D3D12_OPTIONS12 opt12{};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &opt12, sizeof(opt12)))) {
            in.enhanced_barriers = opt12.EnhancedBarriersSupported == TRUE;
        }
        D3D12_FEATURE_DATA_D3D12_OPTIONS7 opt7{};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &opt7, sizeof(opt7)))) {
            in.mesh_shaders = static_cast<unsigned int>(opt7.MeshShaderTier) >= static_cast<unsigned int>(D3D12_MESH_SHADER_TIER_1);
        }
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 opt5{};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &opt5, sizeof(opt5)))) {
            in.dxr11 = static_cast<unsigned int>(opt5.RaytracingTier) >= static_cast<unsigned int>(D3D12_RAYTRACING_TIER_1_1);
        }
        device->Release();
    }
}

std::string RunPowerShellCapture(const std::string& command, DWORD timeout_ms) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE read_pipe = nullptr, write_pipe = nullptr;
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) return {};
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = write_pipe;
    si.hStdError = write_pipe;
    si.hStdInput = nullptr;
    PROCESS_INFORMATION pi{};
    std::string cmdline = "powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" + command + "\"";
    std::vector<char> mutable_cmd(cmdline.begin(), cmdline.end());
    mutable_cmd.push_back('\0');
    std::string out;
    const BOOL ok = CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(write_pipe);
    if (ok) {
        const DWORD wait = WaitForSingleObject(pi.hProcess, timeout_ms);
        if (wait == WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 500);
        }
        for (;;) {
            DWORD avail = 0;
            if (!PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) break;
            char buf[1024];
            DWORD got = 0;
            if (!ReadFile(read_pipe, buf, std::min<DWORD>(avail, sizeof(buf)), &got, nullptr) || got == 0) break;
            out.append(buf, got);
            if (out.size() > 65536) break;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(read_pipe);
    return out;
}

std::string NormalizePathLower(std::string p) {
    std::string out;
    out.reserve(p.size());
    for (char c : p) out += (c == '/' || c == '\\') ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    while (out.size() > 3 && out.back() == '\\') out.pop_back();
    return out;
}

bool PathUnderExclusion(const std::string& path_lower, const std::string& excl_lower) {
    if (excl_lower.empty()) return false;
    if (path_lower.rfind(excl_lower, 0) != 0) return false;
    return path_lower.size() == excl_lower.size() || path_lower[excl_lower.size()] == '\\';
}

void ProbeDefender(PreflightInputs& in, const std::vector<std::string>& dirs) {
    in.defender_command = DefenderExclusionCommand(dirs);
    static constexpr char kScript[] = "$p=(Get-MpPreference).ExclusionPath; if ($p) { $p -join ';' }";
    const std::string out = RunPowerShellCapture(kScript, 4000);
    if (out.empty()) {
        in.defender_checked = false;
        return;
    }
    in.defender_checked = true;
    std::vector<std::string> exclusions;
    std::string cur;
    for (char c : out) {
        if (c == ';' || c == '\r' || c == '\n') {
            const std::string t = Trim(cur);
            if (!t.empty()) exclusions.push_back(NormalizePathLower(t));
            cur.clear();
        } else {
            cur += c;
        }
    }
    const std::string t = Trim(cur);
    if (!t.empty()) exclusions.push_back(NormalizePathLower(t));
    bool all_excluded = !exclusions.empty();
    for (const auto& d : dirs) {
        if (d.empty()) continue;
        bool hit = false;
        for (const auto& ex : exclusions) {
            if (PathUnderExclusion(NormalizePathLower(d), ex)) {
                hit = true;
                break;
            }
        }
        // Environment expansions (%LOCALAPPDATA%) are rare in exclusions; compare raw too.
        if (!hit) {
            all_excluded = false;
            break;
        }
    }
    if (dirs.empty()) all_excluded = false;
    in.defender_excluded = all_excluded;
}

}  // namespace

void ProbePreflightInputs(PreflightInputs& in, const std::vector<std::string>& extra_excluded_dirs) {
    ProbePagefile(in);
    ProbeDiskSpace(in);
    in.audio_sample_rate = ProbeAudioSampleRate();
    ProbeOverlayProcesses(in);
    ProbeD3D12AndDxgi(in);
    ProbeDefender(in, extra_excluded_dirs);
}

#else

void ProbePreflightInputs(PreflightInputs& in, const std::vector<std::string>& extra_excluded_dirs) {
    (void)in;
    (void)extra_excluded_dirs;
}

#endif

}  // namespace lilith
