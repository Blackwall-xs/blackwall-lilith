// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lilith_selftest.hpp"

#include "lilith_json.hpp"
#include "lilith_preflight.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>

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
#include <d3dcompiler.h>
#endif

namespace lilith {

namespace {

std::string FormatGb(unsigned long long bytes) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    return buf;
}

std::string FormatMb(unsigned long long mb) {
    if (mb >= 1024ULL) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(mb) / 1024.0);
        return buf;
    }
    return std::to_string(mb) + " MB";
}

std::string UtcNowCompact() {
    const std::time_t t = std::time(nullptr);
    std::tm tmv{};
#if defined(_WIN32)
    gmtime_s(&tmv, &t);
#else
    gmtime_r(&t, &tmv);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%dT%H%M%SZ", &tmv);
    return buf;
}

#if defined(_WIN32)
std::string VendorName(unsigned int vendor_id) {
    switch (vendor_id) {
        case 0x10DE: return "NVIDIA";
        case 0x1002:
        case 0x1022: return "AMD";
        case 0x8086: return "Intel";
        case 0x1414: return "Microsoft";
        default: {
            char buf[24];
            std::snprintf(buf, sizeof(buf), "0x%04X", vendor_id);
            return buf;
        }
    }
}
#endif

constexpr unsigned long long kNeedCommitBytes = 24ULL * 1024ULL * 1024ULL * 1024ULL;
constexpr unsigned long long kLowDiskBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;

}  // namespace

const char* SelfTestStatusName(SelfTestStatus status) {
    switch (status) {
        case SelfTestStatus::kPass: return "pass";
        case SelfTestStatus::kWarn: return "warn";
        case SelfTestStatus::kFail: return "fail";
        case SelfTestStatus::kInfo: return "info";
    }
    return "info";
}

SelfTestStatus ParseSelfTestStatus(std::string_view name) {
    if (name == "pass") return SelfTestStatus::kPass;
    if (name == "warn") return SelfTestStatus::kWarn;
    if (name == "fail") return SelfTestStatus::kFail;
    return SelfTestStatus::kInfo;
}

int SelfTestReport::Count(SelfTestStatus status) const {
    int n = 0;
    for (const auto& r : rows) {
        if (r.status == status) ++n;
    }
    return n;
}

std::string SelfTestReport::ToText() const {
    std::string out = "Blackwall Check my PC self-test " + timestamp + "\n";
    out += "Result: " + std::to_string(Count(SelfTestStatus::kPass)) + " pass, " +
           std::to_string(Count(SelfTestStatus::kWarn)) + " warn, " +
           std::to_string(Count(SelfTestStatus::kFail)) + " fail\n";
    for (const auto& r : rows) {
        out += "[" + std::string(SelfTestStatusName(r.status)) + "] " + r.title;
        if (!r.value.empty()) out += ": " + r.value;
        out += "\n";
        if (!r.detail.empty()) out += "    " + r.detail + "\n";
    }
    return out;
}

std::string SelfTestReport::ToJson() const {
    json::Value root = json::Value::MakeObject();
    root.Set("schema", json::Value::MakeString("lilith.selftest.v1"));
    root.Set("timestamp", json::Value::MakeString(timestamp));
    root.Set("completed", json::Value::MakeBool(completed));
    json::Value summary = json::Value::MakeObject();
    summary.Set("pass", json::Value::MakeInt(Count(SelfTestStatus::kPass)));
    summary.Set("warn", json::Value::MakeInt(Count(SelfTestStatus::kWarn)));
    summary.Set("fail", json::Value::MakeInt(Count(SelfTestStatus::kFail)));
    root.Set("summary", std::move(summary));
    json::Value arr = json::Value::MakeArray();
    for (const auto& r : rows) {
        json::Value o = json::Value::MakeObject();
        o.Set("id", json::Value::MakeString(r.id));
        o.Set("title", json::Value::MakeString(r.title));
        o.Set("status", json::Value::MakeString(SelfTestStatusName(r.status)));
        o.Set("value", json::Value::MakeString(r.value));
        o.Set("detail", json::Value::MakeString(r.detail));
        o.Set("setting", json::Value::MakeString(r.setting));
        arr.array_val.push_back(std::move(o));
    }
    root.Set("rows", std::move(arr));
    return json::Serialize(root, 2);
}

bool SelfTestReport::SaveJson(const std::filesystem::path& path, std::string& error_out) const {
    error_out.clear();
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        error_out = "Could not write self-test report: " + path.string();
        return false;
    }
    ofs << ToJson() << "\n";
    if (!ofs) {
        error_out = "Could not write self-test report: " + path.string();
        return false;
    }
    return true;
}

bool ParseSelfTestJson(std::string_view text, SelfTestReport& out, std::string& error_out) {
    out = SelfTestReport{};
    error_out.clear();
    json::Value root;
    if (!json::Parse(text, root, error_out) || !root.IsObject()) {
        if (error_out.empty()) error_out = "Self-test report is not valid JSON.";
        return false;
    }
    const json::Value* schema = root.Find("schema");
    if (schema == nullptr || !schema->IsString() || schema->string_val != "lilith.selftest.v1") {
        error_out = "Unexpected self-test schema.";
        return false;
    }
    if (const json::Value* ts = root.Find("timestamp"); ts != nullptr && ts->IsString()) out.timestamp = ts->string_val;
    if (const json::Value* comp = root.Find("completed"); comp != nullptr && comp->IsBool()) out.completed = comp->bool_val;
    const json::Value* rows = root.Find("rows");
    if (rows == nullptr || !rows->IsArray()) {
        error_out = "Self-test report has no rows.";
        return false;
    }
    for (const auto& rv : rows->array_val) {
        if (!rv.IsObject()) continue;
        SelfTestRow row;
        auto str = [&](const char* key) -> std::string {
            const json::Value* v = rv.Find(key);
            return (v != nullptr && v->IsString()) ? v->string_val : std::string();
        };
        row.id = str("id");
        row.title = str("title");
        row.status = ParseSelfTestStatus(str("status"));
        row.value = str("value");
        row.detail = str("detail");
        row.setting = str("setting");
        out.rows.push_back(std::move(row));
    }
    return true;
}

std::vector<SelfTestRow> EvaluateMemorySelfTest(const MemoryRoomInputs& in) {
    std::vector<SelfTestRow> rows;

    SelfTestRow mem;
    mem.id = "memory";
    mem.title = "Memory room";
    mem.setting = "Advanced";
    const std::string commit_txt = FormatGb(in.commit_available_bytes) + " commit available / 24.0 GB needed";
    if (in.commit_available_bytes >= kNeedCommitBytes) {
        mem.status = SelfTestStatus::kPass;
        mem.value = commit_txt;
        mem.detail = "Commit limit " + FormatGb(in.commit_limit_bytes) + ".";
    } else if (in.c_free_bytes > 0 && in.c_free_bytes < kLowDiskBytes) {
        mem.status = SelfTestStatus::kFail;
        mem.value = FormatGb(in.commit_available_bytes) + " commit (C: nearly full)";
        mem.detail = "C: has only " + FormatGb(in.c_free_bytes) + " free; the page file cannot grow to cover the shortfall.";
    } else if (in.pagefile_system_managed) {
        mem.status = SelfTestStatus::kWarn;
        mem.value = commit_txt;
        mem.detail = "The system-managed page file can grow on C: (" + FormatGb(in.c_free_bytes) + " free). Close other apps if the title runs out.";
    } else {
        mem.status = SelfTestStatus::kWarn;
        mem.value = commit_txt;
        mem.detail = "Page file is not system-managed; enlarge it so commit can reach 24 GB (C: has " +
                     FormatGb(in.c_free_bytes) + " free).";
    }
    rows.push_back(std::move(mem));

    SelfTestRow pf;
    pf.id = "pagefile";
    pf.title = "Page file";
    pf.setting = "Advanced";
    if (in.pagefile_system_managed) {
        pf.status = SelfTestStatus::kPass;
        pf.value = "System managed";
        pf.detail = "Windows grows the page file on demand.";
    } else if (in.pagefile_max_mb == 0) {
        pf.status = SelfTestStatus::kWarn;
        pf.value = "Not configured";
        pf.detail = "No page file is configured; 24 GB commit needs a page file larger than physical RAM minus free commit.";
    } else if (in.pagefile_max_mb >= 32768ULL) {
        pf.status = SelfTestStatus::kPass;
        pf.value = "Capped at " + FormatMb(in.pagefile_max_mb);
        pf.detail = "Large enough to cover the 24 GB commit need.";
    } else {
        pf.status = (in.c_free_bytes > 0 && in.c_free_bytes < kLowDiskBytes) ? SelfTestStatus::kFail : SelfTestStatus::kWarn;
        pf.value = "Capped at " + FormatMb(in.pagefile_max_mb);
        pf.detail = "Cap is below 32 GB; raise it in Windows System Properties > Advanced > Performance.";
    }
    rows.push_back(std::move(pf));

    SelfTestRow ram;
    ram.id = "ram";
    ram.title = "Physical RAM";
    const unsigned long long ram20 = 20ULL * 1024ULL * 1024ULL * 1024ULL;
    if (in.total_ram_bytes > ram20) {
        ram.status = SelfTestStatus::kPass;
        ram.value = FormatGb(in.total_ram_bytes);
        ram.detail = "More than 20 GB installed.";
    } else {
        ram.status = SelfTestStatus::kWarn;
        ram.value = FormatGb(in.total_ram_bytes) + " (20 GB or less)";
        ram.detail = "The page file must cover the rest of the 24 GB need.";
        ram.setting = "Advanced";
    }
    rows.push_back(std::move(ram));
    return rows;
}

SelfTestRow EvaluateFeatureRow(bool sm66, bool enhanced_barriers, bool mesh_shaders, bool dxr11, bool device_ok) {
    SelfTestRow row;
    row.id = "features";
    row.title = "D3D12 capabilities";
    row.setting = "Graphics";
    std::string flags;
    auto add = [&](bool ok, const char* name) {
        if (!flags.empty()) flags += ", ";
        flags += std::string(name) + (ok ? " yes" : " no");
    };
    add(sm66, "SM 6.6");
    add(enhanced_barriers, "Enhanced Barriers");
    add(mesh_shaders, "Mesh Shaders");
    add(dxr11, "DXR 1.1");
    row.value = flags;
    if (!device_ok) {
        row.status = SelfTestStatus::kFail;
        row.detail = "No D3D12 device could be created on the primary adapter.";
        return row;
    }
    if (sm66 && enhanced_barriers && mesh_shaders && dxr11) {
        row.status = SelfTestStatus::kPass;
        row.detail = "All features the compatibility runtime prefers are available.";
    } else {
        row.status = SelfTestStatus::kWarn;
        std::string missing;
        if (!sm66) missing += "Shader Model 6.6 ";
        if (!enhanced_barriers) missing += "Enhanced Barriers ";
        if (!mesh_shaders) missing += "Mesh Shaders ";
        if (!dxr11) missing += "DXR 1.1 ";
        row.detail = std::string("Missing: ") + missing + "- update the GPU driver or use the Translated path.";
    }
    return row;
}

#if defined(_WIN32)
namespace {

SelfTestRow ProbeAdapterRow(const PreflightInputs& pi) {
    SelfTestRow row;
    row.id = "adapter";
    row.title = "GPU adapter";
    row.setting = "Display";
    const double vram_gb = static_cast<double>(pi.vram_bytes) / (1024.0 * 1024.0 * 1024.0);
    if (pi.vram_bytes == 0) {
        row.status = SelfTestStatus::kWarn;
        row.value = "No adapter reported";
        row.detail = "DXGI did not report a dedicated adapter.";
        return row;
    }
    char vbuf[32];
    std::snprintf(vbuf, sizeof(vbuf), "%.1f GB", vram_gb);
    row.value = (pi.adapter_description.empty() ? std::string("Adapter") : pi.adapter_description) + " / " +
                VendorName(pi.gpu_vendor_id) + " / " + vbuf + " VRAM / driver " +
                (pi.driver_version.empty() ? std::string("unknown") : pi.driver_version);
    if (vram_gb >= 6.0) {
        row.status = SelfTestStatus::kPass;
        row.detail = "Primary adapter picked by dedicated video memory.";
    } else {
        row.status = SelfTestStatus::kWarn;
        row.detail = "Less than 6 GB VRAM; use lower texture presets.";
    }
    return row;
}

SelfTestRow ProbeReBarRow(int gpu_upload_heap) {
    SelfTestRow row;
    row.id = "rebar";
    row.title = "Resizable BAR / GPU heap";
    row.setting = "Advanced";
    if (gpu_upload_heap == 1) {
        row.status = SelfTestStatus::kPass;
        row.value = "GPU upload heap supported";
        row.detail = "Large BAR heap is available to the runtime.";
    } else if (gpu_upload_heap == 0) {
        row.status = SelfTestStatus::kWarn;
        row.value = "GPU upload heap not reported";
        row.detail = "Enable Resizable BAR / Above 4G decoding (or Smart Access Memory) in the BIOS, then re-run.";
    } else {
        row.status = SelfTestStatus::kInfo;
        row.value = "Unknown";
        row.detail = "Host doctor report not available, so the GPU upload heap state was not measured.";
    }
    return row;
}

SelfTestRow ProbeShaderCompileRow() {
    SelfTestRow row;
    row.id = "shader_compile";
    row.title = "Shader compile smoke";
    row.setting = "";
    HMODULE comp = LoadLibraryW(L"d3dcompiler_47.dll");
    if (comp == nullptr) {
        row.status = SelfTestStatus::kFail;
        row.value = "d3dcompiler_47.dll missing";
        row.detail = "Windows could not load the shader compiler.";
        return row;
    }
    using D3DCompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR,
                                          UINT, UINT, ID3DBlob**, ID3DBlob**);
    D3DCompileFn compile_fn = reinterpret_cast<D3DCompileFn>(reinterpret_cast<void*>(GetProcAddress(comp, "D3DCompile")));
    if (compile_fn == nullptr) {
        FreeLibrary(comp);
        row.status = SelfTestStatus::kFail;
        row.value = "D3DCompile unavailable";
        row.detail = "d3dcompiler_47.dll has no D3DCompile export.";
        return row;
    }
    const char* vs_src = "float4 main(float4 p : POSITION) : SV_POSITION { return p; }";
    const char* ps_src = "float4 main() : SV_TARGET { return float4(0.2, 0.4, 0.8, 1.0); }";
    const auto t0 = std::chrono::steady_clock::now();
    ID3DBlob* vs_blob = nullptr;
    ID3DBlob* ps_blob = nullptr;
    ID3DBlob* err_blob = nullptr;
    const HRESULT hr_vs = compile_fn(vs_src, std::strlen(vs_src), "selftest_vs.hlsl", nullptr, nullptr, "main", "vs_5_0",
                                      D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &vs_blob, &err_blob);
    const HRESULT hr_ps = compile_fn(ps_src, std::strlen(ps_src), "selftest_ps.hlsl", nullptr, nullptr, "main", "ps_5_0",
                                     D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &ps_blob, &err_blob);
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    const SIZE_T bytes = (vs_blob != nullptr ? vs_blob->GetBufferSize() : 0) + (ps_blob != nullptr ? ps_blob->GetBufferSize() : 0);
    if (vs_blob != nullptr) vs_blob->Release();
    if (ps_blob != nullptr) ps_blob->Release();
    if (err_blob != nullptr) err_blob->Release();
    FreeLibrary(comp);
    if (FAILED(hr_vs) || FAILED(hr_ps) || bytes == 0) {
        row.status = SelfTestStatus::kFail;
        row.value = "Compile failed";
        row.detail = "D3DCompile could not build the smoke shaders (hr 0x" + std::to_string(static_cast<unsigned long>(hr_vs)) + ").";
        return row;
    }
    row.value = "vs_5_0 + ps_5_0 in " + std::to_string(elapsed_ms) + " ms";
    if (elapsed_ms > 2000) {
        row.status = SelfTestStatus::kWarn;
        row.detail = "Compiled " + std::to_string(bytes) + " bytes but took over 2 seconds.";
    } else {
        row.status = SelfTestStatus::kPass;
        row.detail = "Compiled " + std::to_string(bytes) + " bytes of DXBC.";
    }
    return row;
}

SelfTestRow ProbePresentRow() {
    SelfTestRow row;
    row.id = "present";
    row.title = "Present smoke test";
    row.setting = "Display";
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"LilithSelfTestPresent";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"lilith-selftest", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64,
                                nullptr, nullptr, wc.hInstance, nullptr);
    if (hwnd == nullptr) {
        row.status = SelfTestStatus::kWarn;
        row.value = "Hidden window could not be created";
        row.detail = "Present test unavailable in this session.";
        return row;
    }
    IDXGIFactory4* factory = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    IDXGISwapChain1* swap = nullptr;
    HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
    if (SUCCEEDED(hr)) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr = device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue));
    }
    if (SUCCEEDED(hr)) {
        DXGI_SWAP_CHAIN_DESC1 scd{};
        scd.Width = 64;
        scd.Height = 64;
        scd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        scd.SampleDesc.Count = 1;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.BufferCount = 2;
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = factory->CreateSwapChainForHwnd(queue, hwnd, &scd, nullptr, nullptr, &swap);
    }
    if (FAILED(hr) || swap == nullptr) {
        row.status = SelfTestStatus::kWarn;
        row.value = "Swap chain unavailable";
        row.detail = "Could not create a swap chain (headless or remote session?).";
    } else {
        const int frames = 6;
        const auto t0 = std::chrono::steady_clock::now();
        bool all_ok = true;
        for (int i = 0; i < frames; ++i) {
            if (FAILED(swap->Present(1, 0))) {
                all_ok = false;
                break;
            }
            Sleep(16);
        }
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        row.value = std::to_string(frames) + " frames in " + std::to_string(elapsed_ms) + " ms";
        if (all_ok) {
            row.status = SelfTestStatus::kPass;
            row.detail = "Presented " + std::to_string(frames) + " paced frames (64x64 flip model).";
        } else {
            row.status = SelfTestStatus::kWarn;
            row.detail = "Present failed during the smoke loop.";
        }
    }
    if (swap != nullptr) swap->Release();
    if (queue != nullptr) queue->Release();
    if (device != nullptr) device->Release();
    if (factory != nullptr) factory->Release();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return row;
}

SelfTestRow ProbeFeatureSelfTest(const PreflightInputs& pi) {
    const bool any_feature = pi.sm66 || pi.enhanced_barriers || pi.mesh_shaders || pi.dxr11;
    return EvaluateFeatureRow(pi.sm66, pi.enhanced_barriers, pi.mesh_shaders, pi.dxr11, any_feature);
}

}  // namespace
#endif

SelfTestReport RunSelfTest(const std::vector<std::string>& extra_excluded_dirs, int gpu_upload_heap) {
    SelfTestReport rep;
    rep.completed = true;
    rep.timestamp = UtcNowCompact();
#if defined(_WIN32)
    PreflightInputs pi;
    ProbePreflightInputs(pi, extra_excluded_dirs);

    rep.rows.push_back(ProbeAdapterRow(pi));
    rep.rows.push_back(ProbeFeatureSelfTest(pi));
    rep.rows.push_back(ProbeReBarRow(gpu_upload_heap));
    rep.rows.push_back(ProbeShaderCompileRow());
    rep.rows.push_back(ProbePresentRow());

    MemoryRoomInputs mi;
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        mi.total_ram_bytes = ms.ullTotalPhys;
        mi.commit_available_bytes = ms.ullAvailPageFile;
        mi.commit_limit_bytes = ms.ullTotalPageFile;
    }
    mi.pagefile_system_managed = pi.pagefile_system_managed;
    mi.pagefile_max_mb = pi.pagefile_max_mb;
    mi.c_free_bytes = pi.c_free_bytes;
    const auto mem_rows = EvaluateMemorySelfTest(mi);
    rep.rows.insert(rep.rows.end(), mem_rows.begin(), mem_rows.end());
#else
    (void)extra_excluded_dirs;
    (void)gpu_upload_heap;
    SelfTestRow row;
    row.id = "platform";
    row.title = "Check my PC";
    row.status = SelfTestStatus::kInfo;
    row.value = "Unavailable";
    row.detail = "The self-test probes are only implemented on Windows.";
    rep.rows.push_back(std::move(row));
#endif
    return rep;
}

bool RunSelfTestProcess(
    const std::filesystem::path& launcher_exe,
    const std::filesystem::path& json_out,
    int gpu_upload_heap,
    unsigned int timeout_ms,
    SelfTestReport& out,
    std::string& error_out) {
    error_out.clear();
#if defined(_WIN32)
    if (launcher_exe.empty()) {
        error_out = "Launcher path is unknown.";
        return false;
    }
    std::error_code ec;
    if (json_out.has_parent_path()) std::filesystem::create_directories(json_out.parent_path(), ec);
    std::filesystem::remove(json_out, ec);

    std::wstring cmd = L"\"" + launcher_exe.wstring() + L"\" --self-test-json \"" + json_out.wstring() + L"\" --gpu-upload-heap " +
                       std::to_wstring(gpu_upload_heap);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pinfo{};
    std::vector<wchar_t> mutable_cmd(cmd.begin(), cmd.end());
    mutable_cmd.push_back(L'\0');
    if (!CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pinfo)) {
        error_out = "Could not start the self-test helper process.";
        return false;
    }
    const DWORD wait = WaitForSingleObject(pinfo.hProcess, timeout_ms);
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(pinfo.hProcess, 1);
        CloseHandle(pinfo.hThread);
        CloseHandle(pinfo.hProcess);
        error_out = "Self-test timed out.";
        return false;
    }
    DWORD code = 1;
    GetExitCodeProcess(pinfo.hProcess, &code);
    CloseHandle(pinfo.hThread);
    CloseHandle(pinfo.hProcess);
    if (code != 0) {
        error_out = "Self-test helper exited with code " + std::to_string(code) + ".";
        return false;
    }
    std::ifstream ifs(json_out, std::ios::binary);
    if (!ifs.is_open()) {
        error_out = "Self-test helper wrote no report.";
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (!ParseSelfTestJson(text, out, error_out)) return false;
    return true;
#else
    (void)launcher_exe;
    (void)json_out;
    (void)gpu_upload_heap;
    (void)timeout_ms;
    (void)out;
    error_out = "Self-test is only supported on Windows.";
    return false;
#endif
}

}  // namespace lilith
