// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "blackwall_logo_data.hpp"
#include "lilith_compat_ini.hpp"
#include "lilith_config.hpp"
#include "lilith_i18n.hpp"
#include "lilith_import.hpp"
#include "lilith_multiplayer.hpp"
#include "lilith_preflight.hpp"
#include "lilith_mods.hpp"
#include "lilith_market.hpp"
#include "lilith_shaders.hpp"
#include "lilith_benchmark.hpp"
#include "lilith_selftest.hpp"
#include "lilith_diag.hpp"
#include "lilith_env.hpp"
#include "lilith_runner.hpp"
#include "lilith_update.hpp"
#include "lilith_scaffold.hpp"

#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

constexpr int kDefaultBaseWidth = 1160;
constexpr int kDefaultBaseHeight = 720;
constexpr int kMinBaseWidth = 960;
constexpr int kMinBaseHeight = 620;

// Blackwall Obsidian & Crimson glass palette (high contrast on dark glass).
constexpr std::uint32_t kColBg = 0x060608FFU;
constexpr std::uint32_t kColSurfaceGlass = 0x13131BFFU;
constexpr std::uint32_t kColTrack = 0x0E0E14FFU;
constexpr std::uint32_t kColRowHover = 0x20202AFFU;
constexpr std::uint32_t kColInputBg = 0x1B1B25FFU;
constexpr std::uint32_t kColBorderSoft = 0x363646FFU;
constexpr std::uint32_t kColWhite = 0xF8F8FCFFU;
constexpr std::uint32_t kColInkDark = 0x0A0A0DFFU;
constexpr std::uint32_t kColTextMuted = 0xB8B8C6FFU;
constexpr std::uint32_t kColTextSub = 0xE0E0EAFFU;
constexpr std::uint32_t kColCrimson = 0xE50914FFU;
constexpr std::uint32_t kColCrimsonHot = 0xFF2430FFU;
constexpr std::uint32_t kColCrimsonDeep = 0x5E0B13FFU;
constexpr std::uint32_t kColOk = 0x4ADE80FFU;
constexpr std::uint32_t kColWarn = 0xFBBF24FFU;
constexpr std::uint32_t kColInfo = 0x22D3EEFFU;
constexpr std::uint32_t kColFail = 0xF87171FFU;
constexpr std::uint32_t kColStage = 0xE879F9FFU;

enum class TopTab {
    kPlay = 0,
    kSettings = 1,
    kSaves = 2,
    kMods = 3,
    kSystem = 4,
    kTools = 5,
    kMultiplayer = 7,
    kBenchmark = 8,
};

enum class SettingsSubTab {
    kGraphics = 0,
    kDisplay = 1,
    kControls = 2,
    kGame = 3,
    kLauncher = 4,
    kAdvanced = 5,
};

enum class SystemSubTab {
    kHealth = 0,
    kConsole = 1,
    kSelfTest = 2,
};

enum class ConsoleFilter {
    kAll = 0,
    kWarnings = 1,
    kErrors = 2,
};

struct FontSet {
    ImFont* body = nullptr;
    ImFont* body_bold = nullptr;
    ImFont* small = nullptr;
    ImFont* title = nullptr;
    ImFont* page = nullptr;
    ImFont* hero = nullptr;
    ImFont* mono = nullptr;
};

ImVec4 Rgba(std::uint32_t rgba, float alpha_mul = 1.0f) {
    float c[4] = {};
    lilith::RgbaToFloat4(rgba, c);
    c[3] *= alpha_mul;
    return ImVec4(c[0], c[1], c[2], c[3]);
}

ImU32 Col(std::uint32_t rgba, float alpha_mul = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(Rgba(rgba, alpha_mul));
}

ImVec4 SignalVec4(lilith::LogSignal sig) {
    switch (sig) {
        case lilith::LogSignal::kInfo: return Rgba(kColInfo);
        case lilith::LogSignal::kWarn: return Rgba(kColWarn);
        case lilith::LogSignal::kStage: return Rgba(kColStage);
        case lilith::LogSignal::kPass: return Rgba(kColOk);
        case lilith::LogSignal::kFail:
        case lilith::LogSignal::kStderr: return Rgba(kColFail);
        case lilith::LogSignal::kStdout: return Rgba(kColWhite);
    }
    return Rgba(kColWhite);
}

void ApplyBlackwallStyle(ImGuiStyle& style, float scale) {
    style = ImGuiStyle();
    ImGui::StyleColorsDark(&style);
    style.WindowRounding = 0.0f;
    style.ChildRounding = 16.0f;
    style.PopupRounding = 14.0f;
    style.FrameRounding = 10.0f;
    style.GrabRounding = 999.0f;
    style.ScrollbarRounding = 999.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.FramePadding = ImVec2(14.0f, 9.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ScrollbarSize = 6.0f;

    style.Colors[ImGuiCol_WindowBg] = Rgba(kColBg);
    style.Colors[ImGuiCol_ChildBg] = Rgba(kColSurfaceGlass, 0.86f);
    style.Colors[ImGuiCol_PopupBg] = Rgba(0x14141AFFU, 0.96f);
    style.Colors[ImGuiCol_Border] = Rgba(0xFFFFFF20U);
    style.Colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_FrameBg] = Rgba(kColInputBg);
    style.Colors[ImGuiCol_FrameBgHovered] = Rgba(0x1E1E27FFU);
    style.Colors[ImGuiCol_FrameBgActive] = Rgba(0x262630FFU);
    style.Colors[ImGuiCol_Text] = Rgba(kColWhite);
    style.Colors[ImGuiCol_TextDisabled] = Rgba(kColTextMuted);
    style.Colors[ImGuiCol_Button] = Rgba(kColInputBg);
    style.Colors[ImGuiCol_ButtonHovered] = Rgba(0x23232DFFU);
    style.Colors[ImGuiCol_ButtonActive] = Rgba(0x2E2E3AFFU);
    style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    style.Colors[ImGuiCol_ScrollbarGrab] = Rgba(0xFFFFFF28U);
    style.Colors[ImGuiCol_ScrollbarGrabHovered] = Rgba(0xFFFFFF44U);
    style.Colors[ImGuiCol_ScrollbarGrabActive] = Rgba(kColCrimson);
    style.Colors[ImGuiCol_Header] = Rgba(0x202029FFU);
    style.Colors[ImGuiCol_HeaderHovered] = Rgba(0x2A2A36FFU);
    style.Colors[ImGuiCol_HeaderActive] = Rgba(kColCrimson, 0.35f);
    style.Colors[ImGuiCol_NavHighlight] = Rgba(kColCrimson);
    style.Colors[ImGuiCol_TextSelectedBg] = Rgba(kColCrimson, 0.35f);

    style.ScaleAllSizes(lilith::ClampDpiScale(scale));
}

ImFont* LoadFont(ImGuiIO& io, const char* const* list, std::size_t n, float px,
                  const ImWchar* ranges = nullptr, const char* const* cjk_fallback = nullptr,
                  std::size_t cjk_n = 0, const ImWchar* cjk_ranges = nullptr) {
    std::error_code ec;
    ImFont* loaded = nullptr;
    for (std::size_t i = 0; i < n; ++i) {
        if (std::filesystem::exists(list[i], ec) && !ec) {
            ImFontConfig fc;
            fc.SizePixels = px;
            fc.OversampleH = 2;
            fc.OversampleV = 2;
            if (ImFont* f = io.Fonts->AddFontFromFileTTF(list[i], px, &fc, ranges)) {
                loaded = f;
                break;
            }
        }
    }
    if (loaded != nullptr && cjk_fallback != nullptr && cjk_ranges != nullptr) {
        for (std::size_t i = 0; i < cjk_n; ++i) {
            if (std::filesystem::exists(cjk_fallback[i], ec) && !ec) {
                ImFontConfig mc;
                mc.MergeMode = true;
                mc.SizePixels = px;
                mc.OversampleH = 1;
                mc.OversampleV = 1;
                if (io.Fonts->AddFontFromFileTTF(cjk_fallback[i], px, &mc, cjk_ranges) != nullptr) {
                    break;
                }
            }
        }
    }
    return loaded;
}

FontSet RebuildFonts(ImGuiIO& io, SDL_Renderer* renderer, float layout_scale, float density, bool recreate) {
    io.Fonts->Clear();
    const float rs = lilith::ClampDpiScale(layout_scale * density);
    const std::string& lang = lilith::i18n::GetActiveLanguage();

    static ImVector<ImWchar> s_base_ranges;
    s_base_ranges.clear();
    ImFontGlyphRangesBuilder builder;
    static const ImWchar kLatinExtRanges[] = {
        0x0020, 0x024F,  // Basic Latin, Latin-1 Supplement, Latin Extended-A/B (pl, tr, etc.)
        0x1E00, 0x1EFF,  // Latin Extended Additional (vi)
        0x2000, 0x206F,  // General Punctuation
        0x2190, 0x2193,  // Arrows
        0,
    };
    builder.AddRanges(kLatinExtRanges);
    if (lang == "ru") {
        builder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
    } else if (lang == "vi") {
        builder.AddRanges(io.Fonts->GetGlyphRangesVietnamese());
    } else if (lang == "ar") {
        static const ImWchar kArabicRanges[] = {
            0x0600, 0x06FF,
            0x0750, 0x077F,
            0xFB50, 0xFDFF,
            0xFE70, 0xFEFF,
            0,
        };
        builder.AddRanges(kArabicRanges);
    }
    builder.BuildRanges(&s_base_ranges);

    const ImWchar* cjk_ranges = nullptr;
#if defined(_WIN32)
    const char* cjk_ja[] = {"C:\\Windows\\Fonts\\YuGothR.ttc", "C:\\Windows\\Fonts\\msgothic.ttc"};
    const char* cjk_ko[] = {"C:\\Windows\\Fonts\\malgun.ttf"};
    const char* cjk_sc[] = {"C:\\Windows\\Fonts\\msyh.ttc"};
    const char* cjk_tc[] = {"C:\\Windows\\Fonts\\msjh.ttc", "C:\\Windows\\Fonts\\msyh.ttc"};
#else
    const char* cjk_ja[] = {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc"};
    const char* cjk_ko[] = {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc"};
    const char* cjk_sc[] = {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc"};
    const char* cjk_tc[] = {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc"};
#endif
    const char* const* cjk_fonts = nullptr;
    std::size_t cjk_count = 0;
    if (lang == "ja") {
        cjk_fonts = cjk_ja; cjk_count = std::size(cjk_ja);
        cjk_ranges = io.Fonts->GetGlyphRangesJapanese();
    } else if (lang == "ko") {
        cjk_fonts = cjk_ko; cjk_count = std::size(cjk_ko);
        cjk_ranges = io.Fonts->GetGlyphRangesKorean();
    } else if (lang == "zh-CN") {
        cjk_fonts = cjk_sc; cjk_count = std::size(cjk_sc);
        cjk_ranges = io.Fonts->GetGlyphRangesChineseSimplifiedCommon();
    } else if (lang == "zh-TW") {
        cjk_fonts = cjk_tc; cjk_count = std::size(cjk_tc);
        cjk_ranges = io.Fonts->GetGlyphRangesChineseFull();
    }

#if defined(_WIN32)
    const char* reg[] = {"C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf"};
    const char* semi[] = {"C:\\Windows\\Fonts\\seguisb.ttf", "C:\\Windows\\Fonts\\segoeuib.ttf", "C:\\Windows\\Fonts\\arialbd.ttf"};
    const char* bold[] = {"C:\\Windows\\Fonts\\segoeuib.ttf", "C:\\Windows\\Fonts\\seguisb.ttf", "C:\\Windows\\Fonts\\arialbd.ttf"};
    const char* mono[] = {"C:\\Windows\\Fonts\\consola.ttf", "C:\\Windows\\Fonts\\lucon.ttf"};
#else
    const char* reg[] = {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf"};
    const char* semi[] = {"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"};
    const char* bold[] = {"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"};
    const char* mono[] = {"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/TTF/DejaVuSansMono.ttf"};
#endif

    FontSet f;
    f.body = LoadFont(io, reg, std::size(reg), std::round(20.0f * rs), s_base_ranges.Data, cjk_fonts, cjk_count, cjk_ranges);
    if (f.body == nullptr) {
        ImFontConfig fc;
        fc.SizePixels = std::round(20.0f * rs);
        f.body = io.Fonts->AddFontDefault(&fc);
    }
    f.body_bold = LoadFont(io, semi, std::size(semi), std::round(20.0f * rs), s_base_ranges.Data, cjk_fonts, cjk_count, cjk_ranges);
    if (f.body_bold == nullptr) f.body_bold = f.body;
    f.small = LoadFont(io, reg, std::size(reg), std::round(16.5f * rs), s_base_ranges.Data, cjk_fonts, cjk_count, cjk_ranges);
    if (f.small == nullptr) f.small = f.body;
    f.title = LoadFont(io, bold, std::size(bold), std::round(24.0f * rs), s_base_ranges.Data, cjk_fonts, cjk_count, cjk_ranges);
    if (f.title == nullptr) f.title = f.body_bold;
    f.page = LoadFont(io, bold, std::size(bold), std::round(40.0f * rs), s_base_ranges.Data, cjk_fonts, cjk_count, cjk_ranges);
    if (f.page == nullptr) f.page = f.title;
    f.hero = LoadFont(io, bold, std::size(bold), std::round(52.0f * rs), s_base_ranges.Data, cjk_fonts, cjk_count, cjk_ranges);
    if (f.hero == nullptr) f.hero = f.page;
    f.mono = LoadFont(io, mono, std::size(mono), std::round(16.5f * rs), s_base_ranges.Data, cjk_fonts, cjk_count, cjk_ranges);
    if (f.mono == nullptr) f.mono = f.body;

    io.Fonts->Build();
    io.FontGlobalScale = 1.0f / lilith::ClampDpiScale(density);
    if (recreate && renderer != nullptr) {
        ImGui_ImplSDLRenderer3_DestroyDeviceObjects();
        ImGui_ImplSDLRenderer3_CreateDeviceObjects();
    }
    return f;
}

void EnableDarkTitleBar(SDL_Window* window) {
#if defined(_WIN32)
    if (window == nullptr) return;
    HWND hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (hwnd == nullptr) return;
    HMODULE dwmapi = LoadLibraryA("dwmapi.dll");
    if (dwmapi == nullptr) return;
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    if (auto fn = reinterpret_cast<Fn>(GetProcAddress(dwmapi, "DwmSetWindowAttribute"))) {
        const BOOL on = TRUE;
        fn(hwnd, 20, &on, sizeof(on));
        const DWORD round_pref = 2; // DWMWCP_ROUND
        fn(hwnd, 33, &round_pref, sizeof(round_pref));
    }
    FreeLibrary(dwmapi);
#else
    (void)window;
#endif
}

// The custom-chrome window is borderless, so Windows/SDL do not keep a
// reliable maximized flag for it. Track maximized state ourselves and fill the
// usable display area instead of using the native maximize button.
bool g_lilith_maximized = false;
int g_lilith_restore_x = 0;
int g_lilith_restore_y = 0;
int g_lilith_restore_w = kDefaultBaseWidth;
int g_lilith_restore_h = kDefaultBaseHeight;

void ApplyLilithMaximize(SDL_Window* window, bool maximize) {
    if (window == nullptr) return;
    if (maximize) {
        if (!g_lilith_maximized) {
            SDL_GetWindowPosition(window, &g_lilith_restore_x, &g_lilith_restore_y);
            SDL_GetWindowSize(window, &g_lilith_restore_w, &g_lilith_restore_h);
        }
        SDL_Rect usable{};
        const SDL_DisplayID display = SDL_GetDisplayForWindow(window);
        if (display != 0 && SDL_GetDisplayUsableBounds(display, &usable) &&
            usable.w > 0 && usable.h > 0) {
            SDL_SetWindowPosition(window, usable.x, usable.y);
            SDL_SetWindowSize(window, usable.w, usable.h);
        } else {
            SDL_MaximizeWindow(window);
        }
        g_lilith_maximized = true;
    } else {
        if (g_lilith_maximized) {
            SDL_SetWindowPosition(window, g_lilith_restore_x, g_lilith_restore_y);
            SDL_SetWindowSize(window, g_lilith_restore_w, g_lilith_restore_h);
        }
        g_lilith_maximized = false;
    }
}

void MaximizeLilithWindow(SDL_Window* window) { ApplyLilithMaximize(window, true); }
void RestoreLilithWindow(SDL_Window* window) { ApplyLilithMaximize(window, false); }

bool IsLilithMaximized(SDL_Window* /*window*/) { return g_lilith_maximized; }

struct HitRect {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    bool Contains(float x, float y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};

struct HitTestState {
    float drag_bar_h = 68.0f;
    float resize_margin = 6.0f;
    bool maximized = false;
    HitRect nav_rect{};
    HitRect eng_rect{};
    HitRect win_btns_rect{};
};

SDL_HitTestResult SDLCALL LilithHitTest(SDL_Window* win, const SDL_Point* pt, void* data) {
    const auto* st = static_cast<const HitTestState*>(data);
    if (win == nullptr || pt == nullptr || st == nullptr) return SDL_HITTEST_NORMAL;
    int w = 0, h = 0;
    SDL_GetWindowSize(win, &w, &h);
    const float x = static_cast<float>(pt->x);
    const float y = static_cast<float>(pt->y);

    if (!st->maximized && w > 0 && h > 0) {
        const float m = st->resize_margin;
        const bool left = x < m;
        const bool right = x >= static_cast<float>(w) - m;
        const bool top = y < m;
        const bool bottom = y >= static_cast<float>(h) - m;
        if (top && left) return SDL_HITTEST_RESIZE_TOPLEFT;
        if (top && right) return SDL_HITTEST_RESIZE_TOPRIGHT;
        if (bottom && left) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
        if (bottom && right) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
        if (top) return SDL_HITTEST_RESIZE_TOP;
        if (bottom) return SDL_HITTEST_RESIZE_BOTTOM;
        if (left) return SDL_HITTEST_RESIZE_LEFT;
        if (right) return SDL_HITTEST_RESIZE_RIGHT;
    }

    if (y < st->drag_bar_h) {
        if (st->nav_rect.Contains(x, y) || st->eng_rect.Contains(x, y) || st->win_btns_rect.Contains(x, y)) {
            return SDL_HITTEST_NORMAL;
        }
        return SDL_HITTEST_DRAGGABLE;
    }
    return SDL_HITTEST_NORMAL;
}

bool DrawWindowControlButton(const char* id, int kind, bool maximized, ImVec2 pos, ImVec2 sz, float s) {
    // kind: 0 = minimize, 1 = maximize/restore, 2 = close
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("wbtn", sz);
    const bool hov = ImGui::IsItemHovered();
    const bool act = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(pos.x + sz.x, pos.y + sz.y);
    if (hov || act) {
        const std::uint32_t bg_col = (kind == 2) ? (act ? 0x9E0810FFU : kColCrimson) : kColWhite;
        const float bg_a = (kind == 2) ? 0.90f : (act ? 0.18f : 0.11f);
        dl->AddRectFilled(pos, p1, Col(bg_col, bg_a), 8.0f * s);
    }
    const ImU32 fg = Col(hov ? kColWhite : kColTextSub, hov ? 1.0f : 0.90f);
    const ImVec2 c(pos.x + sz.x * 0.5f, pos.y + sz.y * 0.5f);
    const float r = 4.6f * s;
    const float sw = (std::max)(1.0f, 1.25f * s);
    if (kind == 0) {
        dl->AddLine(ImVec2(c.x - r, c.y + 0.5f * s), ImVec2(c.x + r, c.y + 0.5f * s), fg, sw);
    } else if (kind == 1) {
        if (maximized) {
            dl->AddRect(ImVec2(c.x - r + 2.0f * s, c.y - r), ImVec2(c.x + r, c.y + r - 2.0f * s), fg, 1.0f * s, 0, sw);
            dl->AddRectFilled(ImVec2(c.x - r, c.y - r + 2.0f * s), ImVec2(c.x + r - 2.0f * s, c.y + r), Col(kColBg, 0.55f), 1.0f * s);
            dl->AddRect(ImVec2(c.x - r, c.y - r + 2.0f * s), ImVec2(c.x + r - 2.0f * s, c.y + r), fg, 1.0f * s, 0, sw);
        } else {
            dl->AddRect(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), fg, 1.0f * s, 0, sw);
        }
    } else {
        dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), fg, sw);
        dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), fg, sw);
    }
    ImGui::PopID();
    return clicked;
}

SDL_Surface* CreateIcon() {
    const auto rgba = lilith::brand::DecodeQoiRgba(
        lilith::brand::kIconQoiData, sizeof(lilith::brand::kIconQoiData),
        lilith::brand::kIconWidth, lilith::brand::kIconHeight);
    SDL_Surface* tmp = SDL_CreateSurfaceFrom(
        lilith::brand::kIconWidth, lilith::brand::kIconHeight,
        SDL_PIXELFORMAT_RGBA32, const_cast<std::uint8_t*>(rgba.data()),
        lilith::brand::kIconWidth * 4);
    if (tmp == nullptr) return nullptr;
    SDL_Surface* owned = SDL_DuplicateSurface(tmp);
    SDL_DestroySurface(tmp);
    return owned;
}

SDL_Texture* CreateRgbaTexture(SDL_Renderer* renderer, const unsigned char* qoi_data, std::size_t qoi_size, int w, int h) {
    if (renderer == nullptr) return nullptr;
    const auto rgba = lilith::brand::DecodeQoiRgba(qoi_data, qoi_size, w, h);
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    if (tex == nullptr) return nullptr;
    if (!SDL_UpdateTexture(tex, nullptr, rgba.data(), w * 4)) {
        SDL_DestroyTexture(tex);
        return nullptr;
    }
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    return tex;
}

void DrawSmallBrandMark(ImDrawList* dl, ImVec2 pos, float sz, SDL_Texture* icon_tex) {
    if (icon_tex != nullptr) {
        dl->AddImage(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(icon_tex)),
                     pos, ImVec2(pos.x + sz, pos.y + sz));
        return;
    }
    const float r = sz * 0.28f;
    dl->AddRectFilled(pos, ImVec2(pos.x + sz, pos.y + sz), Col(kColCrimson), r);
    dl->AddRectFilledMultiColor(pos, ImVec2(pos.x + sz, pos.y + sz),
                                Col(kColCrimsonHot, 0.45f), Col(kColCrimson, 0.0f),
                                Col(0x00000000U), Col(0x00000000U));
}

void DrawAmbientBackdrop(ImDrawList* dl, ImVec2 w0, ImVec2 w1, float s, bool hero_mode, float time_s, SDL_Texture* logo_tex) {
    const float w = w1.x - w0.x;
    const float h = w1.y - w0.y;
    const float pulse = 0.92f + 0.08f * std::sin(time_s * 1.15f);

    // Rich obsidian -> deep crimson horizon base gradient.
    const std::uint32_t top_l = 0x050508FFU;
    const std::uint32_t top_r = 0x120609FFU;
    const std::uint32_t bot_l = 0x0B0507FFU;
    const std::uint32_t bot_r = hero_mode ? 0x26080EFFU : 0x12060AFFU;
    dl->AddRectFilledMultiColor(w0, w1, Col(top_l), Col(top_r), Col(bot_r), Col(bot_l));

    // Smooth radial crimson glow centered behind the monolith mark.
    const ImVec2 cx(w0.x + w * 0.50f,
                    w0.y + h * (hero_mode ? 0.44f : 0.46f));
    const float max_r = (std::min)(w, h) * (hero_mode ? 0.66f : 0.52f);
    const int rings = 14;
    for (int i = rings; i >= 1; --i) {
        const float t = static_cast<float>(i) / static_cast<float>(rings);
        const float a = (hero_mode ? 0.048f : 0.022f) * (1.0f - t * 0.75f) * pulse;
        dl->AddCircleFilled(cx, max_r * t, Col(kColCrimson, a), 64);
    }

    // Subtle specular cool-white core behind center beam.
    for (int i = 5; i >= 1; --i) {
        const float t = static_cast<float>(i) / 5.0f;
        const float a = (hero_mode ? 0.032f : 0.012f) * (1.0f - t * 0.7f);
        dl->AddCircleFilled(cx, max_r * 0.26f * t, Col(kColWhite, a), 48);
    }

    // Subtle starfield / obsidian dust dots (deterministic, zero RNG overhead).
    const int dust = 42;
    for (int i = 0; i < dust; ++i) {
        const float u = std::fmod(static_cast<float>(i) * 0.6180339f + 0.13f, 1.0f);
        const float v = std::fmod(static_cast<float>(i) * 0.3819660f + 0.07f, 0.78f);
        const float a = (0.08f + 0.10f * std::sin(time_s * 0.7f + static_cast<float>(i))) *
                        (hero_mode ? 1.0f : 0.4f);
        dl->AddCircleFilled(ImVec2(w0.x + u * w, w0.y + v * h), (i % 5 == 0 ? 1.8f : 1.0f) * s,
                            Col(i % 7 == 0 ? kColCrimsonHot : kColWhite, a), 8);
    }

    // Blackwall website iceberg emblem geometry (waterline sits at y=178/512 in blackwall-logo.svg).
    const float eh = std::clamp(h * (hero_mode ? 0.68f : 0.48f), 320.0f * s, (hero_mode ? 640.0f : 440.0f) * s);
    const ImVec2 e0(cx.x - eh * 0.5f, cx.y - eh * 0.48f);
    const ImVec2 e1(e0.x + eh, e0.y + eh);

    // Razor horizontal crimson light flare aligned directly to the iceberg waterline.
    const float beam_y = e0.y + eh * (178.0f / 512.0f);
    const float ba = hero_mode ? 1.0f : 0.30f;
    dl->AddRectFilledMultiColor(
        ImVec2(w0.x, beam_y - 26.0f * s), ImVec2(w1.x, beam_y),
        Col(kColCrimson, 0.0f), Col(kColCrimson, 0.0f),
        Col(kColCrimson, 0.13f * ba * pulse), Col(kColCrimson, 0.06f * ba * pulse));
    dl->AddRectFilledMultiColor(
        ImVec2(w0.x, beam_y), ImVec2(w1.x, beam_y + 26.0f * s),
        Col(kColCrimson, 0.06f * ba * pulse), Col(kColCrimson, 0.13f * ba * pulse),
        Col(kColCrimson, 0.0f), Col(kColCrimson, 0.0f));
    dl->AddLine(ImVec2(w0.x + 20.0f * s, beam_y), ImVec2(w1.x - 20.0f * s, beam_y),
                Col(kColCrimsonHot, 0.40f * ba * pulse), 1.4f * s);
    dl->AddLine(ImVec2(cx.x - eh * 0.46f, beam_y), ImVec2(cx.x + eh * 0.46f, beam_y),
                Col(kColWhite, 0.52f * ba * pulse), 1.2f * s);

    // Render blackwall-logo.svg iceberg emblem on top of the horizon glow.
    const float logo_alpha = hero_mode ? 0.98f : 0.22f;
    if (logo_tex != nullptr) {
        const ImU32 tint = Col(0xFFFFFFFFU, logo_alpha);
        dl->AddImage(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(logo_tex)),
                     e0, e1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
    }

    // Quiet bottom horizon reflection bars on the Play page.
    if (hero_mode) {
        const float base_y = e1.y + 4.0f * s;
        for (int i = 0; i < 4; ++i) {
            const float ry = base_y + static_cast<float>(i) * 14.0f * s;
            const float hw = (132.0f - static_cast<float>(i) * 24.0f) * s;
            const float rx_off = static_cast<float>((i % 2 == 0) ? -10 : 12) * s;
            dl->AddRectFilled(
                ImVec2(cx.x - hw + rx_off, ry),
                ImVec2(cx.x + hw + rx_off, ry + 3.5f * s),
                Col(i < 2 ? kColCrimsonHot : kColWhite, 0.14f - static_cast<float>(i) * 0.025f),
                3.0f * s);
        }
    }
}

bool DrawCapsuleToggle(const char* id, bool* value, float scale) {
    ImGui::PushID(id);
    const float w = 46.0f * scale;
    const float h = 25.0f * scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("tgl", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    if (clicked) *value = !(*value);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p0.x + w, p0.y + h);
    const float r = h * 0.5f;
    const std::uint32_t track = *value ? (hovered ? kColCrimsonHot : kColCrimson)
                                       : (hovered ? 0x2F2F3BFFU : 0x23232DFFU);
    dl->AddRectFilled(p0, p1, Col(track), r);
    dl->AddRect(p0, p1, Col(*value ? kColCrimsonHot : kColWhite, *value ? 0.45f : 0.16f), r, 0, 1.0f);
    const float knob_r = (h - 6.0f * scale) * 0.5f;
    const float knob_x = *value ? (p1.x - 3.0f * scale - knob_r) : (p0.x + 3.0f * scale + knob_r);
    dl->AddCircleFilled(ImVec2(knob_x, p0.y + r), knob_r, Col(kColWhite), 24);
    ImGui::PopID();
    return clicked;
}

int DrawSegmentedControl(const char* id, const char* const* labels, int count, int current, float width, float height, float scale, ImFont* font) {
    ImGui::PushID(id);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + width, p0.y + height);
    const float r = height * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, Col(kColTrack, 0.92f), r);
    dl->AddRect(p0, p1, Col(kColWhite, 0.12f), r, 0, 1.0f);

    const float pad = 3.5f * scale;
    const float seg_w = (width - pad * 2.0f) / static_cast<float>(count);
    int next = current;

    for (int i = 0; i < count; ++i) {
        const ImVec2 s0(p0.x + pad + seg_w * static_cast<float>(i), p0.y + pad);
        const ImVec2 s1(s0.x + seg_w, p1.y - pad);
        ImGui::SetCursorScreenPos(s0);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("seg", ImVec2(seg_w, height - pad * 2.0f))) {
            next = i;
        }
        const bool hov = ImGui::IsItemHovered();
        const bool sel = (i == current);
        if (sel) {
            dl->AddRectFilled(s0, s1, Col(kColWhite), (height - pad * 2.0f) * 0.5f);
        } else if (hov) {
            dl->AddRectFilled(s0, s1, Col(kColWhite, 0.08f), (height - pad * 2.0f) * 0.5f);
        }
        ImGui::PushFont(font);
        const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        dl->AddText(ImVec2(s0.x + (seg_w - ts.x) * 0.5f, s0.y + ((s1.y - s0.y) - ts.y) * 0.5f),
                    Col(sel ? kColInkDark : (hov ? kColWhite : kColTextSub)), labels[i]);
        ImGui::PopFont();
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::PopID();
    return next;
}

bool DrawBigPlayButton(const char* id, const char* label, ImVec2 sz, bool danger_stop, ImFont* font, float scale, bool white_style, bool show_icon = true) {
    ImGui::PushID(id);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("play_cta", sz);
    const bool hov = ImGui::IsItemHovered();
    const bool act = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
    const float r = sz.y * 0.5f;

    if (danger_stop) {
        dl->AddRectFilled(p0, p1, Col(act ? 0x9E0810FFU : hov ? kColCrimsonHot : kColCrimson), r);
        dl->AddRect(p0, p1, Col(kColWhite, 0.25f), r, 0, 1.0f);
    } else if (white_style) {
        if (hov) {
            dl->AddRectFilled(ImVec2(p0.x - 4.0f * scale, p0.y - 3.0f * scale),
                              ImVec2(p1.x + 4.0f * scale, p1.y + 4.0f * scale),
                              Col(kColCrimson, 0.28f), r + 4.0f * scale);
        }
        dl->AddRectFilled(p0, p1, Col(act ? 0xD8D8E2FFU : hov ? 0xFFFFFFFFU : kColWhite), r);
    } else {
        if (hov) {
            dl->AddRectFilled(ImVec2(p0.x - 3.0f * scale, p0.y - 2.0f * scale),
                              ImVec2(p1.x + 3.0f * scale, p1.y + 3.0f * scale),
                              Col(kColCrimson, 0.30f), r + 3.0f * scale);
        }
        dl->AddRectFilled(p0, p1, Col(act ? 0x9E0810FFU : hov ? kColCrimsonHot : kColCrimson), r);
    }

    const ImU32 fg = white_style && !danger_stop ? Col(kColInkDark) : Col(kColWhite);
    ImGui::PushFont(font);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const float icon_gap = show_icon ? (16.0f * scale) : 0.0f;
    const float sx = p0.x + (sz.x - (icon_gap + ts.x)) * 0.5f;
    const float cy = p0.y + sz.y * 0.5f;
    if (show_icon) {
        if (danger_stop) {
            dl->AddRectFilled(ImVec2(sx, cy - 5.0f * scale), ImVec2(sx + 10.0f * scale, cy + 5.0f * scale), fg, 2.0f * scale);
        } else {
            dl->AddTriangleFilled(ImVec2(sx, cy - 6.0f * scale), ImVec2(sx, cy + 6.0f * scale), ImVec2(sx + 10.5f * scale, cy), fg);
        }
    }
    dl->AddText(ImVec2(sx + icon_gap, cy - ts.y * 0.5f), fg, label);
    ImGui::PopFont();
    ImGui::PopID();
    return clicked;
}

bool DrawGhostPillButton(const char* id, const char* label, ImVec2 sz, bool active, float scale, ImFont* font) {
    (void)scale;
    ImGui::PushID(id);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("gb", sz);
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
    const float r = sz.y * 0.5f;
    dl->AddRectFilled(p0, p1, Col(active ? kColWhite : (hov ? 0x262632FFU : 0x16161DFFU), active ? 1.0f : 0.90f), r);
    dl->AddRect(p0, p1, Col(active ? kColWhite : (hov ? kColWhite : kColWhite), active ? 0.9f : (hov ? 0.28f : 0.14f)), r, 0, 1.0f);
    ImGui::PushFont(font);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(p0.x + (sz.x - ts.x) * 0.5f, p0.y + (sz.y - ts.y) * 0.5f),
                Col(active ? kColInkDark : (hov ? kColWhite : kColTextSub)), label);
    ImGui::PopFont();
    ImGui::PopID();
    return clicked;
}

void DrawChip(ImDrawList* dl, ImVec2 pos, const char* text, std::uint32_t col, ImFont* font, float scale, float* out_w = nullptr) {
    ImGui::PushFont(font);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float px = 10.0f * scale;
    const float py = 4.0f * scale;
    const float w = ts.x + px * 2.0f;
    const float h = ts.y + py * 2.0f;
    dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), Col(col, 0.16f), h * 0.5f);
    dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), Col(col, 0.48f), h * 0.5f, 0, 1.0f);
    dl->AddText(ImVec2(pos.x + px, pos.y + py), Col(col), text);
    ImGui::PopFont();
    if (out_w != nullptr) *out_w = w;
}

void DrawSettingRowHeader(const char* title, const char* desc, float wrap_w, FontSet& fonts, float s,
                          const char* badge = nullptr, const char* gpu_tag = nullptr, const char* vram_tag = nullptr,
                          bool show_reset = false, bool* reset_clicked = nullptr, const char* row_id = nullptr) {
    const ImVec2 tpos = ImGui::GetCursorScreenPos();
    ImGui::PushFont(fonts.body_bold);
    const float title_w = ImGui::CalcTextSize(title).x;
    ImGui::TextColored(Rgba(kColWhite), "%s", title);
    ImGui::PopFont();
    if (badge != nullptr || gpu_tag != nullptr || vram_tag != nullptr || show_reset) {
        const ImVec2 after_title = ImGui::GetCursorPos();
        const float limit_x = tpos.x + wrap_w + 10.0f * s;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float bx = tpos.x + title_w + 10.0f * s;
        const float by = tpos.y + 2.0f * s;
        float w = 0.0f;
        if (badge != nullptr) {
            const bool is_restart = (std::strcmp(badge, "Restart") == 0);
            const char* badge_lbl = lilith::i18n::Tr(badge);
            ImGui::PushFont(fonts.small);
            const float bw = ImGui::CalcTextSize(badge_lbl).x + 20.0f * s;
            ImGui::PopFont();
            if (bx + bw <= limit_x || bx == tpos.x + title_w + 10.0f * s) {
                DrawChip(dl, ImVec2(bx, by), badge_lbl, is_restart ? kColWarn : kColInfo, fonts.small, s, &w);
                bx += w + 6.0f * s;
            }
        }
        if (gpu_tag != nullptr || vram_tag != nullptr) {
            char tag[96];
            std::snprintf(tag, sizeof(tag), "GPU %s", lilith::i18n::Tr(gpu_tag != nullptr ? gpu_tag : "Low"));
            ImGui::PushFont(fonts.small);
            const float tw = ImGui::CalcTextSize(tag).x + 20.0f * s;
            ImGui::PopFont();
            if (bx + tw <= limit_x) {
                DrawChip(dl, ImVec2(bx, by), tag, kColTextMuted, fonts.small, s, &w);
                bx += w + 6.0f * s;
            }
            std::snprintf(tag, sizeof(tag), "VRAM %s", lilith::i18n::Tr(vram_tag != nullptr ? vram_tag : "Low"));
            ImGui::PushFont(fonts.small);
            const float vw = ImGui::CalcTextSize(tag).x + 20.0f * s;
            ImGui::PopFont();
            if (bx + vw <= limit_x) {
                DrawChip(dl, ImVec2(bx, by), tag, kColTextMuted, fonts.small, s, &w);
                bx += w + 6.0f * s;
            }
        }
        if (show_reset && reset_clicked != nullptr) {
            ImGui::PushFont(fonts.small);
            const char* rl = lilith::i18n::Tr("Reset");
            const ImVec2 rs = ImGui::CalcTextSize(rl);
            const float rw = rs.x + 20.0f * s;
            ImGui::PopFont();
            if (bx + rw <= limit_x + 64.0f * s) {
                ImGui::PushID(row_id != nullptr ? row_id : title);
                ImGui::PushID("row_reset");
                ImGui::SetCursorScreenPos(ImVec2(bx, by));
                ImGui::PushFont(fonts.small);
                if (ImGui::InvisibleButton("rb", ImVec2(rw, rs.y + 8.0f * s))) *reset_clicked = true;
                const bool hov = ImGui::IsItemHovered();
                ImGui::PopFont();
                ImGui::PopID();
                ImGui::PopID();
                DrawChip(dl, ImVec2(bx, by), rl, hov ? kColWhite : kColCrimsonHot, fonts.small, s, &w);
            }
            ImGui::SetCursorPos(after_title);
        }
    }
    if (desc != nullptr && desc[0] != '\0') {
        ImGui::PushFont(fonts.small);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w);
        ImGui::TextColored(Rgba(kColTextMuted), "%s", desc);
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }
    (void)s;
}

void DrawHairlineDivider(float width, float s) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + width, p.y), Col(kColWhite, 0.09f), 1.0f);
    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
}

std::filesystem::path DiscoverSelfExePath(const char* argv0) {
    std::error_code ec;
#if defined(_WIN32)
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) { buf.clear(); break; }
        if (len < buf.size() - 1) { buf.resize(len); break; }
        if (buf.size() >= 32768) { buf.clear(); break; }
        buf.resize(buf.size() * 2, L'\0');
    }
    if (!buf.empty()) return std::filesystem::path(buf);
#else
    const std::filesystem::path self_exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec && !self_exe.empty()) return self_exe;
#endif
    if (argv0 != nullptr && argv0[0] != '\0') {
        const std::filesystem::path abs = std::filesystem::absolute(argv0, ec);
        if (!ec) return abs;
    }
    return {};
}

std::filesystem::path DiscoverSiblingRunner(const char* argv0, std::string_view engine = "compatibility") {
    std::error_code ec;
    const std::filesystem::path self_exe = DiscoverSelfExePath(argv0);
    const std::filesystem::path exe_dir = self_exe.empty() ? std::filesystem::path() : self_exe.parent_path();
    if (!exe_dir.empty()) {
        const bool is_compat = (engine == "compatibility");
#if defined(_WIN32)
        const std::filesystem::path cand = exe_dir / (is_compat ? "bwcompat.exe" : "blackwall.exe");
#else
        const std::filesystem::path cand = exe_dir / (is_compat ? "bwcompat" : "blackwall");
#endif
        if (std::filesystem::exists(cand, ec) && std::filesystem::is_regular_file(cand, ec)) {
            return cand;
        }
    }
    return {};
}

bool FileExistsSafe(const std::string& path) {
    if (path.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(path, ec) && std::filesystem::is_regular_file(path, ec);
}

void OpenDirectoryInExplorer(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
#if defined(_WIN32)
    ShellExecuteW(nullptr, L"open", dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    const std::string url = "file://" + dir.string();
    SDL_OpenURL(url.c_str());
#endif
}

std::string FormatBytesShort(std::uint64_t bytes) {
    char buf[48];
    if (bytes >= (1ULL << 30)) {
        std::snprintf(buf, sizeof(buf), "%.2f GiB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= (1ULL << 20)) {
        std::snprintf(buf, sizeof(buf), "%.1f MiB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KiB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

bool BackupSavesFolder(
    const std::filesystem::path& src_dir,
    const std::filesystem::path& backups_root,
    std::filesystem::path& out_dir,
    std::string& err_out) {
    err_out.clear();
    std::error_code ec;
    if (src_dir.empty() || !std::filesystem::exists(src_dir, ec) || !std::filesystem::is_directory(src_dir, ec)) {
        err_out = "No saves folder found to back up yet.";
        return false;
    }
    out_dir = backups_root / ("saves-" + lilith::CurrentUtcTimestampCompact());
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        err_out = "Failed to create backup folder: " + ec.message();
        return false;
    }
    std::filesystem::copy(src_dir, out_dir,
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::skip_symlinks |
                              std::filesystem::copy_options::overwrite_existing,
                          ec);
    if (ec) {
        err_out = "Backup copy error: " + ec.message();
        return false;
    }
    return true;
}

struct FolderDialogState {
    std::mutex mutex;
    bool has_result = false;
    std::string selected_path;
    std::string error;
};

void SDLCALL OnFolderDialogResult(void* userdata, const char* const* filelist, int filter) {
    (void)filter;
    auto* state = static_cast<FolderDialogState*>(userdata);
    if (state == nullptr) return;
    std::lock_guard<std::mutex> lock(state->mutex);
    if (filelist == nullptr) {
        state->error = SDL_GetError();
        state->has_result = true;
        return;
    }
    if (filelist[0] != nullptr && filelist[0][0] != '\0') {
        state->selected_path = filelist[0];
        state->error.clear();
        state->has_result = true;
    }
}

struct DoctorState {
    std::mutex mutex;
    bool queried = false;
    bool ready = false;
    std::string raw_json;
    lilith::DoctorReport report;
    std::string error;
};

void StartWarmup(
    const lilith::LauncherConfig& cfg,
    lilith::ChildProcessRunner& child_runner,
    lilith::BoundedLogBuffer& log_buffer,
    bool& active_run_is_play,
    float& progress_fraction,
    std::string& progress_label,
    std::string& inline_error_banner,
    TopTab& active_tab,
    SystemSubTab& sys_sub) {
    const std::filesystem::path book_dir =
        (cfg.engine == "compatibility")
            ? std::filesystem::path()
            : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
    const std::filesystem::path logs_dir = std::filesystem::path(cfg.data_root) / "logs";
    lilith::EnvBuildResult env_res =
        lilith::BuildChildEnvironment(cfg, lilith::CaptureProcessEnvironment(), logs_dir);
    env_res.env.emplace_back("BWCOMPAT_PREPARE_CONTROL", "1");
    env_res.env.emplace_back("BWCOMPAT_PREPARE_QUIET", cfg.shader_quiet_background ? "1" : "0");
    env_res.env.emplace_back("BWCOMPAT_PREPARE_THREADS", std::to_string(cfg.shader_thread_cap));
    const lilith::StageCommand cmd =
        lilith::BuildStageCommand(lilith::LaunchStage::kWarmup, cfg, book_dir, false, logs_dir);
    std::string spawn_err;
    if (child_runner.Start(cmd, env_res, logs_dir, log_buffer, false, spawn_err, true)) {
        child_runner.SendStdinLine(lilith::FormatShaderThreadsCommand(cfg.shader_thread_cap));
        child_runner.SendStdinLine(lilith::FormatShaderQuietCommand(cfg.shader_quiet_background));
        active_run_is_play = false;
        progress_fraction = 0.22f;
        progress_label = "Preparing shaders...";
        inline_error_banner.clear();
    } else {
        inline_error_banner = spawn_err;
        progress_label = "Warm-up failed to start";
        active_tab = TopTab::kSystem;
        sys_sub = SystemSubTab::kConsole;
        log_buffer.Push(lilith::LogSignal::kFail, "warm-up", spawn_err);
    }
}

std::string LowerAsciiMod(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    // Short-lived self-test helper mode:
    //   lilith-launcher --self-test-json <path> [--gpu-upload-heap N]
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--self-test-json") == 0 && i + 1 < argc) {
            int gpu_heap = -1;
            for (int k = 1; k + 1 < argc; ++k) {
                if (std::strcmp(argv[k], "--gpu-upload-heap") == 0) gpu_heap = std::atoi(argv[k + 1]);
            }
            const lilith::SelfTestReport helper_rep = lilith::RunSelfTest({}, gpu_heap);
            std::string helper_err;
            if (!helper_rep.SaveJson(argv[i + 1], helper_err)) {
                std::fprintf(stderr, "lilith: %s\n", helper_err.c_str());
                return 1;
            }
            return 0;
        }
    }
    lilith::CliOptions cli_opts;
    std::string cli_error;
    const lilith::CliAction action = lilith::ParseCliArgs(argc, argv, cli_opts, cli_error);
    if (action == lilith::CliAction::kPrintVersion) {
        std::printf("%s\n", lilith::kVersionBanner);
        return 0;
    }
    if (action == lilith::CliAction::kPrintHelp) {
        std::printf("%s", lilith::FormatHelpText().c_str());
        return 0;
    }
    if (action == lilith::CliAction::kError) {
        std::fprintf(stderr, "lilith: %s\n", cli_error.c_str());
        return 1;
    }

    const std::filesystem::path launcher_exe = DiscoverSelfExePath(argc > 0 ? argv[0] : nullptr);
    const std::filesystem::path launcher_dir = launcher_exe.empty() ? std::filesystem::current_path() : launcher_exe.parent_path();
    if (!launcher_exe.empty()) {
        std::error_code old_ec;
        const std::filesystem::path old_self = launcher_dir / (launcher_exe.filename().string() + ".old");
        std::filesystem::remove(old_self, old_ec);
    }
    const bool explicit_config = !cli_opts.config_path.empty();
    bool is_portable_config = false;
    std::filesystem::path config_path =
        explicit_config
            ? std::filesystem::path(cli_opts.config_path)
            : lilith::ResolveStartupConfigPath(launcher_exe, is_portable_config);
    bool config_file_existed = false;
    {
        std::error_code ec;
        config_file_existed = std::filesystem::exists(config_path, ec) && !ec;
    }

    lilith::ConfigValidationOptions val_opts;
    val_opts.launcher_exe_path = launcher_exe;

    lilith::ConfigLoadResult load_res = lilith::LoadConfigFromFile(config_path, val_opts);
    if (!load_res.ok) {
        std::fprintf(stderr, "lilith: %s\n", load_res.error.c_str());
        return 1;
    }
    lilith::LauncherConfig cfg = std::move(load_res.config);
    lilith::i18n::SetLanguage(cfg.launcher_language);
    bool show_setup_screen = !explicit_config && (!config_file_existed || !cfg.setup_complete);
    // Blackwall Core is not selectable in Lilith yet: always run Blackwall Compatibility.
    cfg.engine = "compatibility";
    if (!cli_opts.compat_renderer.empty()) cfg.compat_renderer = cli_opts.compat_renderer;
    if (!cli_opts.compat_exe_path.empty()) cfg.compat_exe_path = cli_opts.compat_exe_path;
    if (!cli_opts.package_dir.empty()) cfg.package_dir = cli_opts.package_dir;
    if (!cli_opts.runner_path.empty()) {
        cfg.runner_path = cli_opts.runner_path;
    } else {
        const std::string cur_leaf = std::filesystem::path(cfg.runner_path).filename().string();
        std::string cur_low = cur_leaf;
        std::transform(cur_low.begin(), cur_low.end(), cur_low.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        const bool is_compat = (cfg.engine == "compatibility");
        const bool wrong_engine_bin =
            (is_compat && (cur_low == "blackwall.exe" || cur_low == "blackwall")) ||
            (!is_compat && (cur_low == "bwcompat.exe" || cur_low == "bwcompat"));
        if (cfg.runner_path.empty() || wrong_engine_bin) {
            const std::filesystem::path sibling = DiscoverSiblingRunner(argc > 0 ? argv[0] : nullptr, cfg.engine);
            if (!sibling.empty()) cfg.runner_path = sibling.string();
        }
    }
    if (cfg.data_root.empty()) {
        cfg.data_root = is_portable_config ? (launcher_dir / "profile").string()
                                           : lilith::DefaultLauncherDataDir().string();
    }
    if (cfg.cache_root.empty()) cfg.cache_root = (std::filesystem::path(cfg.data_root) / "cache").string();

    // ENV-7: Headless --dry-run / --print-plan mode.
    if (action == lilith::CliAction::kDryRunPlan) {
        lilith::LaunchStage stage = lilith::LaunchStage::kPlay;
        if (cli_opts.stage == "warmup") stage = lilith::LaunchStage::kWarmup;
        else if (cli_opts.stage == "doctor") stage = lilith::LaunchStage::kDoctor;
        const std::filesystem::path book_dir =
            (cfg.engine == "compatibility")
                ? std::filesystem::path()
                : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
        const std::filesystem::path logs_dir = std::filesystem::path(cfg.data_root) / "logs";
        const lilith::EnvBuildResult env_res =
            lilith::BuildChildEnvironment(cfg, lilith::CaptureProcessEnvironment(), logs_dir);
        const lilith::StageCommand cmd = lilith::BuildStageCommand(stage, cfg, book_dir, true, logs_dir);
        std::printf("%s", lilith::FormatDryRunPlanJson(cfg, cmd, env_res).c_str());
        return 0;
    }

    // PKG-7: Refuse to run elevated.
    if (lilith::IsProcessElevated()) {
        std::fprintf(stderr, "lilith: refusing to run elevated (PKG-7).\n");
        return 1;
    }

    // PKG-6: Single-instance guard.
    lilith::SingleInstanceGuard instance_guard;
    {
        std::string guard_err;
        if (!instance_guard.Acquire(std::filesystem::path(cfg.data_root), guard_err)) {
            std::fprintf(stderr, "lilith: %s\n", guard_err.c_str());
            return 1;
        }
    }

    // Keep Lilith in sync if in-game F10 edited the title's settings.ini more recently.
    if (cfg.engine == "compatibility" && !cfg.data_root.empty() && config_file_existed) {
        const auto cdata = lilith::EngineProfileDir(cfg.data_root, "compatibility") / "data";
        const auto title_ini = lilith::ResolveCompatSettingsIniPath(cdata, cfg.package_dir);
        std::error_code tec;
        if (!title_ini.empty() && std::filesystem::is_regular_file(title_ini, tec) && !tec) {
            const auto ini_t = std::filesystem::last_write_time(title_ini, tec);
            std::error_code cec;
            const auto cfg_t = std::filesystem::last_write_time(config_path, cec);
            if (!tec && !cec && ini_t > cfg_t) {
                if (lilith::PullCompatSettingsIni(cdata, cfg, cfg.package_dir)) {
                    std::vector<std::string> se;
                    lilith::SaveConfigToFile(config_path, cfg, val_opts, se);
                }
            }
        }
    }

#if defined(_WIN32)
    // One launcher per profile: a second launch focuses the open window and
    // exits instead of opening another window for the same profile.
    HANDLE single_instance_mutex = nullptr;
    {
        const std::string mutex_name = lilith::InstanceMutexName(config_path.string());
        const std::wstring mutex_wide(mutex_name.begin(), mutex_name.end());
        single_instance_mutex = CreateMutexW(nullptr, TRUE, mutex_wide.c_str());
        if (single_instance_mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND existing = FindWindowW(L"SDL_app", L"Blackwall");
            if (existing == nullptr) existing = FindWindowW(nullptr, L"Blackwall");
            if (existing != nullptr) {
                if (IsIconic(existing)) ShowWindowAsync(existing, SW_RESTORE);
                SetForegroundWindow(existing);
            }
            CloseHandle(single_instance_mutex);
            return 0;
        }
    }
#endif

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "lilith: SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "Blackwall",
        kDefaultBaseWidth,
        kDefaultBaseHeight,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_BORDERLESS);
    if (window == nullptr) {
        std::fprintf(stderr, "lilith: SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    EnableDarkTitleBar(window);

    auto parse_ui_scale_mul = [](const std::string& val) -> float {
        if (val == "85%") return 0.85f;
        if (val == "115%") return 1.15f;
        if (val == "125%") return 1.25f;
        if (val == "140%") return 1.40f;
        return 1.0f;
    };
    float display_scale = lilith::ClampDpiScale(SDL_GetWindowDisplayScale(window));
    float pixel_density = lilith::ClampDpiScale(SDL_GetWindowPixelDensity(window));
    float base_layout_scale = lilith::ClampDpiScale(display_scale / pixel_density);
    float ui_scale_mul = parse_ui_scale_mul(cfg.compat_ui_scale);
    float layout_scale = std::clamp(base_layout_scale * ui_scale_mul, 0.75f, 2.5f);

    HitTestState hit_state;
    hit_state.drag_bar_h = 68.0f * layout_scale;
    hit_state.resize_margin = 6.0f * layout_scale;
    SDL_SetWindowHitTest(window, LilithHitTest, &hit_state);

    SDL_SetWindowSize(
        window,
        static_cast<int>(std::lround(static_cast<float>(kDefaultBaseWidth) * layout_scale)),
        static_cast<int>(std::lround(static_cast<float>(kDefaultBaseHeight) * layout_scale)));
    SDL_SetWindowMinimumSize(
        window,
        static_cast<int>(std::lround(static_cast<float>(kMinBaseWidth) * layout_scale)),
        static_cast<int>(std::lround(static_cast<float>(kMinBaseHeight) * layout_scale)));
    MaximizeLilithWindow(window);

    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (renderer == nullptr) {
        std::fprintf(stderr, "lilith: SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    if (SDL_Surface* icon = CreateIcon()) {
        SDL_SetWindowIcon(window, icon);
        SDL_DestroySurface(icon);
    }

    SDL_Texture* icon_tex = CreateRgbaTexture(
        renderer, lilith::brand::kIconQoiData, sizeof(lilith::brand::kIconQoiData),
        lilith::brand::kIconWidth, lilith::brand::kIconHeight);
    SDL_Texture* logo_tex = CreateRgbaTexture(
        renderer, lilith::brand::kLogoQoiData, sizeof(lilith::brand::kLogoQoiData),
        lilith::brand::kLogoWidth, lilith::brand::kLogoHeight);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ApplyBlackwallStyle(ImGui::GetStyle(), layout_scale);
    FontSet fonts = RebuildFonts(io, renderer, layout_scale, pixel_density, false);
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    lilith::BoundedLogBuffer log_buffer;
    log_buffer.Push(lilith::LogSignal::kInfo, "lilith",
                    std::string("Blackwall Lilith ") + lilith::kVersionString + " ready.");
    for (const auto& w : load_res.warnings) {
        log_buffer.Push(lilith::LogSignal::kWarn, "config", w);
    }

    std::string inline_error_banner;
    if (cfg.runner_path.empty()) {
        inline_error_banner =
            lilith::i18n::Tr("No runner executable found beside Lilith. Place blackwall.exe or bwcompat.exe here, or pass --runner.");
        log_buffer.Push(lilith::LogSignal::kWarn, "lilith", inline_error_banner);
    }

    // Query host GPU doctor JSON even when Compatibility mode is active (prefer blackwall.exe if present).
    DoctorState doctor_state;
    std::thread doctor_thread;
    {
        if (!cfg.runner_path.empty()) {
            doctor_state.queried = true;
            lilith::LauncherConfig doc_cfg = cfg;
            doctor_thread = std::thread([&doctor_state, &log_buffer, doc_cfg]() {
                const lilith::EnvBuildResult env_res =
                    lilith::BuildChildEnvironment(doc_cfg, lilith::CaptureProcessEnvironment());
                const lilith::StageCommand doc_cmd =
                    lilith::BuildStageCommand(lilith::LaunchStage::kDoctor, doc_cfg);
                std::string out;
                std::string err;
                int code = -1;
                std::string spawn_err;
                lilith::DoctorReport parsed;
                std::string parse_err;
                const bool is_compat_doc = (doc_cfg.engine == "compatibility");
                if (lilith::RunCommandCapture(doc_cmd, env_res, out, err, code, spawn_err)) {
                    if (is_compat_doc) {
                        if (code != 0) parse_err = "bwcompat config exited with code " + std::to_string(code);
                    } else {
                        lilith::ParseDoctorReportJson(out, parsed, parse_err);
                    }
                } else {
                    parse_err = spawn_err;
                }
                {
                    std::lock_guard<std::mutex> lock(doctor_state.mutex);
                    doctor_state.raw_json = out;
                    doctor_state.report = parsed;
                    doctor_state.error = parse_err;
                    doctor_state.ready = true;
                }
                if (is_compat_doc && parse_err.empty()) {
                    log_buffer.Push(lilith::LogSignal::kPass, "doctor", "Blackwall Compatibility config checked.");
                } else if (parsed.valid) {
                    log_buffer.Push(
                        parsed.overall_pass ? lilith::LogSignal::kPass : lilith::LogSignal::kWarn,
                        "doctor",
                        parsed.adapter_description.empty()
                            ? "Host doctor report loaded."
                            : ("GPU: " + parsed.adapter_description + " (" + parsed.recommended_profile + ")"));
                } else if (!parse_err.empty()) {
                    log_buffer.Push(lilith::LogSignal::kWarn, "doctor", parse_err);
                }
            });
        }
    }

    // Pre-flight system checklist state (issue #1). Probed in the background,
    // read-only and offline; warnings never block launching.
    struct PreflightState {
        std::mutex mutex;
        bool started = false;
        bool ready = false;
        lilith::PreflightInputs inputs;
        std::vector<lilith::PreflightItem> items;
    };
    PreflightState preflight_state;
    std::thread preflight_thread;
    auto start_preflight_probe = [&]() {
        if (preflight_thread.joinable()) preflight_thread.join();
        {
            std::lock_guard<std::mutex> lock(preflight_state.mutex);
            preflight_state.ready = false;
            preflight_state.started = true;
        }
        std::vector<std::string> def_dirs;
        const std::filesystem::path self_dir = std::filesystem::path(argc > 0 ? argv[0] : "").parent_path();
        if (!self_dir.empty()) def_dirs.push_back(self_dir.lexically_normal().string());
        if (!cfg.runner_path.empty()) {
            def_dirs.push_back(std::filesystem::path(cfg.runner_path).parent_path().lexically_normal().string());
        }
        if (!cfg.data_root.empty()) def_dirs.push_back(std::filesystem::path(cfg.data_root).lexically_normal().string());
        const std::filesystem::path pf_profile_dir =
            cfg.data_root.empty() ? std::filesystem::path() : lilith::EngineProfileDir(cfg.data_root, cfg.engine);
        const std::filesystem::path dx_cache_dir =
            (cfg.engine == "compatibility")
                ? (cfg.cache_root.empty() ? (pf_profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility"))
                : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
        preflight_thread = std::thread([&preflight_state, &doctor_state, def_dirs, dx_cache_dir]() {
            lilith::PreflightInputs in;
            const lilith::HardwareInfo hw = lilith::ProbeHardwareInfo();
            in.cpu_threads = hw.cpu_threads;
            in.ram_bytes = hw.ram_bytes;
            in.os_build = hw.os_build;
            // Give the host doctor report a moment to land so GPU upload heap
            // support and VRAM come from the measured runtime report.
            for (int i = 0; i < 40; ++i) {
                bool ready = false;
                {
                    std::lock_guard<std::mutex> lock(doctor_state.mutex);
                    ready = doctor_state.ready;
                    if (ready && doctor_state.report.valid) {
                        const auto& rep = doctor_state.report;
                        in.doctor_valid = true;
                        in.gpu_upload_heap_supported = rep.gpu_upload_heap_supported;
                        if (in.vram_bytes == 0) in.vram_bytes = rep.dedicated_vram_bytes;
                        if (in.gpu_vendor_id == 0) in.gpu_vendor_id = static_cast<unsigned int>(rep.vendor_id);
                        if (in.adapter_description.empty()) in.adapter_description = rep.adapter_description;
                    }
                }
                if (ready) break;
                if (!doctor_state.queried && i >= 2) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            lilith::ProbePreflightInputs(in, def_dirs);
            if (!dx_cache_dir.empty()) {
                const auto cst = lilith::MeasureDirectoryStats(dx_cache_dir, 20000);
                in.dx_cache_bytes = cst.total_bytes;
            }
            std::vector<lilith::PreflightItem> items = lilith::EvaluatePreflight(in);
            std::lock_guard<std::mutex> lock(preflight_state.mutex);
            preflight_state.inputs = in;
            preflight_state.items = std::move(items);
            preflight_state.ready = true;
        });
    };

    FolderDialogState folder_dialog;
    FolderDialogState profile_dialog;
    FolderDialogState import_dialog;
    FolderDialogState mods_dialog;
    FolderDialogState mod_install_dialog;
    FolderDialogState fsr_dialog;
    FolderDialogState xess_dialog;
    FolderDialogState dlss_dialog;
    FolderDialogState shader_replace_dialog;
    std::string import_status_text;
    std::uint32_t import_status_col = kColOk;
    std::string pending_import_path;
    bool show_import_options = false;
    lilith::ImportOptions import_options;
    std::string saves_status_text;
    std::uint32_t saves_status_col = kColOk;
    std::string mods_status_text;
    std::uint32_t mods_status_col = kColOk;
    std::size_t cached_shader_count = 0;
    std::uint64_t cached_shader_bytes = 0;
    Uint64 last_shader_scan_ms = 0;
    Uint64 last_shader_breakdown_ms = 0;
    bool shader_breakdown_dirty = true;
    lilith::ShaderCacheBreakdown shader_breakdown;
    lilith::DstorageCheck dstorage_check;
    bool ds_warn_popup = false;

    // Benchmark tab state (#5).
    int bench_warmup_s = 5;
    int bench_measure_s = 30;
    int bench_rounds = 1;
    int bench_stress_idx = 0;
    bool bench_keep_limit = false;
    bool bench_visual_enabled = false;
    float bench_visual_quality = 85.0f;
    std::string bench_out_dir;
    std::string bench_error;
    std::string bench_saved_dir;
    lilith::BenchmarkReport bench_report;
    lilith::BenchProgress bench_progress;
    std::vector<double> bench_frame_ms;
    int bench_selected_run = 0;
    int bench_compare_a = 0;
    int bench_compare_b = 1;
    Uint64 bench_started_ms = 0;
    Uint64 bench_estimate_ms = 0;
    std::vector<std::string> bench_matrix_profiles;
    std::vector<std::string> bench_matrix_presets;
    std::vector<lilith::BenchmarkHistoryEntry> bench_history;
    bool bench_history_loaded = false;
    FolderDialogState bench_export_json_dialog;
    FolderDialogState bench_export_csv_dialog;

    // "Check my PC" self-test state (#6).
    std::mutex selftest_mutex;
    bool selftest_running = false;
    lilith::SelfTestReport selftest_report;
    bool selftest_has_report = false;
    std::string selftest_error;
    std::string selftest_saved_path;
    std::thread selftest_thread;
    Uint64 play_started_ticks_ms = 0;
    bool open_play_menu_requested = false;
    bool open_dock_menu_requested = false;
    bool play_after_warmup = false;
    bool show_changes_popup = false;
    bool changed_only = false;
    bool vram_expanded = false;
    bool has_trim_undo = false;
    lilith::LauncherConfig trim_undo_cfg;
    bool show_engine_overrides = false;
    bool show_profile_popup = false;
    bool show_reset_confirm = false;
    bool show_clear_cache_confirm = false;
    char new_profile_name[64] = {};
    std::string pending_restore_backup_id;
    std::string pending_delete_mod_name;
    std::string mod_readme_title;
    std::string mod_readme_text;
    std::filesystem::path mod_preview_path;
    SDL_Texture* mod_preview_tex = nullptr;
    bool mod_readme_open_request = false;
    std::map<std::string, lilith::ModUpdateCheck> mod_update_checks;
    std::string pending_delete_save_name;
    std::string pending_delete_backup_id;
    std::mutex update_mutex;
    bool update_checking = false;
    bool update_done = false;
    lilith::UpdateCheckResult update_res;
    std::string update_manifest_asset_url;
    std::string update_signature_asset_url;
    std::thread update_thread;
    std::mutex update_op_mutex;
    bool update_apply_running = false;
    bool update_apply_done = false;
    bool update_rollback_running = false;
    bool update_rollback_done = false;
    lilith::UpdateApplyResult update_apply_res;
    std::string update_rollback_error;
    std::thread update_apply_thread;
    std::thread update_rollback_thread;
    std::uint64_t total_playtime_s = lilith::ReadPlaytimeSeconds(cfg.data_root);
    char settings_search[128] = {};
    std::string insp_title = "Console profile";
    std::string insp_desc = "Series S saves VRAM. Series X adds detail. PS5 Pro applies the high-end RT preset on Series X runtime.";
    std::string insp_fps = "Moderate";
    std::string insp_vram = "6.2 - 8.9 GB";
    const auto& kLocales = lilith::i18n::GetSupportedLocales();
    int edit_lang_ui_idx = 0;
    for (std::size_t i = 0; i < kLocales.size(); ++i) {
        if (cfg.launcher_language == kLocales[i].code) { edit_lang_ui_idx = static_cast<int>(i); break; }
    }
    lilith::ChildProcessRunner child_runner;
    lilith::SafeModeRetryState safe_retry_state;
    bool active_run_is_play = false;
    bool unclean_prev_banner = false;
    lilith::CrashClassificationResult crash_banner;
    std::string retry_logs_banner;
    std::mutex win_events_mutex;
    std::vector<lilith::WindowsEventRecord> last_win_events;
    std::thread win_events_thread;

    // FasterMP multiplayer tab state.
    std::mutex mp_mutex;
    std::vector<lilith::FasterMpServer> mp_servers;
    std::atomic<bool> mp_loading{false};
    std::atomic<bool> mp_installing{false};
    bool mp_loaded_once = false;
    bool mp_failed = false;
    std::string mp_error;
    std::string mp_status;
    char mp_name[32] = {};
    bool mp_name_loaded = false;
    char mp_search[128] = {};
    std::string mp_chosen;  // "" = choose in game with F8, else "<mode> <join>"
    std::thread mp_servers_thread;
    std::thread mp_install_thread;

    // Mod marketplace and recommended mods (Blackwall Compatibility).
    std::mutex market_mutex;
    std::atomic<bool> market_busy{false};
    std::string market_status;
    std::uint32_t market_status_col = kColOk;
    std::map<std::string, lilith::RecommendedLatest> market_rec_latest;
    std::map<std::string, std::string> market_outdated;  // state key -> newer version
    std::map<std::string, lilith::MarketMod> market_state_mods;  // state key -> mod info from the last check
    std::vector<lilith::MarketMod> market_mods;
    std::string market_list_source_id;
    std::string market_list_msg;
    std::uint32_t market_list_col = kColTextMuted;
    int market_list_page = 1;
    std::string market_pending_open_url;
    bool market_startup_checked = false;
    bool market_list_loaded_once = false;
    int market_source_sel = 0;
    char market_source_input[512] = {};
    std::thread market_thread;

    auto market_mods_dir = [&]() -> std::filesystem::path {
        const bool compat = (cfg.engine == "compatibility");
        const std::filesystem::path pd = lilith::EngineProfileDir(cfg.data_root, cfg.engine);
        return (compat && !cfg.compat_mods_dir.empty()) ? std::filesystem::path(cfg.compat_mods_dir) : pd / "mods";
    };
    auto market_all_sources = [&]() {
        std::vector<lilith::MarketSource> all = lilith::BuiltinMarketSources();
        std::string perr;
        const auto user = lilith::ParseUserSources(cfg.mod_sources, perr);
        all.insert(all.end(), user.begin(), user.end());
        return all;
    };
    auto market_set_status = [&](const std::string& msg, std::uint32_t col) {
        std::lock_guard<std::mutex> lk(market_mutex);
        market_status = msg;
        market_status_col = col;
    };
    auto market_launch = [&](std::function<void()> job) -> bool {
        if (market_busy.exchange(true)) return false;
        if (market_thread.joinable()) market_thread.join();
        market_thread = std::thread([&, job = std::move(job)]() {
            try {
                job();
            } catch (const std::exception& e) {
                market_set_status(std::string("Mod task failed: ") + e.what(), kColFail);
            } catch (...) {
                market_set_status("Mod task failed.", kColFail);
            }
            market_busy.store(false);
        });
        return true;
    };
    auto market_do_recommended = [&](lilith::RecommendedMod rec, const std::filesystem::path& mdir, bool offline,
                                     std::string* open_url_out) -> lilith::MarketInstallResult {
        lilith::MarketInstallResult res;
        lilith::RecommendedLatest latest;
        {
            std::lock_guard<std::mutex> lk(market_mutex);
            const auto it = market_rec_latest.find(rec.id);
            if (it != market_rec_latest.end()) latest = it->second;
        }
        if (latest.version.empty() && latest.sha256.empty()) {
            if (offline) {
                res.status = lilith::MarketInstallStatus::kOffline;
                res.detail = "Offline mode is on; downloads are skipped.";
                return res;
            }
            std::string err;
            if (!lilith::FetchRecommendedLatest(rec.id, latest, err)) {
                res.detail = err.empty() ? "Could not check the latest version." : err;
                return res;
            }
            {
                std::lock_guard<std::mutex> lk(market_mutex);
                market_rec_latest[rec.id] = latest;
            }
        }
        if (latest.needs_browser) {
            if (!latest.file_name.empty()) {
                const auto found = lilith::FindDownloadedModFile(latest.file_name, lilith::DefaultDownloadDirs());
                if (!found.empty()) res = lilith::InstallRecommendedFromFile(rec, latest, found, mdir, nullptr);
            }
            if (res.status != lilith::MarketInstallStatus::kOk) {
                res.status = lilith::MarketInstallStatus::kNeedsBrowser;
                res.detail = rec.manual_note.empty() ? "This site needs a browser login to download." : rec.manual_note;
                if (open_url_out != nullptr) *open_url_out = rec.page_url;
            }
        } else {
            res = lilith::InstallRecommendedMod(rec, latest, mdir, offline, nullptr);
            if (res.status == lilith::MarketInstallStatus::kNeedsBrowser && open_url_out != nullptr) *open_url_out = rec.page_url;
        }
        if (res.status == lilith::MarketInstallStatus::kOk) {
            std::lock_guard<std::mutex> lk(market_mutex);
            market_outdated.erase("rec:" + rec.id);
        }
        return res;
    };
    auto market_do_market_mod = [&](lilith::MarketMod mod, const std::filesystem::path& mdir, bool offline,
                                    std::string* open_url_out) -> lilith::MarketInstallResult {
        lilith::MarketInstallResult res;
        if (offline) {
            res.status = lilith::MarketInstallStatus::kOffline;
            res.detail = "Offline mode is on; downloads are skipped.";
            return res;
        }
        if (mod.download_url.empty() || mod.needs_browser) {
            lilith::MarketMod enriched = mod;
            if (enriched.file_name.empty() || enriched.sha256.empty() || enriched.version.empty()) {
                std::string err;
                lilith::EnrichMarketMod(enriched, err);
            }
            if (!enriched.file_name.empty()) {
                const auto found = lilith::FindDownloadedModFile(enriched.file_name, lilith::DefaultDownloadDirs());
                if (!found.empty()) res = lilith::InstallMarketModFromFile(enriched, found, mdir, nullptr);
            }
            if (res.status != lilith::MarketInstallStatus::kOk) {
                res.status = lilith::MarketInstallStatus::kNeedsBrowser;
                res.detail = "Open the mod page, download the file, then press Install again.";
                if (open_url_out != nullptr) *open_url_out = enriched.page_url.empty() ? mod.page_url : enriched.page_url;
            }
        } else {
            res = lilith::InstallMarketMod(mod, mdir, offline, nullptr);
        }
        if (res.status == lilith::MarketInstallStatus::kOk) {
            std::lock_guard<std::mutex> lk(market_mutex);
            const std::string key = mod.source_id.empty() ? mod.id : mod.source_id + ":" + mod.id;
            market_outdated.erase(key);
        }
        return res;
    };
    auto market_check_updates = [&](bool startup) {
        const std::filesystem::path mdir = market_mods_dir();
        const bool offline = cfg.offline_mode;
        if (!market_launch([&, mdir, offline, startup]() {
                if (offline) {
                    market_set_status("Offline mode is on: mod update check skipped.", kColWarn);
                    return;
                }
                int checked = 0, failed = 0, updates = 0;
                std::map<std::string, lilith::RecommendedLatest> lf;
                std::map<std::string, std::string> outd;
                std::map<std::string, lilith::MarketMod> seen;
                const lilith::MarketState st = lilith::LoadMarketState(mdir);
                for (const auto& rec : lilith::RecommendedCompatibilityMods()) {
                    std::string err;
                    lilith::RecommendedLatest latest;
                    if (!lilith::FetchRecommendedLatest(rec.id, latest, err)) {
                        ++failed;
                        continue;
                    }
                    ++checked;
                    lf[rec.id] = latest;
                    const auto it = st.find("rec:" + rec.id);
                    if (it != st.end() && !it->second.version.empty() && !latest.version.empty() &&
                        lilith::CompareModVersions(it->second.version, latest.version) < 0) {
                        outd["rec:" + rec.id] = latest.version;
                        ++updates;
                    }
                }
                for (const auto& kv : st) {
                    if (kv.first.rfind("rec:", 0) == 0 || kv.second.page_url.empty()) continue;
                    lilith::MarketMod mm;
                    mm.page_url = kv.second.page_url;
                    const std::size_t colon = kv.first.find(':');
                    if (colon != std::string::npos) mm.id = kv.first.substr(colon + 1);
                    std::string err;
                    if (!lilith::EnrichMarketMod(mm, err)) continue;
                    seen[kv.first] = mm;
                    if (!mm.version.empty() && !kv.second.version.empty() &&
                        lilith::CompareModVersions(kv.second.version, mm.version) < 0) {
                        outd[kv.first] = mm.version;
                        ++updates;
                    }
                }
                std::string msg = updates > 0
                    ? (std::to_string(updates) + " mod update(s) available (" + std::to_string(checked) + " checked).")
                    : ("Mods are up to date (" + std::to_string(checked) + " checked).");
                if (failed > 0) msg += " " + std::to_string(failed) + " check(s) failed.";
                {
                    std::lock_guard<std::mutex> lk(market_mutex);
                    market_rec_latest = lf;
                    market_outdated = outd;
                    market_state_mods = seen;
                    market_status = msg;
                    market_status_col = updates > 0 ? kColWarn : (failed > 0 ? kColWarn : kColOk);
                }
                log_buffer.Push(updates > 0 ? lilith::LogSignal::kWarn : lilith::LogSignal::kPass, "market", msg);
                (void)startup;
            })) {
            if (!startup) market_set_status("A mod task is already running.", kColWarn);
        }
    };
    auto market_fetch_listing = [&](lilith::MarketSource src, int page) {
        const bool offline = cfg.offline_mode;
        if (!market_launch([&, src, page, offline]() {
                if (offline) {
                    std::lock_guard<std::mutex> lk(market_mutex);
                    market_list_msg = "Offline mode is on: the marketplace is not fetched.";
                    market_list_col = kColWarn;
                    return;
                }
                std::vector<lilith::MarketMod> mods;
                std::string err;
                const bool ok = lilith::FetchMarketSourcePage(src, page, mods, err);
                std::lock_guard<std::mutex> lk(market_mutex);
                market_list_source_id = src.id;
                market_list_page = page;
                if (ok) {
                    market_mods = std::move(mods);
                    market_list_msg = std::to_string(market_mods.size()) + " mods from " + src.name + " (page " +
                                      std::to_string(page) + ")";
                    market_list_col = kColTextMuted;
                } else {
                    if (page == 1) market_mods.clear();
                    market_list_msg = err.empty() ? "Could not load the mod list." : err;
                    market_list_col = kColFail;
                }
            })) {
            market_set_status("A mod task is already running.", kColWarn);
        }
    };
    auto market_install_recommended = [&](lilith::RecommendedMod rec) {
        const std::filesystem::path mdir = market_mods_dir();
        const bool offline = cfg.offline_mode;
        if (!market_launch([&, rec, mdir, offline]() {
                std::string open_url;
                const lilith::MarketInstallResult res = market_do_recommended(rec, mdir, offline, &open_url);
                if (!open_url.empty()) {
                    std::lock_guard<std::mutex> lk(market_mutex);
                    market_pending_open_url = open_url;
                }
                market_set_status(res.detail, res.status == lilith::MarketInstallStatus::kOk ? kColOk
                                           : (res.status == lilith::MarketInstallStatus::kNeedsBrowser ? kColWarn : kColFail));
                if (res.status == lilith::MarketInstallStatus::kOk) {
                    log_buffer.Push(lilith::LogSignal::kPass, "market", res.detail);
                }
            })) {
            market_set_status("A mod task is already running.", kColWarn);
        }
    };
    auto market_install_market_mod = [&](lilith::MarketMod mod) {
        const std::filesystem::path mdir = market_mods_dir();
        const bool offline = cfg.offline_mode;
        if (!market_launch([&, mod, mdir, offline]() {
                std::string open_url;
                const lilith::MarketInstallResult res = market_do_market_mod(mod, mdir, offline, &open_url);
                if (!open_url.empty()) {
                    std::lock_guard<std::mutex> lk(market_mutex);
                    market_pending_open_url = open_url;
                }
                market_set_status(res.detail, res.status == lilith::MarketInstallStatus::kOk ? kColOk
                                           : (res.status == lilith::MarketInstallStatus::kNeedsBrowser ? kColWarn : kColFail));
                if (res.status == lilith::MarketInstallStatus::kOk) {
                    log_buffer.Push(lilith::LogSignal::kPass, "market", res.detail);
                }
            })) {
            market_set_status("A mod task is already running.", kColWarn);
        }
    };
    auto market_update_all = [&]() {
        const std::filesystem::path mdir = market_mods_dir();
        const bool offline = cfg.offline_mode;
        std::vector<std::string> rec_ids;
        std::vector<std::string> other_keys;
        std::vector<lilith::MarketMod> snapshot;
        std::map<std::string, lilith::MarketMod> state_mods;
        {
            std::lock_guard<std::mutex> lk(market_mutex);
            for (const auto& kv : market_outdated) {
                if (kv.first.rfind("rec:", 0) == 0) rec_ids.push_back(kv.first.substr(4));
                else other_keys.push_back(kv.first);
            }
            snapshot = market_mods;
            state_mods = market_state_mods;
        }
        if (!market_launch([&, mdir, offline, rec_ids, other_keys, snapshot, state_mods]() {
                if (offline) {
                    market_set_status("Offline mode is on; updates are skipped.", kColWarn);
                    return;
                }
                int ok = 0, manual = 0, failed = 0;
                std::string last_detail;
                std::string open_url;
                for (const auto& id : rec_ids) {
                    const lilith::RecommendedMod* r = lilith::FindRecommendedMod(id);
                    if (r == nullptr) continue;
                    std::string u;
                    const lilith::MarketInstallResult res = market_do_recommended(*r, mdir, offline, &u);
                    if (res.status == lilith::MarketInstallStatus::kOk) ++ok;
                    else if (res.status == lilith::MarketInstallStatus::kNeedsBrowser) {
                        ++manual;
                        if (open_url.empty()) open_url = u;
                    } else {
                        ++failed;
                        last_detail = res.detail;
                    }
                }
                for (const auto& key : other_keys) {
                    const std::size_t colon = key.find(':');
                    const std::string prefix = colon == std::string::npos ? std::string() : key.substr(0, colon);
                    const std::string id = colon == std::string::npos ? key : key.substr(colon + 1);
                    bool have = false;
                    lilith::MarketMod mm;
                    for (const auto& s : snapshot) {
                        if (s.source_id == prefix && s.id == id) {
                            mm = s;
                            have = true;
                            break;
                        }
                    }
                    if (!have) {
                        const auto it = state_mods.find(key);
                        if (it != state_mods.end()) {
                            mm = it->second;
                            have = true;
                        }
                    }
                    if (!have) {
                        if (prefix == "gta6-mods-fr") {
                            mm.source_id = prefix;
                            mm.source_name = "gta6-mods.fr";
                            mm.id = id;
                            mm.page_url = std::string(lilith::kGta6ModsFrBase) + "/en/mods/";
                            have = true;
                        } else if (prefix == "gta6modding") {
                            mm.source_id = prefix;
                            mm.source_name = "gta6modding.net";
                            mm.id = id;
                            mm.page_url = std::string(lilith::kGta6ModdingBase) + "/en/mods/" + id;
                            have = true;
                        }
                    }
                    if (!have) {
                        ++manual;
                        continue;
                    }
                    std::string u;
                    const lilith::MarketInstallResult res = market_do_market_mod(mm, mdir, offline, &u);
                    if (res.status == lilith::MarketInstallStatus::kOk) ++ok;
                    else if (res.status == lilith::MarketInstallStatus::kNeedsBrowser) {
                        ++manual;
                        if (open_url.empty()) open_url = u;
                    } else {
                        ++failed;
                        last_detail = res.detail;
                    }
                }
                if (!open_url.empty()) {
                    std::lock_guard<std::mutex> lk(market_mutex);
                    market_pending_open_url = open_url;
                }
                std::string msg = "Updated " + std::to_string(ok) + " mod(s).";
                if (manual > 0) msg += " " + std::to_string(manual) + " need a manual download.";
                if (failed > 0) msg += " " + std::to_string(failed) + " failed" + (last_detail.empty() ? "" : ": " + last_detail);
                market_set_status(msg, failed > 0 ? kColFail : (manual > 0 ? kColWarn : kColOk));
                log_buffer.Push(failed > 0 ? lilith::LogSignal::kWarn : lilith::LogSignal::kPass, "market", msg);
            })) {
            market_set_status("A mod task is already running.", kColWarn);
        }
    };

    {
        const std::filesystem::path startup_logs_dir = std::filesystem::path(cfg.data_root) / "logs";
        const lilith::UncleanEndMarkerInfo prev_marker = lilith::ReadUncleanEndMarker(startup_logs_dir);
        if (prev_marker.present) {
            unclean_prev_banner = true;
            lilith::ClearUncleanEndMarker(startup_logs_dir);
            log_buffer.Push(lilith::LogSignal::kWarn, "crash",
                            "Previous session ended uncleanly (boot_id=" + prev_marker.boot_id + ").");
        }
    }

    TopTab active_tab = TopTab::kPlay;
    SettingsSubTab settings_sub = SettingsSubTab::kGraphics;
    SettingsSubTab prev_settings_sub = SettingsSubTab::kGraphics;
    std::string prev_search_low;
    SystemSubTab sys_sub = SystemSubTab::kHealth;
    ConsoleFilter console_filter = ConsoleFilter::kAll;
    float progress_fraction = 0.0f;
    std::string progress_label = "Ready to play";
    std::string toast_text;
    std::uint32_t toast_col = kColOk;
    Uint64 toast_until_ms = 0;

    // First-time setup state: 0 = portable (<launcher_dir>/profile), 1 = custom, 2 = system default.
    const std::filesystem::path default_sys_dir = lilith::DefaultLauncherDataDir();
    const std::filesystem::path portable_data_dir = launcher_dir / "profile";
    int setup_choice = is_portable_config ? 0 : 0;
    char setup_custom_dir[512] = {};
    if (!cfg.data_root.empty() && cfg.data_root != default_sys_dir.string() &&
        cfg.data_root != portable_data_dir.string()) {
        std::snprintf(setup_custom_dir, sizeof(setup_custom_dir), "%s", cfg.data_root.c_str());
        setup_choice = 1;
    } else if (!is_portable_config && cfg.setup_complete && cfg.data_root == default_sys_dir.string()) {
        setup_choice = 2;
    }
    std::string setup_error;
    bool setup_from_settings = false;

    auto show_toast = [&](const std::string& msg, std::uint32_t c) {
        toast_text = msg;
        toast_col = c;
        toast_until_ms = SDL_GetTicks() + 2600ULL;
    };

    auto apply_profile_location = [&](int choice, const std::string& custom_path, std::string& err_out) -> bool {
        err_out.clear();
        std::filesystem::path next_cfg_path;
        std::filesystem::path next_data_root;
        if (choice == 0) {
            next_data_root = portable_data_dir;
            next_cfg_path = launcher_dir / "lilith_config.json";
        } else if (choice == 1) {
            if (custom_path.empty()) {
                err_out = "Choose a custom folder first.";
                return false;
            }
            std::filesystem::path cp(custom_path);
            if (!cp.is_absolute()) {
                err_out = "Custom folder must be an absolute path.";
                return false;
            }
            next_data_root = cp;
            next_cfg_path = cp / "lilith_config.json";
        } else {
            next_data_root = default_sys_dir;
            next_cfg_path = lilith::DefaultConfigPath();
        }
        std::string werr;
        if (!lilith::IsDirectoryWritable(next_data_root, true, werr)) {
            err_out = werr;
            return false;
        }
        std::filesystem::path next_cache_root = next_data_root / "cache";
        if (!lilith::IsDirectoryWritable(next_cache_root, true, werr)) {
            err_out = werr;
            return false;
        }
        if (choice == 1) {
            if (!lilith::SaveLocationPointer(next_data_root, werr)) {
                err_out = werr;
                return false;
            }
        } else {
            lilith::ClearLocationPointer();
        }
        lilith::LauncherConfig cand = cfg;
        cand.setup_complete = true;
        cand.data_root = next_data_root.string();
        cand.cache_root = next_cache_root.string();
        std::vector<std::string> errs;
        if (!lilith::SaveConfigToFile(next_cfg_path, cand, val_opts, errs)) {
            err_out = errs.empty() ? "Failed to save config at selected folder." : errs.front();
            return false;
        }
        cfg = std::move(cand);
        config_path = next_cfg_path;
        is_portable_config = (choice == 0);
        show_setup_screen = false;
        setup_from_settings = false;
        inline_error_banner.clear();
        log_buffer.Push(lilith::LogSignal::kPass, "config", "Profile folder: " + cfg.data_root);
        show_toast("Profile folder saved", kColOk);
        return true;
    };

    auto index_of = [](const char* const* items, int count, const std::string& val, int fallback = 0) {
        for (int i = 0; i < count; ++i) {
            if (val == items[i]) return i;
        }
        return fallback;
    };

    static const char* const kConsoleVals[] = {"series-x", "series-s"};
    static const char* const kResVals[] = {"auto", "1280x720", "1280x800", "1920x1080", "2560x1440", "3440x1440", "3840x1200", "3840x2160", "custom"};
    static const char* const kResLabels[] = {"Auto (default)", "1280 x 720", "1280 x 800", "1920 x 1080", "2560 x 1440", "3440 x 1440 (UW)", "3840 x 1200", "3840 x 2160 (4K)", "Custom..."};
    static const char* const kDisplayVals[] = {"auto", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
    static const char* const kDisplayLabels[] = {"Auto (primary)", "Monitor 1", "Monitor 2", "Monitor 3", "Monitor 4", "Monitor 5", "Monitor 6", "Monitor 7", "Monitor 8", "Monitor 9", "Monitor 10", "Monitor 11", "Monitor 12", "Monitor 13", "Monitor 14", "Monitor 15", "Monitor 16"};
    static const char* const kHudVals[] = {"centered", "screen edges"};
    static const char* const kHudLabels[] = {"Centered", "Screen edges"};
    static const char* const kF10Vals[] = {"bwcompat", "game"};
    static const char* const kF10Labels[] = {"Blackwall Compatibility", "Game"};
    static const char* const kDispVals[] = {"auto", "borderless", "windowed"};
    static const char* const kDispLabels[] = {"Auto", "Borderless", "Windowed"};
    static const char* const kVsyncVals[] = {"auto", "0", "1"};
    static const char* const kVsyncLabels[] = {"Auto", "Off", "On"};
    static const char* const kHdrVals[] = {"off", "on", "renodx"};
    static const char* const kHdrLabels[] = {"Off (SDR)", "HDR10", "RenoDX HDR"};
    static const char* const kLangVals[] = {"auto", "en-US", "fr-FR", "de-DE", "it-IT", "es-ES", "es-MX", "pt-BR", "pt-PT", "ru-RU", "pl-PL", "ko-KR", "zh-CN", "zh-TW"};
    static const char* const kLangLabels[] = {"Auto", "English (US)", "French", "German", "Italian", "Spanish (ES)", "Spanish (MX)", "Portuguese (BR)", "Portuguese (PT)", "Russian", "Polish", "Korean", "Chinese (SC)", "Chinese (TC)"};
    static const char* const kUpVals[] = {"off", "dlss", "fsr", "xess"};
    static const char* const kUpLabels[] = {"Game Default", "DLSS", "FSR", "XeSS"};
    static const char* const kUpModeVals[] = {"auto", "native", "ultra quality", "quality", "balanced", "performance", "ultra performance"};
    static const char* const kUpModeLabels[] = {"Auto", "Native (DLAA)", "Ultra Quality", "Quality", "Balanced", "Performance", "Ultra Performance"};
    static const char* const kPresetVals[] = {"default", "m", "l", "k", "j", "e", "d", "c", "b", "a"};
    static const char* const kPresetLabels[] = {"Default", "M", "L", "K", "J", "E", "D", "C", "B", "A"};
    static const char* const kInt8Vals[] = {"off", "auto-precision", "auto-performance", "m-int8", "m-perf", "l-int8", "l-perf"};
    static const char* const kInt8Labels[] = {"Off", "Auto Precision", "Auto Performance", "M INT8", "M Perf", "L INT8", "L Perf"};
    static const char* const kInt8FgVals[] = {"dlss", "xess"};
    static const char* const kInt8FgLabels[] = {"DLSS", "XeSS"};
    static const char* const kSharpVals[] = {"auto", "off", "0.1", "0.2", "0.3", "0.4", "0.5", "0.6", "0.7", "0.8", "0.9", "1"};
    static const char* const kSharpLabels[] = {"Auto", "Off", "0.1", "0.2", "0.3", "0.4", "0.5", "0.6", "0.7", "0.8", "0.9", "1.0"};
    static const char* const kSharpenerVals[] = {"rcas", "cas"};
    static const char* const kSharpenerLabels[] = {"RCAS", "CAS"};
    static const char* const kFgVals[] = {"off", "2x", "3x", "4x"};
    static const char* const kFgLabels[] = {"Off", "2x", "3x", "4x"};
    static const char* const kFgImplVals[] = {"auto", "dlss", "fsr", "xess"};
    static const char* const kFgImplLabels[] = {"Auto", "DLSS FG", "FSR FG", "XeSS FG"};
    static const char* const kReflexVals[] = {"auto", "off", "on", "boost"};
    static const char* const kReflexLabels[] = {"Auto", "Off", "On", "Boost"};
    static const char* const kRrVals[] = {"off", "on", "force on"};
    static const char* const kRrLabels[] = {"Off", "On", "Force On"};
    static const char* const kTexVals[] = {"full", "1 level down", "2 levels down"};
    static const char* const kTexLabels[] = {"Full", "1 Level Down", "2 Levels Down"};
    static const char* const kDrawVals[] = {"auto", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%", "125%", "150%"};
    static const char* const kDrawLabels[] = {"Auto", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%", "125%", "150%"};
    static const char* const kDensVals[] = {"auto", "0%", "10%", "25%", "40%", "50%", "65%", "75%", "85%", "100%", "125%", "150%"};
    static const char* const kDensLabels[] = {"Auto", "0%", "10%", "25%", "40%", "50%", "65%", "75%", "85%", "100%", "125%", "150%"};
    static const char* const kTriVals[] = {"auto", "on", "off"};
    static const char* const kTriLabels[] = {"Auto", "On", "Off"};
    static const char* const kYelVals[] = {"auto", "0%", "25%", "50%", "75%", "100%"};
    static const char* const kYelLabels[] = {"Auto", "0%", "25%", "50%", "75%", "100%"};
    static const char* const kHpVals[] = {"auto", "1", "0"};
    static const char* const kHpLabels[] = {"Auto", "Headphones", "Speakers"};
    static const char* const kSpeakerVals[] = {"auto", "off", "police", "all"};
    static const char* const kSpeakerLabels[] = {"Auto", "Off", "Police Radio", "All Audio"};
    static const char* const kLedVals[] = {"auto", "dynamic", "off"};
    static const char* const kLedLabels[] = {"Auto", "Dynamic", "Off"};
    static const char* const kPerfAlertsVals[] = {"auto", "always", "off"};
    static const char* const kPerfAlertsLabels[] = {"Auto", "Always", "Off"};
    static const char* const kPanelScaleVals[] = {"auto", "75%", "100%", "125%", "150%", "200%"};
    static const char* const kPanelScaleLabels[] = {"Auto", "75%", "100%", "125%", "150%", "200%"};
    static const char* const kPanelOpVals[] = {"auto", "30%", "50%", "65%", "80%", "90%", "100%"};
    static const char* const kPanelOpLabels[] = {"Auto", "30%", "50%", "65%", "80%", "90%", "100%"};
    static const char* const kPanelCornerVals[] = {"auto", "top-left", "top-right", "bottom-left", "bottom-right"};
    static const char* const kPanelCornerLabels[] = {"Auto", "Top Left", "Top Right", "Bottom Left", "Bottom Right"};
    static const char* const kOvThemeVals[] = {"blackwall", "sunset", "ember", "obsidian", "paper", "zinc", "chalk", "ink"};
    static const char* const kOvThemeLabels[] = {"Blackwall", "Dusk", "Ember", "Obsidian", "Paper", "Zinc", "Chalk", "Ink"};
    static const char* const kNrScaleVals[] = {"25%", "30%", "35%", "40%", "45%", "50%", "55%", "60%", "65%", "70%", "75%", "80%", "85%", "90%", "95%", "100%"};
    static const char* const kNrScaleLabels[] = {"25%", "30%", "35%", "40%", "45%", "50% (Performance)", "55%", "60% (Balanced)", "65%", "70% (Quality)", "75%", "80%", "85%", "90%", "95%", "100%"};
    static const char* const kNrStyleVals[] = {"standard", "natural", "cinematic", "3"};
    static const char* const kNrStyleLabels[] = {"Standard", "Natural", "Cinematic", "Style 3"};
    static const char* const kNrPresetVals[] = {"0", "1", "2", "3"};
    static const char* const kNrPresetLabels[] = {"0 (default)", "1", "2", "3"};
    static const char* const kNrPctVals[] = {"0%", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"};
    static const char* const kNrPctLabels[] = {"0%", "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"};
    static const char* const kNrSkinVals[] = {"auto", "0%", "25%", "50%", "75%", "100%"};
    static const char* const kNrSkinLabels[] = {"Auto", "0%", "25%", "50%", "75%", "100%"};
    static const char* const kExpVals[] = {"-2.0", "-1.5", "-1.0", "-0.5", "0.0", "+0.5", "+1.0", "+1.5", "+2.0"};
    static const char* const kExpLabels[] = {"-2.0 EV", "-1.5 EV", "-1.0 EV", "-0.5 EV", "0.0 EV", "+0.5 EV", "+1.0 EV", "+1.5 EV", "+2.0 EV"};
    static const char* const kFwReachVals[] = {"1.0", "1.5", "1.9", "2.5", "3.0", "4.0"};
    static const char* const kFwReachLabels[] = {"1.0 deg", "1.5 deg", "1.9 deg", "2.5 deg", "3.0 deg", "4.0 deg"};
    static const char* const kTrigStrVals[] = {"auto", "strong", "medium", "weak", "off"};
    static const char* const kTrigStrLabels[] = {"Auto", "Strong", "Medium", "Weak", "Off"};
    static const char* const kPrepModeVals[] = {"full", "balanced", "fast"};
    static const char* const kPrepModeLabels[] = {"Full", "Balanced", "Fast"};
    static const char* const kDredVals[] = {"off", "1", "hw"};
    static const char* const kDredLabels[] = {"Off", "Standard", "Hardware"};
    static const char* const kGpuUploadVals[] = {"auto", "off"};
    static const char* const kGpuUploadLabels[] = {"Auto", "Off"};
    static const char* const kTaaVals[] = {"auto", "0", "1", "2"};
    static const char* const kTaaLabels[] = {"Auto", "Off (0)", "On (1)", "High (2)"};
    static const char* const kScaleModeVals[] = {"auto", "1/1", "29/30", "9/10", "4/5", "3/4", "2/3", "1/2"};
    static const char* const kScaleModeLabels[] = {"Auto", "1/1", "29/30", "9/10", "4/5", "3/4", "2/3", "1/2"};
    static const char* const kMbLimVals[] = {"auto", "4", "8", "12", "16", "24", "32"};
    static const char* const kMbLimLabels[] = {"Auto", "4", "8", "12", "16", "24", "32"};
    static const char* const kMbScVals[] = {"auto", "0.25", "0.5", "0.75", "1", "1.5", "2"};
    static const char* const kMbScLabels[] = {"Auto", "0.25", "0.5", "0.75", "1.0", "1.5", "2.0"};
    static const char* const kUiScaleVals[] = {"auto", "85%", "100%", "115%", "125%", "140%"};
    static const char* const kUiScaleLabels[] = {"Auto", "85%", "100%", "115%", "125%", "140%"};
    static const char* const kPromptVals[] = {"auto", "keys", "xbox", "playstation"};
    static const char* const kPromptLabels[] = {"Auto", "PC Keys", "Xbox", "PlayStation"};
    static const char* const kAutoCenterVals[] = {"auto", "off", "on"};
    static const char* const kAutoCenterLabels[] = {"Auto", "Off", "Stock"};
    static const char* const kSprintVals[] = {"tap", "holda", "click", "hold"};
    static const char* const kSprintLabels[] = {"Tap A", "Hold A", "Click LS", "Hold LS"};
    static const char* const kGasVals[] = {"0", "300", "500", "700", "1000", "1500"};
    static const char* const kGasLabels[] = {"Off", "300 ms", "500 ms", "700 ms", "1000 ms", "1500 ms"};
    static const char* const kQualityOvVals[] = {"default", "low", "medium", "high", "ultra"};
    static const char* const kQualityOvLabels[] = {"Default", "Low", "Medium", "High", "Ultra"};

    int edit_compat_renderer_idx =
        (cfg.compat_renderer == "translated") ? 1 : (cfg.compat_renderer == "native") ? 2 : 0;
    int edit_console_idx = index_of(kConsoleVals, 2, cfg.compat_console);
    char edit_compat_exe[512] = {};
    std::snprintf(edit_compat_exe, sizeof(edit_compat_exe), "%s", cfg.compat_exe_path.c_str());
    char edit_mods_dir[512] = {};
    std::snprintf(edit_mods_dir, sizeof(edit_mods_dir), "%s", cfg.compat_mods_dir.c_str());
    int edit_gpu_idx = (cfg.gpu_backend == "vulkan") ? 1 : 0;
    int edit_frame_cap = cfg.frame_cap;
    int edit_pipeline_workers = cfg.pipeline_workers;
    int edit_shader_cap = cfg.shader_thread_cap;
    bool edit_shader_quiet = cfg.shader_quiet_background;
    char edit_save_root[512] = {};
    std::snprintf(edit_save_root, sizeof(edit_save_root), "%s", cfg.save_root.c_str());

    int edit_res_idx = index_of(kResVals, 9, cfg.compat_resolution, 8);
    int edit_res_w = 1920;
    int edit_res_h = 1080;
    if (cfg.compat_resolution != "auto") {
        int pw = 0;
        int ph = 0;
        if (lilith::ParseCompatResolution(cfg.compat_resolution, pw, ph)) {
            edit_res_w = pw;
            edit_res_h = ph;
        }
    }
    int edit_display_idx = index_of(kDisplayVals, 17, cfg.compat_display);
    int edit_hud_idx = index_of(kHudVals, 2, cfg.compat_hud_placement);
    int edit_f10_idx = index_of(kF10Vals, 2, cfg.compat_f10_style);
    int edit_disp_idx = index_of(kDispVals, 3, cfg.compat_display_mode);
    int edit_vsync_idx = index_of(kVsyncVals, 3, cfg.compat_vsync);
    int edit_tearing_idx = index_of(kTriVals, 3, cfg.compat_allow_tearing);
    int edit_hdr_idx = index_of(kHdrVals, 3, cfg.compat_hdr);
    int edit_hdr_pw = cfg.compat_hdr_paper_white;
    int edit_hdr_peak = cfg.compat_hdr_peak_nits;
    int edit_hdr_black = cfg.compat_hdr_black_level;
    int edit_hdr_bright = cfg.compat_hdr_brightness;
    int edit_gamma = cfg.compat_gamma;
    int edit_pacing_idx = index_of(kTriVals, 3, cfg.compat_smooth_frame_pacing);
    int edit_perf_alerts_idx = index_of(kPerfAlertsVals, 3, cfg.compat_perf_alerts);
    int edit_panel_scale_idx = index_of(kPanelScaleVals, 6, cfg.compat_panel_scale);
    int edit_panel_op_idx = index_of(kPanelOpVals, 7, cfg.compat_panel_opacity);
    int edit_panel_corner_idx = index_of(kPanelCornerVals, 5, cfg.compat_panel_corner);
    int edit_ov_theme_idx = index_of(kOvThemeVals, 8, cfg.compat_overlay_theme);
    bool edit_ultrawide = cfg.compat_ultrawide;
    bool edit_hide_banner = cfg.compat_hide_pipeline_banner;
    bool edit_perf_ov = cfg.compat_perf_overlay;
    int edit_lang_idx = index_of(kLangVals, 14, cfg.compat_game_language);

    int edit_up_idx = index_of(kUpVals, 4, cfg.compat_upscaler);
    int edit_up_mode_idx = index_of(kUpModeVals, 7, cfg.compat_upscaler_mode);
    int edit_rr_mode_idx = index_of(kUpModeVals, 7, cfg.compat_rr_mode);
    int edit_dlss_preset_idx = index_of(kPresetVals, 10, cfg.compat_dlss_preset);
    int edit_rr_preset_idx = index_of(kPresetVals, 10, cfg.compat_rr_preset);
    int edit_int8_idx = index_of(kInt8Vals, 7, cfg.compat_dlss_int8);
    int edit_int8_fg_idx = index_of(kInt8FgVals, 2, cfg.compat_dlss_int8_fg_engine);
    int edit_sharp_idx = index_of(kSharpVals, 12, cfg.compat_sharpening);
    int edit_sharpener_idx = index_of(kSharpenerVals, 2, cfg.compat_sharpener);
    int edit_fg_idx = index_of(kFgVals, 4, cfg.compat_frame_generation);
    int edit_fg_impl_idx = index_of(kFgImplVals, 4, cfg.compat_frame_generator);
    int edit_reflex_idx = index_of(kReflexVals, 4, cfg.compat_reflex);
    bool edit_fw_on = cfg.compat_frame_warp;
    int edit_fw_reach_idx = index_of(kFwReachVals, 6, cfg.compat_frame_warp_reach, 2);
    int edit_rr_idx = index_of(kRrVals, 3, cfg.compat_ray_reconstruction);
    bool edit_max_rt = cfg.compat_max_rt;
    int edit_nr_idx = index_of(kRrVals, 3, cfg.compat_neural_rendering);
    int edit_nr_scale_idx = index_of(kNrScaleVals, 16, cfg.compat_nr_scale, 9);
    int edit_nr_style_idx = index_of(kNrStyleVals, 4, cfg.compat_nr_style);
    int edit_nr_preset_idx = index_of(kNrPresetVals, 4, cfg.compat_nr_preset);
    int edit_nr_int_idx = index_of(kNrPctVals, 11, cfg.compat_nr_intensity, 10);
    int edit_nr_str_idx = index_of(kNrPctVals, 11, cfg.compat_nr_structure, 10);
    int edit_nr_tone_idx = index_of(kNrPctVals, 11, cfg.compat_nr_tone, 0);
    int edit_nr_skin_idx = index_of(kNrSkinVals, 6, cfg.compat_nr_skin);
    int edit_exp_idx = index_of(kExpVals, 9, cfg.compat_exposure, 4);

    int edit_tex_idx = index_of(kTexVals, 3, cfg.compat_texture_detail);
    bool edit_aniso = cfg.compat_aniso_16;
    bool edit_full_refl = cfg.compat_full_reflections;
    int edit_draw_idx = index_of(kDrawVals, 12, cfg.compat_draw_scale);
    int edit_crowd_idx = index_of(kDensVals, 12, cfg.compat_crowd_density);
    int edit_traffic_idx = index_of(kDensVals, 12, cfg.compat_traffic_density);
    int edit_dof_idx = index_of(kTriVals, 3, cfg.compat_depth_of_field);
    int edit_vig_idx = index_of(kTriVals, 3, cfg.compat_vignette);
    int edit_aim_vig_idx = index_of(kTriVals, 3, cfg.compat_aim_vignette);
    int edit_dark_edges_idx = index_of(kTriVals, 3, cfg.compat_dark_edges);
    int edit_haze_idx = index_of(kTriVals, 3, cfg.compat_heat_haze);
    int edit_yel_idx = index_of(kYelVals, 6, cfg.compat_yellow_filter);
    int edit_rain_idx = index_of(kTriVals, 3, cfg.compat_rain_fix);
    int edit_weather_idx = index_of(kTriVals, 3, cfg.compat_weather_fix);
    bool edit_shadow_fix = cfg.compat_shadow_fix;
    bool edit_amd_foliage = cfg.compat_amd_foliage_fix;
    bool edit_steady_light = cfg.compat_steady_light;
    bool edit_fp = cfg.compat_first_person;
    int edit_fp_fov = cfg.compat_first_person_fov;
    int edit_scale_mode_idx = index_of(kScaleModeVals, 8, cfg.compat_scaling_mode);
    int edit_taa_idx = index_of(kTaaVals, 4, cfg.compat_taa);
    int edit_allow_taa_off_idx = index_of(kTriVals, 3, cfg.compat_allow_taa_off);
    int edit_mb_idx = index_of(kTriVals, 3, cfg.compat_motion_blur);
    int edit_mb_lim_idx = index_of(kMbLimVals, 7, cfg.compat_motion_blur_limit);
    int edit_mb_sc_idx = index_of(kMbScVals, 7, cfg.compat_motion_blur_scale);
    int edit_sync_int = cfg.compat_sync_interval;
    int edit_tree_tess_idx = index_of(kTriVals, 3, cfg.compat_tree_tessellation);

    int edit_async_idx = index_of(kTriVals, 3, cfg.compat_async_compute);
    bool edit_large_pages = cfg.compat_large_pages;
    int edit_gpu_upload_idx = index_of(kGpuUploadVals, 2, cfg.compat_gpu_upload);
    int edit_subrender = cfg.compat_subrender_workers;
    int edit_lazy_pipe_idx = index_of(kTriVals, 3, cfg.compat_lazy_pipelines);
    int edit_prep_mode_idx = index_of(kPrepModeVals, 3, cfg.compat_prepare_mode);
    int edit_dred_idx = index_of(kDredVals, 3, cfg.compat_dred);
    char edit_mip_bias[32] = {};
    std::snprintf(edit_mip_bias, sizeof(edit_mip_bias), "%s", cfg.compat_mip_bias.c_str());
    bool edit_no_mods = cfg.compat_no_mods;
    int edit_cache_gb = cfg.compat_cache_max_gb;
    int edit_stream_mb = cfg.compat_stream_budget_mb;
    int edit_card_mb = cfg.compat_card_budget_mb;
    int edit_kept_mips = cfg.compat_kept_mips_mb;
    int edit_dstorage_gb = cfg.compat_dstorage_cache_gb;
    int edit_hp_idx = index_of(kHpVals, 3, cfg.compat_audio_headphones);
    int edit_audio_buf = cfg.compat_audio_buffer_ms;
    int edit_audio_mmcss_idx = index_of(kTriVals, 3, cfg.compat_audio_mmcss);
    int edit_mnk_idx = index_of(kTriVals, 3, cfg.compat_mnk);
    char edit_bindings_path[512] = {};
    std::snprintf(edit_bindings_path, sizeof(edit_bindings_path), "%s", cfg.compat_bindings_path.c_str());
    int edit_haptics_idx = index_of(kTriVals, 3, cfg.compat_ds_haptics);
    int edit_triggers_idx = index_of(kTriVals, 3, cfg.compat_ds_triggers);
    int edit_ds_trig_str_idx = index_of(kTrigStrVals, 5, cfg.compat_ds_trigger_strength);
    int edit_ds_trig_rumb_idx = index_of(kTriVals, 3, cfg.compat_ds_trigger_rumble);
    int edit_ds_sdl_idx = index_of(kTriVals, 3, cfg.compat_ds_sdl);
    int edit_touchpad_idx = index_of(kTriVals, 3, cfg.compat_ds_touchpad);
    int edit_ds_speaker_idx = index_of(kSpeakerVals, 4, cfg.compat_ds_speaker);
    int edit_ds_bt_spk_idx = index_of(kTriVals, 3, cfg.compat_ds_bt_speaker);
    int edit_ds_radio_idx = index_of(kTriVals, 3, cfg.compat_ds_police_radio);
    int edit_ds_gain = cfg.compat_ds_speaker_gain_db;
    int edit_ds_lightbar_idx = index_of(kLedVals, 3, cfg.compat_ds_lightbar);
    int edit_ds_feel_idx = index_of(kTriVals, 3, cfg.compat_ds_ps5_feel);
    int edit_xbox_led_idx = index_of(kLedVals, 3, cfg.compat_xbox_led);
    int edit_ach_idx = index_of(kTriVals, 3, cfg.compat_achievements);
    int edit_ach_toast_idx = index_of(kTriVals, 3, cfg.compat_achievement_toasts);
    char edit_fsr_path[512] = {};
    std::snprintf(edit_fsr_path, sizeof(edit_fsr_path), "%s", cfg.compat_fsr_path.c_str());
    char edit_xess_path[512] = {};
    std::snprintf(edit_xess_path, sizeof(edit_xess_path), "%s", cfg.compat_xess_path.c_str());
    char edit_dlss_path[512] = {};
    std::snprintf(edit_dlss_path, sizeof(edit_dlss_path), "%s", cfg.compat_dlss_path.c_str());
    char edit_mfg_unlocker[512] = {};
    std::snprintf(edit_mfg_unlocker, sizeof(edit_mfg_unlocker), "%s", cfg.compat_mfg_unlocker.c_str());
    char edit_shader_replace[512] = {};
    std::snprintf(edit_shader_replace, sizeof(edit_shader_replace), "%s", cfg.compat_shader_replace.c_str());
    char edit_custom_env[512] = {};
    std::snprintf(edit_custom_env, sizeof(edit_custom_env), "%s", cfg.compat_custom_env.c_str());
    int edit_ui_scale_idx = index_of(kUiScaleVals, 6, cfg.compat_ui_scale);
    bool edit_auto_min = cfg.compat_auto_minimize;
    bool edit_rem_win = cfg.compat_remember_window;
    bool edit_show_playtime = cfg.show_playtime;

    auto active_bindings_path = [&]() -> std::filesystem::path {
        if (!cfg.compat_bindings_path.empty()) return std::filesystem::path(cfg.compat_bindings_path);
        return lilith::EngineProfileDir(cfg.data_root, "compatibility") / "data" / "bindings.ini";
    };
    lilith::CompatBindingsConfig edit_bindings = lilith::LoadCompatBindings(active_bindings_path());
    int edit_b_prompts_idx = index_of(kPromptVals, 4, edit_bindings.prompts);
    int edit_b_autocenter_idx = index_of(kAutoCenterVals, 3, edit_bindings.vehicle_auto_center);
    int edit_b_sprint_idx = index_of(kSprintVals, 4, edit_bindings.sprint_mode, 1);
    int edit_b_gas_idx = index_of(kGasVals, 6, std::to_string(edit_bindings.gas_rise_ms));

    auto sync_editors_from_cfg = [&]() {
        edit_compat_renderer_idx =
            (cfg.compat_renderer == "translated") ? 1 : (cfg.compat_renderer == "native") ? 2 : 0;
        edit_console_idx = index_of(kConsoleVals, 2, cfg.compat_console);
        std::snprintf(edit_compat_exe, sizeof(edit_compat_exe), "%s", cfg.compat_exe_path.c_str());
        std::snprintf(edit_mods_dir, sizeof(edit_mods_dir), "%s", cfg.compat_mods_dir.c_str());
        std::snprintf(edit_fsr_path, sizeof(edit_fsr_path), "%s", cfg.compat_fsr_path.c_str());
        std::snprintf(edit_xess_path, sizeof(edit_xess_path), "%s", cfg.compat_xess_path.c_str());
        std::snprintf(edit_dlss_path, sizeof(edit_dlss_path), "%s", cfg.compat_dlss_path.c_str());
        std::snprintf(edit_mfg_unlocker, sizeof(edit_mfg_unlocker), "%s", cfg.compat_mfg_unlocker.c_str());
        std::snprintf(edit_shader_replace, sizeof(edit_shader_replace), "%s", cfg.compat_shader_replace.c_str());
        std::snprintf(edit_bindings_path, sizeof(edit_bindings_path), "%s", cfg.compat_bindings_path.c_str());
        std::snprintf(edit_custom_env, sizeof(edit_custom_env), "%s", cfg.compat_custom_env.c_str());
        std::snprintf(edit_mip_bias, sizeof(edit_mip_bias), "%s", cfg.compat_mip_bias.c_str());
        edit_gpu_idx = (cfg.gpu_backend == "vulkan") ? 1 : 0;
        edit_frame_cap = cfg.frame_cap;
        edit_pipeline_workers = cfg.pipeline_workers;
        edit_shader_cap = cfg.shader_thread_cap;
        edit_shader_quiet = cfg.shader_quiet_background;
        std::snprintf(edit_save_root, sizeof(edit_save_root), "%s", cfg.save_root.c_str());
        edit_res_idx = index_of(kResVals, 9, cfg.compat_resolution, 8);
        if (cfg.compat_resolution != "auto") {
            int pw = 0;
            int ph = 0;
            if (lilith::ParseCompatResolution(cfg.compat_resolution, pw, ph)) {
                edit_res_w = pw;
                edit_res_h = ph;
            }
        }
        edit_display_idx = index_of(kDisplayVals, 17, cfg.compat_display);
        edit_hud_idx = index_of(kHudVals, 2, cfg.compat_hud_placement);
        edit_f10_idx = index_of(kF10Vals, 2, cfg.compat_f10_style);
        edit_disp_idx = index_of(kDispVals, 3, cfg.compat_display_mode);
        edit_vsync_idx = index_of(kVsyncVals, 3, cfg.compat_vsync);
        edit_tearing_idx = index_of(kTriVals, 3, cfg.compat_allow_tearing);
        edit_hdr_idx = index_of(kHdrVals, 3, cfg.compat_hdr);
        edit_hdr_pw = cfg.compat_hdr_paper_white;
        edit_hdr_peak = cfg.compat_hdr_peak_nits;
        edit_hdr_black = cfg.compat_hdr_black_level;
        edit_hdr_bright = cfg.compat_hdr_brightness;
        edit_gamma = cfg.compat_gamma;
        edit_pacing_idx = index_of(kTriVals, 3, cfg.compat_smooth_frame_pacing);
        edit_perf_alerts_idx = index_of(kPerfAlertsVals, 3, cfg.compat_perf_alerts);
        edit_panel_scale_idx = index_of(kPanelScaleVals, 6, cfg.compat_panel_scale);
        edit_panel_op_idx = index_of(kPanelOpVals, 7, cfg.compat_panel_opacity);
        edit_panel_corner_idx = index_of(kPanelCornerVals, 5, cfg.compat_panel_corner);
        edit_ov_theme_idx = index_of(kOvThemeVals, 8, cfg.compat_overlay_theme);
        edit_ultrawide = cfg.compat_ultrawide;
        edit_hide_banner = cfg.compat_hide_pipeline_banner;
        edit_perf_ov = cfg.compat_perf_overlay;
        edit_lang_idx = index_of(kLangVals, 14, cfg.compat_game_language);
        edit_up_idx = index_of(kUpVals, 4, cfg.compat_upscaler);
        edit_up_mode_idx = index_of(kUpModeVals, 7, cfg.compat_upscaler_mode);
        edit_rr_mode_idx = index_of(kUpModeVals, 7, cfg.compat_rr_mode);
        edit_dlss_preset_idx = index_of(kPresetVals, 10, cfg.compat_dlss_preset);
        edit_rr_preset_idx = index_of(kPresetVals, 10, cfg.compat_rr_preset);
        edit_int8_idx = index_of(kInt8Vals, 7, cfg.compat_dlss_int8);
        edit_int8_fg_idx = index_of(kInt8FgVals, 2, cfg.compat_dlss_int8_fg_engine);
        edit_sharp_idx = index_of(kSharpVals, 12, cfg.compat_sharpening);
        edit_sharpener_idx = index_of(kSharpenerVals, 2, cfg.compat_sharpener);
        edit_fg_idx = index_of(kFgVals, 4, cfg.compat_frame_generation);
        edit_fg_impl_idx = index_of(kFgImplVals, 4, cfg.compat_frame_generator);
        edit_reflex_idx = index_of(kReflexVals, 4, cfg.compat_reflex);
        edit_fw_on = cfg.compat_frame_warp;
        edit_fw_reach_idx = index_of(kFwReachVals, 6, cfg.compat_frame_warp_reach, 2);
        edit_rr_idx = index_of(kRrVals, 3, cfg.compat_ray_reconstruction);
        edit_max_rt = cfg.compat_max_rt;
        edit_nr_idx = index_of(kRrVals, 3, cfg.compat_neural_rendering);
        edit_nr_scale_idx = index_of(kNrScaleVals, 16, cfg.compat_nr_scale, 9);
        edit_nr_style_idx = index_of(kNrStyleVals, 4, cfg.compat_nr_style);
        edit_nr_preset_idx = index_of(kNrPresetVals, 4, cfg.compat_nr_preset);
        edit_nr_int_idx = index_of(kNrPctVals, 11, cfg.compat_nr_intensity, 10);
        edit_nr_str_idx = index_of(kNrPctVals, 11, cfg.compat_nr_structure, 10);
        edit_nr_tone_idx = index_of(kNrPctVals, 11, cfg.compat_nr_tone, 0);
        edit_nr_skin_idx = index_of(kNrSkinVals, 6, cfg.compat_nr_skin);
        edit_exp_idx = index_of(kExpVals, 9, cfg.compat_exposure, 4);
        edit_tex_idx = index_of(kTexVals, 3, cfg.compat_texture_detail);
        edit_aniso = cfg.compat_aniso_16;
        edit_full_refl = cfg.compat_full_reflections;
        edit_draw_idx = index_of(kDrawVals, 12, cfg.compat_draw_scale);
        edit_crowd_idx = index_of(kDensVals, 12, cfg.compat_crowd_density);
        edit_traffic_idx = index_of(kDensVals, 12, cfg.compat_traffic_density);
        edit_dof_idx = index_of(kTriVals, 3, cfg.compat_depth_of_field);
        edit_vig_idx = index_of(kTriVals, 3, cfg.compat_vignette);
        edit_aim_vig_idx = index_of(kTriVals, 3, cfg.compat_aim_vignette);
        edit_dark_edges_idx = index_of(kTriVals, 3, cfg.compat_dark_edges);
        edit_haze_idx = index_of(kTriVals, 3, cfg.compat_heat_haze);
        edit_yel_idx = index_of(kYelVals, 6, cfg.compat_yellow_filter);
        edit_rain_idx = index_of(kTriVals, 3, cfg.compat_rain_fix);
        edit_weather_idx = index_of(kTriVals, 3, cfg.compat_weather_fix);
        edit_shadow_fix = cfg.compat_shadow_fix;
        edit_amd_foliage = cfg.compat_amd_foliage_fix;
        edit_steady_light = cfg.compat_steady_light;
        edit_fp = cfg.compat_first_person;
        edit_fp_fov = cfg.compat_first_person_fov;
        edit_scale_mode_idx = index_of(kScaleModeVals, 8, cfg.compat_scaling_mode);
        edit_taa_idx = index_of(kTaaVals, 4, cfg.compat_taa);
        edit_allow_taa_off_idx = index_of(kTriVals, 3, cfg.compat_allow_taa_off);
        edit_mb_idx = index_of(kTriVals, 3, cfg.compat_motion_blur);
        edit_mb_lim_idx = index_of(kMbLimVals, 7, cfg.compat_motion_blur_limit);
        edit_mb_sc_idx = index_of(kMbScVals, 7, cfg.compat_motion_blur_scale);
        edit_sync_int = cfg.compat_sync_interval;
        edit_tree_tess_idx = index_of(kTriVals, 3, cfg.compat_tree_tessellation);
        edit_async_idx = index_of(kTriVals, 3, cfg.compat_async_compute);
        edit_large_pages = cfg.compat_large_pages;
        edit_gpu_upload_idx = index_of(kGpuUploadVals, 2, cfg.compat_gpu_upload);
        edit_subrender = cfg.compat_subrender_workers;
        edit_lazy_pipe_idx = index_of(kTriVals, 3, cfg.compat_lazy_pipelines);
        edit_prep_mode_idx = index_of(kPrepModeVals, 3, cfg.compat_prepare_mode);
        edit_dred_idx = index_of(kDredVals, 3, cfg.compat_dred);
        edit_no_mods = cfg.compat_no_mods;
        edit_cache_gb = cfg.compat_cache_max_gb;
        edit_stream_mb = cfg.compat_stream_budget_mb;
        edit_card_mb = cfg.compat_card_budget_mb;
        edit_kept_mips = cfg.compat_kept_mips_mb;
        edit_dstorage_gb = cfg.compat_dstorage_cache_gb;
        edit_hp_idx = index_of(kHpVals, 3, cfg.compat_audio_headphones);
        edit_audio_buf = cfg.compat_audio_buffer_ms;
        edit_audio_mmcss_idx = index_of(kTriVals, 3, cfg.compat_audio_mmcss);
        edit_mnk_idx = index_of(kTriVals, 3, cfg.compat_mnk);
        edit_haptics_idx = index_of(kTriVals, 3, cfg.compat_ds_haptics);
        edit_triggers_idx = index_of(kTriVals, 3, cfg.compat_ds_triggers);
        edit_ds_trig_str_idx = index_of(kTrigStrVals, 5, cfg.compat_ds_trigger_strength);
        edit_ds_trig_rumb_idx = index_of(kTriVals, 3, cfg.compat_ds_trigger_rumble);
        edit_ds_sdl_idx = index_of(kTriVals, 3, cfg.compat_ds_sdl);
        edit_touchpad_idx = index_of(kTriVals, 3, cfg.compat_ds_touchpad);
        edit_ds_speaker_idx = index_of(kSpeakerVals, 4, cfg.compat_ds_speaker);
        edit_ds_bt_spk_idx = index_of(kTriVals, 3, cfg.compat_ds_bt_speaker);
        edit_ds_radio_idx = index_of(kTriVals, 3, cfg.compat_ds_police_radio);
        edit_ds_gain = cfg.compat_ds_speaker_gain_db;
        edit_ds_lightbar_idx = index_of(kLedVals, 3, cfg.compat_ds_lightbar);
        edit_ds_feel_idx = index_of(kTriVals, 3, cfg.compat_ds_ps5_feel);
        edit_xbox_led_idx = index_of(kLedVals, 3, cfg.compat_xbox_led);
        edit_ach_idx = index_of(kTriVals, 3, cfg.compat_achievements);
        edit_ach_toast_idx = index_of(kTriVals, 3, cfg.compat_achievement_toasts);
        edit_ui_scale_idx = index_of(kUiScaleVals, 6, cfg.compat_ui_scale);
        edit_auto_min = cfg.compat_auto_minimize;
        edit_rem_win = cfg.compat_remember_window;
        edit_show_playtime = cfg.show_playtime;
        edit_bindings = lilith::LoadCompatBindings(active_bindings_path());
        edit_b_prompts_idx = index_of(kPromptVals, 4, edit_bindings.prompts);
        edit_b_autocenter_idx = index_of(kAutoCenterVals, 3, edit_bindings.vehicle_auto_center);
        edit_b_sprint_idx = index_of(kSprintVals, 4, edit_bindings.sprint_mode, 1);
        edit_b_gas_idx = index_of(kGasVals, 6, std::to_string(edit_bindings.gas_rise_ms));
    };

    auto save_candidate = [&](lilith::LauncherConfig cand, const char* msg) {
        std::vector<std::string> errs;
        if (lilith::SaveConfigToFile(config_path, cand, val_opts, errs)) {
            const float prev_mul = ui_scale_mul;
            cfg = std::move(cand);
            ui_scale_mul = parse_ui_scale_mul(cfg.compat_ui_scale);
            if (std::fabs(ui_scale_mul - prev_mul) > 0.01f) {
                layout_scale = std::clamp(base_layout_scale * ui_scale_mul, 0.75f, 2.5f);
                ApplyBlackwallStyle(ImGui::GetStyle(), layout_scale);
                fonts = RebuildFonts(io, renderer, layout_scale, pixel_density, true);
            }
            if (cfg.engine == "compatibility" && !cfg.data_root.empty()) {
                std::string ini_err;
                const auto cdata = lilith::EngineProfileDir(cfg.data_root, "compatibility") / "data";
                if (!lilith::SyncCompatSettingsIni(cdata, cfg, ini_err, cfg.package_dir)) {
                    log_buffer.Push(lilith::LogSignal::kWarn, "settings.ini", ini_err);
                }
                if (cfg.active_profile != "Default") {
                    std::string perr;
                    lilith::SaveNamedProfile(cfg.data_root, cfg.active_profile, cfg, perr);
                }
            }
            inline_error_banner.clear();
            log_buffer.Push(lilith::LogSignal::kPass, "config", msg);
            show_toast(msg, kColOk);
            return true;
        }
        inline_error_banner = errs.empty() ? "Failed to save settings." : errs.front();
        for (const auto& se : errs) log_buffer.Push(lilith::LogSignal::kFail, "config", se);
        show_toast("Save failed", kColFail);
        return false;
    };
    // Build a config from the Settings tab editors; used for auto-save.
    auto build_settings_candidate = [&]() -> lilith::LauncherConfig {
        const char* bs[] = {"d3d12", "vulkan"};
        const char* rs[] = {"auto", "translated", "native"};
        lilith::LauncherConfig cand = cfg;
        cand.setup_complete = true;
        cand.gpu_backend = bs[std::clamp(edit_gpu_idx, 0, 1)];
        cand.compat_renderer = rs[std::clamp(edit_compat_renderer_idx, 0, 2)];
        cand.compat_console = kConsoleVals[std::clamp(edit_console_idx, 0, 1)];
        cand.compat_exe_path = edit_compat_exe;
        cand.compat_mods_dir = edit_mods_dir;
        cand.frame_cap = std::clamp(edit_frame_cap, -1, 1000);
        cand.pipeline_workers = std::clamp(edit_pipeline_workers, 0, 128);
        cand.shader_thread_cap = std::clamp(edit_shader_cap, 0, 64);
        cand.shader_quiet_background = edit_shader_quiet;
        cand.save_root = edit_save_root;

        const int ridx = std::clamp(edit_res_idx, 0, 8);
        if (ridx == 8) {
            const int rw = std::clamp((edit_res_w + 1) & ~1, 640, 7680);
            const int rh = std::clamp((edit_res_h + 1) & ~1, 360, 4320);
            cand.compat_resolution = std::to_string(rw) + "x" + std::to_string(rh);
        } else {
            cand.compat_resolution = kResVals[ridx];
        }
        cand.compat_display = kDisplayVals[std::clamp(edit_display_idx, 0, 16)];
        cand.compat_hud_placement = kHudVals[std::clamp(edit_hud_idx, 0, 1)];
        cand.compat_f10_style = kF10Vals[std::clamp(edit_f10_idx, 0, 1)];
        cand.compat_display_mode = kDispVals[std::clamp(edit_disp_idx, 0, 2)];
        cand.compat_vsync = kVsyncVals[std::clamp(edit_vsync_idx, 0, 2)];
        cand.compat_allow_tearing = kTriVals[std::clamp(edit_tearing_idx, 0, 2)];
        cand.compat_hdr = kHdrVals[std::clamp(edit_hdr_idx, 0, 2)];
        cand.compat_hdr_paper_white = std::clamp(edit_hdr_pw, 0, 500);
        cand.compat_hdr_peak_nits = std::clamp(edit_hdr_peak, 0, 4000);
        cand.compat_hdr_black_level = std::clamp(edit_hdr_black, -1, 100);
        cand.compat_hdr_brightness = std::clamp(edit_hdr_bright, -1, 100);
        cand.compat_gamma = std::clamp(edit_gamma, -1, 30);
        cand.compat_smooth_frame_pacing = kTriVals[std::clamp(edit_pacing_idx, 0, 2)];
        cand.compat_perf_alerts = kPerfAlertsVals[std::clamp(edit_perf_alerts_idx, 0, 2)];
        cand.compat_panel_scale = kPanelScaleVals[std::clamp(edit_panel_scale_idx, 0, 5)];
        cand.compat_panel_opacity = kPanelOpVals[std::clamp(edit_panel_op_idx, 0, 6)];
        cand.compat_panel_corner = kPanelCornerVals[std::clamp(edit_panel_corner_idx, 0, 4)];
        cand.compat_overlay_theme = kOvThemeVals[std::clamp(edit_ov_theme_idx, 0, 7)];
        cand.compat_ultrawide = edit_ultrawide;
        cand.compat_hide_pipeline_banner = edit_hide_banner;
        cand.compat_perf_overlay = edit_perf_ov;
        cand.compat_game_language = kLangVals[std::clamp(edit_lang_idx, 0, 13)];

        cand.compat_upscaler = kUpVals[std::clamp(edit_up_idx, 0, 3)];
        cand.compat_upscaler_mode = kUpModeVals[std::clamp(edit_up_mode_idx, 0, 6)];
        cand.compat_rr_mode = kUpModeVals[std::clamp(edit_rr_mode_idx, 0, 6)];
        cand.compat_dlss_preset = kPresetVals[std::clamp(edit_dlss_preset_idx, 0, 9)];
        cand.compat_rr_preset = kPresetVals[std::clamp(edit_rr_preset_idx, 0, 9)];
        cand.compat_dlss_int8 = kInt8Vals[std::clamp(edit_int8_idx, 0, 6)];
        cand.compat_dlss_int8_fg_engine = kInt8FgVals[std::clamp(edit_int8_fg_idx, 0, 1)];
        cand.compat_sharpening = kSharpVals[std::clamp(edit_sharp_idx, 0, 11)];
        cand.compat_sharpener = kSharpenerVals[std::clamp(edit_sharpener_idx, 0, 1)];
        cand.compat_frame_generation = kFgVals[std::clamp(edit_fg_idx, 0, 3)];
        cand.compat_frame_generator = kFgImplVals[std::clamp(edit_fg_impl_idx, 0, 3)];
        cand.compat_reflex = kReflexVals[std::clamp(edit_reflex_idx, 0, 3)];
        cand.compat_frame_warp = edit_fw_on;
        cand.compat_frame_warp_reach = kFwReachVals[std::clamp(edit_fw_reach_idx, 0, 5)];
        cand.compat_ray_reconstruction = kRrVals[std::clamp(edit_rr_idx, 0, 2)];
        cand.compat_max_rt = edit_max_rt;
        cand.compat_neural_rendering = kRrVals[std::clamp(edit_nr_idx, 0, 2)];
        cand.compat_nr_scale = kNrScaleVals[std::clamp(edit_nr_scale_idx, 0, 15)];
        cand.compat_nr_style = kNrStyleVals[std::clamp(edit_nr_style_idx, 0, 3)];
        cand.compat_nr_preset = kNrPresetVals[std::clamp(edit_nr_preset_idx, 0, 3)];
        cand.compat_nr_intensity = kNrPctVals[std::clamp(edit_nr_int_idx, 0, 10)];
        cand.compat_nr_structure = kNrPctVals[std::clamp(edit_nr_str_idx, 0, 10)];
        cand.compat_nr_tone = kNrPctVals[std::clamp(edit_nr_tone_idx, 0, 10)];
        cand.compat_nr_skin = kNrSkinVals[std::clamp(edit_nr_skin_idx, 0, 5)];
        cand.compat_exposure = kExpVals[std::clamp(edit_exp_idx, 0, 8)];

        cand.compat_texture_detail = kTexVals[std::clamp(edit_tex_idx, 0, 2)];
        cand.compat_aniso_16 = edit_aniso;
        cand.compat_full_reflections = edit_full_refl;
        cand.compat_draw_scale = kDrawVals[std::clamp(edit_draw_idx, 0, 11)];
        cand.compat_crowd_density = kDensVals[std::clamp(edit_crowd_idx, 0, 11)];
        cand.compat_traffic_density = kDensVals[std::clamp(edit_traffic_idx, 0, 11)];
        cand.compat_depth_of_field = kTriVals[std::clamp(edit_dof_idx, 0, 2)];
        cand.compat_vignette = kTriVals[std::clamp(edit_vig_idx, 0, 2)];
        cand.compat_aim_vignette = kTriVals[std::clamp(edit_aim_vig_idx, 0, 2)];
        cand.compat_dark_edges = kTriVals[std::clamp(edit_dark_edges_idx, 0, 2)];
        cand.compat_heat_haze = kTriVals[std::clamp(edit_haze_idx, 0, 2)];
        cand.compat_yellow_filter = kYelVals[std::clamp(edit_yel_idx, 0, 5)];
        cand.compat_rain_fix = kTriVals[std::clamp(edit_rain_idx, 0, 2)];
        cand.compat_weather_fix = kTriVals[std::clamp(edit_weather_idx, 0, 2)];
        cand.compat_shadow_fix = edit_shadow_fix;
        cand.compat_amd_foliage_fix = edit_amd_foliage;
        cand.compat_steady_light = edit_steady_light;
        cand.compat_first_person = edit_fp;
        cand.compat_first_person_fov = std::clamp(edit_fp_fov, 0, 120);
        cand.compat_scaling_mode = kScaleModeVals[std::clamp(edit_scale_mode_idx, 0, 7)];
        cand.compat_taa = kTaaVals[std::clamp(edit_taa_idx, 0, 3)];
        cand.compat_allow_taa_off = kTriVals[std::clamp(edit_allow_taa_off_idx, 0, 2)];
        cand.compat_motion_blur = kTriVals[std::clamp(edit_mb_idx, 0, 2)];
        cand.compat_motion_blur_limit = kMbLimVals[std::clamp(edit_mb_lim_idx, 0, 6)];
        cand.compat_motion_blur_scale = kMbScVals[std::clamp(edit_mb_sc_idx, 0, 6)];
        cand.compat_sync_interval = std::clamp(edit_sync_int, 0, 4);
        cand.compat_tree_tessellation = kTriVals[std::clamp(edit_tree_tess_idx, 0, 2)];

        cand.compat_async_compute = kTriVals[std::clamp(edit_async_idx, 0, 2)];
        cand.compat_large_pages = edit_large_pages;
        cand.compat_gpu_upload = kGpuUploadVals[std::clamp(edit_gpu_upload_idx, 0, 1)];
        cand.compat_subrender_workers = std::clamp(edit_subrender, 0, 8);
        cand.compat_lazy_pipelines = kTriVals[std::clamp(edit_lazy_pipe_idx, 0, 2)];
        cand.compat_prepare_mode = kPrepModeVals[std::clamp(edit_prep_mode_idx, 0, 2)];
        cand.compat_dred = kDredVals[std::clamp(edit_dred_idx, 0, 2)];
        cand.compat_mip_bias = edit_mip_bias;
        cand.compat_no_mods = edit_no_mods;
        cand.compat_cache_max_gb = std::clamp(edit_cache_gb, 0, 200);
        cand.compat_stream_budget_mb = std::clamp(edit_stream_mb, 0, 65536);
        cand.compat_card_budget_mb = std::clamp(edit_card_mb, 0, 65536);
        cand.compat_kept_mips_mb = std::clamp(edit_kept_mips, 0, 16384);
        cand.compat_dstorage_cache_gb = std::clamp(edit_dstorage_gb, 0, 200);
        cand.compat_audio_headphones = kHpVals[std::clamp(edit_hp_idx, 0, 2)];
        cand.compat_audio_buffer_ms = std::clamp(edit_audio_buf, 0, 200);
        cand.compat_audio_mmcss = kTriVals[std::clamp(edit_audio_mmcss_idx, 0, 2)];
        cand.compat_mnk = kTriVals[std::clamp(edit_mnk_idx, 0, 2)];
        cand.compat_bindings_path = edit_bindings_path;
        cand.compat_ds_haptics = kTriVals[std::clamp(edit_haptics_idx, 0, 2)];
        cand.compat_ds_triggers = kTriVals[std::clamp(edit_triggers_idx, 0, 2)];
        cand.compat_ds_trigger_strength = kTrigStrVals[std::clamp(edit_ds_trig_str_idx, 0, 4)];
        cand.compat_ds_trigger_rumble = kTriVals[std::clamp(edit_ds_trig_rumb_idx, 0, 2)];
        cand.compat_ds_sdl = kTriVals[std::clamp(edit_ds_sdl_idx, 0, 2)];
        cand.compat_ds_touchpad = kTriVals[std::clamp(edit_touchpad_idx, 0, 2)];
        cand.compat_ds_speaker = kSpeakerVals[std::clamp(edit_ds_speaker_idx, 0, 3)];
        cand.compat_ds_bt_speaker = kTriVals[std::clamp(edit_ds_bt_spk_idx, 0, 2)];
        cand.compat_ds_police_radio = kTriVals[std::clamp(edit_ds_radio_idx, 0, 2)];
        cand.compat_ds_speaker_gain_db = std::clamp(edit_ds_gain, -12, 12);
        cand.compat_ds_lightbar = kLedVals[std::clamp(edit_ds_lightbar_idx, 0, 2)];
        cand.compat_ds_ps5_feel = kTriVals[std::clamp(edit_ds_feel_idx, 0, 2)];
        cand.compat_xbox_led = kLedVals[std::clamp(edit_xbox_led_idx, 0, 2)];
        cand.compat_achievements = kTriVals[std::clamp(edit_ach_idx, 0, 2)];
        cand.compat_achievement_toasts = kTriVals[std::clamp(edit_ach_toast_idx, 0, 2)];
        cand.compat_fsr_path = edit_fsr_path;
        cand.compat_xess_path = edit_xess_path;
        cand.compat_dlss_path = edit_dlss_path;
        cand.compat_mfg_unlocker = edit_mfg_unlocker;
        cand.compat_shader_replace = edit_shader_replace;
        cand.compat_custom_env = edit_custom_env;
        cand.compat_ui_scale = kUiScaleVals[std::clamp(edit_ui_scale_idx, 0, 5)];
        cand.compat_auto_minimize = edit_auto_min;
        cand.compat_remember_window = edit_rem_win;
        cand.show_playtime = edit_show_playtime;

        return cand;
    };

    auto apply_import_from_path = [&](const std::string& source_path) {
        if (source_path.empty()) return;
        lilith::LauncherConfig cand = cfg;
        const auto res = lilith::ImportFromLauncherDirectory(
            source_path, cand,
            cand.data_root.empty() ? portable_data_dir : std::filesystem::path(cand.data_root),
            import_options);
        if (res.ok) {
            std::vector<std::string> serr;
            if (!show_setup_screen && lilith::SaveConfigToFile(config_path, cand, val_opts, serr)) {
                cfg = std::move(cand);
            } else {
                cfg = std::move(cand);
            }
            sync_editors_from_cfg();
            import_status_text = res.message;
            import_status_col = kColOk;
            saves_status_text = res.message;
            saves_status_col = kColOk;
            log_buffer.Push(lilith::LogSignal::kPass, "import", res.message);
            show_toast(res.message, kColOk);
        } else {
            import_status_text = res.error;
            import_status_col = kColFail;
            saves_status_text = res.error;
            saves_status_col = kColFail;
            log_buffer.Push(lilith::LogSignal::kWarn, "import", res.error);
            show_toast("Import failed", kColWarn);
        }
    };

    auto start_update_check = [&]() {
        if (update_checking) return;
        update_checking = true;
        update_done = false;
        if (update_apply_thread.joinable()) update_apply_thread.join();
    if (update_rollback_thread.joinable()) update_rollback_thread.join();
    if (update_thread.joinable()) update_thread.join();
        const std::string channel = cfg.update_channel;
        update_thread = std::thread([&, channel]() {
            const lilith::ChannelRelease cr = lilith::CheckGitHubReleaseForChannel(
                "Blackwall-xs/blackwall-lilith", lilith::kVersionString,
                lilith::ParseUpdateChannelOrDefault(channel));
            lilith::UpdateCheckResult r;
            r.ok = cr.ok;
            r.update_available = cr.update_available;
            r.current_version = cr.current_version;
            r.latest_version = cr.latest_version;
            r.release_url = cr.release_url;
            r.error = cr.error;
            std::lock_guard<std::mutex> lock(update_mutex);
            update_res = r;
            update_manifest_asset_url = cr.manifest_asset_url;
            update_signature_asset_url = cr.signature_asset_url;
            update_done = true;
            update_checking = false;
        });
    };

    auto updates_backup_root = [&]() {
        return std::filesystem::path(cfg.data_root) / "updates" / "backups";
    };

    auto start_apply_update = [&]() {
        if (update_apply_running) return;
        lilith::ChannelRelease rel;
        {
            std::lock_guard<std::mutex> lock(update_mutex);
            if (!update_res.ok || !update_res.update_available) {
                show_toast("No update available", kColWarn);
                return;
            }
            rel.ok = true;
            rel.channel = lilith::ParseUpdateChannelOrDefault(cfg.update_channel);
            rel.current_version = lilith::kVersionString;
            rel.latest_version = update_res.latest_version;
            rel.release_url = update_res.release_url;
            rel.manifest_asset_url = update_manifest_asset_url;
            rel.signature_asset_url = update_signature_asset_url;
        }
        if (rel.manifest_asset_url.empty() || rel.signature_asset_url.empty()) {
            show_toast("Release has no signed update manifest", kColWarn);
            return;
        }
        update_apply_running = true;
        {
            std::lock_guard<std::mutex> lock(update_op_mutex);
            update_apply_done = false;
        }
        if (update_apply_thread.joinable()) update_apply_thread.join();
        const std::filesystem::path stage_root = std::filesystem::path(cfg.data_root) / "updates" / "stage";
        const std::filesystem::path install_dir = launcher_dir;
        const std::filesystem::path backup_root = updates_backup_root();
        const std::array<std::uint8_t, 32> key = lilith::LauncherUpdatePublicKey();
        update_apply_thread = std::thread([&, rel, stage_root, install_dir, backup_root, key]() {
            lilith::UpdateApplyResult res;
            lilith::UpdateManifest manifest;
            std::filesystem::path stage_dir;
            std::string err;
            if (!lilith::DownloadAndStageRelease(rel, key, stage_root, manifest, stage_dir, err)) {
                res.error = err;
            } else {
                res.signature_verified = true;
                lilith::ApplyUpdateFromStage(manifest, lilith::kVersionString, stage_dir, install_dir,
                                             backup_root, 8, 250, res);
            }
            std::lock_guard<std::mutex> lock(update_op_mutex);
            update_apply_res = res;
            update_apply_done = true;
            update_apply_running = false;
        });
    };

    auto start_rollback_update = [&]() {
        if (update_rollback_running) return;
        const std::filesystem::path backup = lilith::LatestUpdateBackup(updates_backup_root());
        if (backup.empty()) {
            show_toast("No previous version backup found", kColWarn);
            return;
        }
        update_rollback_running = true;
        {
            std::lock_guard<std::mutex> lock(update_op_mutex);
            update_rollback_done = false;
        }
        if (update_rollback_thread.joinable()) update_rollback_thread.join();
        const std::filesystem::path install_dir = launcher_dir;
        update_rollback_thread = std::thread([&, backup, install_dir]() {
            std::string err;
            const bool ok = lilith::RollbackUpdate(backup, install_dir, 8, 250, err);
            std::lock_guard<std::mutex> lock(update_op_mutex);
            update_rollback_error = ok ? "" : err;
            update_rollback_done = true;
            update_rollback_running = false;
        });
    };

    auto trigger_play = [&](bool play_online = false) {
        inline_error_banner.clear();
        std::vector<std::string> errs;
        lilith::ConfigValidationOptions play_opts = val_opts;
        play_opts.require_runner_path = true;
        play_opts.require_package_dir = true;
        if (!lilith::ValidateConfigForSave(cfg, play_opts, errs)) {
            inline_error_banner = errs.empty() ? "Configuration validation failed." : errs.front();
            for (const auto& e : errs) log_buffer.Push(lilith::LogSignal::kFail, "play", e);
            progress_label = "Check configuration";
            active_tab = TopTab::kPlay;
            return;
        }
        const std::filesystem::path logs_dir = std::filesystem::path(cfg.data_root) / "logs";
        crash_banner = {};
        retry_logs_banner.clear();
        {
            std::lock_guard<std::mutex> lock(win_events_mutex);
            last_win_events.clear();
        }
        safe_retry_state.BeginPlaySession(cfg.safe_mode, cfg.auto_safe_mode_retry, unclean_prev_banner);
        unclean_prev_banner = false;
        std::string marker_err;
        lilith::WriteUncleanEndMarker(logs_dir, lilith::CurrentUtcTimestampCompact(), cfg.safe_mode, marker_err);
        if (cfg.engine == "compatibility" && !cfg.data_root.empty()) {
            std::string ini_err;
            const auto cdata = lilith::EngineProfileDir(cfg.data_root, "compatibility") / "data";
            if (!lilith::SyncCompatSettingsIni(cdata, cfg, ini_err, cfg.package_dir)) {
                log_buffer.Push(lilith::LogSignal::kWarn, "settings.ini", ini_err);
            }
        }
        lilith::EnvBuildResult env_res =
            lilith::BuildChildEnvironment(cfg, lilith::CaptureProcessEnvironment(), logs_dir);
        if (play_online) {
            lilith::ApplyOnlinePlayEnv(env_res, lilith::HasFasterMpJoinFile());
        }
        const lilith::StageCommand cmd =
            lilith::BuildStageCommand(lilith::LaunchStage::kPlay, cfg, {}, false, logs_dir);
        std::string spawn_err;
        if (child_runner.Start(cmd, env_res, logs_dir, log_buffer, false, spawn_err)) {
            active_run_is_play = true;
            play_started_ticks_ms = SDL_GetTicks();
            progress_fraction = 0.25f;
            progress_label = play_online ? "Running (Online)..."
                                         : (cfg.safe_mode ? "Running (Safe Mode)..." : "Running...");
            if (cfg.compat_auto_minimize) {
                SDL_MinimizeWindow(window);
            }
        } else {
            lilith::ClearUncleanEndMarker(logs_dir);
            inline_error_banner = spawn_err;
            progress_label = "Failed to start";
            active_tab = TopTab::kSystem;
            sys_sub = SystemSubTab::kConsole;
            log_buffer.Push(lilith::LogSignal::kFail, "play", spawn_err);
        }
    };

    bool running = true;
    float clear_rgba[4] = {};
    lilith::RgbaToFloat4(kColBg, clear_rgba);

    // Apply the maximized window bounds once layout/DPI setup is complete so
    // the launcher always opens maximized.
    MaximizeLilithWindow(window);

    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                       event.window.windowID == SDL_GetWindowID(window)) {
                if (!child_runner.IsRunning()) {
                    running = false;
                } else {
                    log_buffer.Push(lilith::LogSignal::kWarn, "lilith",
                                    "Stop the active run before closing the launcher.");
                    active_tab = TopTab::kSystem;
                    sys_sub = SystemSubTab::kConsole;
                }
            } else if ((event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED ||
                        event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) &&
                       event.window.windowID == SDL_GetWindowID(window)) {
                const float next_d = lilith::ClampDpiScale(SDL_GetWindowDisplayScale(window));
                const float next_p = lilith::ClampDpiScale(SDL_GetWindowPixelDensity(window));
                const float next_base = lilith::ClampDpiScale(next_d / next_p);
                const float next_l = std::clamp(next_base * ui_scale_mul, 0.75f, 2.5f);
                if (std::fabs(next_l - layout_scale) > 0.01f || std::fabs(next_p - pixel_density) > 0.01f) {
                    const float ratio = next_l / layout_scale;
                    base_layout_scale = next_base;
                    layout_scale = next_l;
                    display_scale = next_d;
                    pixel_density = next_p;
                    int cw = 0, ch = 0;
                    SDL_GetWindowSize(window, &cw, &ch);
                    SDL_SetWindowMinimumSize(
                        window,
                        static_cast<int>(std::lround(static_cast<float>(kMinBaseWidth) * layout_scale)),
                        static_cast<int>(std::lround(static_cast<float>(kMinBaseHeight) * layout_scale)));
                    if (cw > 0 && ch > 0 && !g_lilith_maximized) {
                        SDL_SetWindowSize(
                            window,
                            static_cast<int>(std::lround(static_cast<float>(cw) * ratio)),
                            static_cast<int>(std::lround(static_cast<float>(ch) * ratio)));
                    } else if (g_lilith_maximized) {
                        MaximizeLilithWindow(window);
                    }
                    ApplyBlackwallStyle(ImGui::GetStyle(), layout_scale);
                    fonts = RebuildFonts(io, renderer, layout_scale, pixel_density, true);
                }
            }
        }

        // Poll import folder dialog (other launcher profiles & settings).
        {
            std::lock_guard<std::mutex> lock(import_dialog.mutex);
            if (import_dialog.has_result) {
                import_dialog.has_result = false;
                if (!import_dialog.error.empty()) {
                    import_status_text = import_dialog.error;
                    import_status_col = kColFail;
                    log_buffer.Push(lilith::LogSignal::kWarn, "import", import_dialog.error);
                } else if (!import_dialog.selected_path.empty()) {
                    pending_import_path = import_dialog.selected_path;
                    import_options = {};
                    show_import_options = true;
                }
            }
        }

        // Poll profile folder dialog (First-Time Setup / Settings > Paths).
        {
            std::lock_guard<std::mutex> lock(profile_dialog.mutex);
            if (profile_dialog.has_result) {
                profile_dialog.has_result = false;
                if (!profile_dialog.error.empty()) {
                    setup_error = profile_dialog.error;
                    log_buffer.Push(lilith::LogSignal::kWarn, "browse", profile_dialog.error);
                } else if (!profile_dialog.selected_path.empty()) {
                    std::snprintf(setup_custom_dir, sizeof(setup_custom_dir), "%s",
                                  profile_dialog.selected_path.c_str());
                    setup_choice = 1;
                    setup_error.clear();
                }
            }
        }

        // Poll mods folder dialog.
        {
            std::lock_guard<std::mutex> lock(mods_dialog.mutex);
            if (mods_dialog.has_result) {
                mods_dialog.has_result = false;
                if (!mods_dialog.error.empty()) {
                    log_buffer.Push(lilith::LogSignal::kWarn, "mods", mods_dialog.error);
                } else if (!mods_dialog.selected_path.empty()) {
                    std::snprintf(edit_mods_dir, sizeof(edit_mods_dir), "%s", mods_dialog.selected_path.c_str());
                    lilith::LauncherConfig cand = cfg;
                    cand.compat_mods_dir = mods_dialog.selected_path;
                    save_candidate(std::move(cand), "Mods folder updated");
                }
            }
        }

        // Poll runtime folder dialogs (FSR, XeSS, DLSS, Shader Replace).
        auto poll_path_dialog = [&](FolderDialogState& dlg, char* buf, std::size_t bsz, int which, const char* msg) {
            std::lock_guard<std::mutex> lock(dlg.mutex);
            if (dlg.has_result) {
                dlg.has_result = false;
                if (!dlg.error.empty()) {
                    log_buffer.Push(lilith::LogSignal::kWarn, "paths", dlg.error);
                } else if (!dlg.selected_path.empty()) {
                    std::snprintf(buf, bsz, "%s", dlg.selected_path.c_str());
                    lilith::LauncherConfig cand = cfg;
                    if (which == 0) cand.compat_fsr_path = dlg.selected_path;
                    else if (which == 1) cand.compat_xess_path = dlg.selected_path;
                    else if (which == 2) cand.compat_dlss_path = dlg.selected_path;
                    else if (which == 3) cand.compat_shader_replace = dlg.selected_path;
                    save_candidate(std::move(cand), msg);
                }
            }
        };
        poll_path_dialog(fsr_dialog, edit_fsr_path, sizeof(edit_fsr_path), 0, "FSR folder updated");
        poll_path_dialog(xess_dialog, edit_xess_path, sizeof(edit_xess_path), 1, "XeSS folder updated");
        poll_path_dialog(dlss_dialog, edit_dlss_path, sizeof(edit_dlss_path), 2, "DLSS folder updated");
        poll_path_dialog(shader_replace_dialog, edit_shader_replace, sizeof(edit_shader_replace), 3, "Shader replacements folder updated");

        // Poll benchmark export save dialogs.
        auto poll_export_dialog = [&](FolderDialogState& dlg, const char* src_name) {
            std::lock_guard<std::mutex> lock(dlg.mutex);
            if (!dlg.has_result) return;
            dlg.has_result = false;
            if (!dlg.error.empty()) {
                bench_error = "Export failed: " + dlg.error;
                return;
            }
            if (dlg.selected_path.empty() || bench_out_dir.empty()) return;
            std::error_code cec;
            std::filesystem::copy_file(std::filesystem::path(bench_out_dir) / src_name,
                                       std::filesystem::path(dlg.selected_path),
                                       std::filesystem::copy_options::overwrite_existing, cec);
            if (cec) {
                bench_error = "Export failed: " + cec.message();
            } else {
                log_buffer.Push(lilith::LogSignal::kPass, "benchmark", "Exported " + std::string(src_name) + " to " + dlg.selected_path);
                show_toast("Benchmark exported", kColOk);
            }
        };
        poll_export_dialog(bench_export_json_dialog, "benchmark.json");
        poll_export_dialog(bench_export_csv_dialog, "benchmark.csv");

        // Poll async GitHub update check.
        {
            std::lock_guard<std::mutex> lock(update_mutex);
            if (update_done) {
                update_done = false;
                if (!update_res.ok) {
                    show_toast("Could not check updates", kColWarn);
                } else if (update_res.update_available) {
                    show_toast(std::string("Update available: ") + update_res.latest_version, kColInfo);
                    log_buffer.Push(lilith::LogSignal::kInfo, "update",
                                    "New release available: " + update_res.latest_version + " (" + update_res.release_url + ")");
                } else {
                    show_toast("Up to date", kColOk);
                }
            }
        }

        // Poll asynchronous update apply/rollback completion.
        {
            std::lock_guard<std::mutex> lock(update_op_mutex);
            if (update_apply_done) {
                update_apply_done = false;
                if (update_apply_res.ok) {
                    log_buffer.Push(lilith::LogSignal::kPass, "update",
                                    "Update installed; previous version backed up at " + update_apply_res.backup_dir.string());
                    show_toast("Update installed; restart the launcher", kColOk);
                } else {
                    std::string msg = "Update failed: " + update_apply_res.error;
                    if (!update_apply_res.lock_reason.empty()) msg += " [" + update_apply_res.lock_reason + "]";
                    if (update_apply_res.rolled_back) msg += " (rolled back)";
                    log_buffer.Push(lilith::LogSignal::kFail, "update", msg);
                    show_toast("Update failed", kColFail);
                }
            }
            if (update_rollback_done) {
                update_rollback_done = false;
                if (update_rollback_error.empty()) {
                    log_buffer.Push(lilith::LogSignal::kPass, "update", "Previous launcher version restored");
                    show_toast("Previous version restored", kColOk);
                } else {
                    log_buffer.Push(lilith::LogSignal::kFail, "update", "Rollback failed: " + update_rollback_error);
                    show_toast("Rollback failed", kColFail);
                }
            }
        }

        // Poll folder dialog.
        {
            std::lock_guard<std::mutex> lock(folder_dialog.mutex);
            if (folder_dialog.has_result) {
                folder_dialog.has_result = false;
                if (!folder_dialog.error.empty()) {
                    inline_error_banner = folder_dialog.error;
                    log_buffer.Push(lilith::LogSignal::kWarn, "browse", folder_dialog.error);
                } else if (!folder_dialog.selected_path.empty()) {
                    std::string pkg_err;
                    if (lilith::ValidatePackageDirectory(folder_dialog.selected_path, pkg_err)) {
                        lilith::LauncherConfig cand = cfg;
                        cand.package_dir = folder_dialog.selected_path;
                        save_candidate(std::move(cand), "Game folder updated");
                    } else {
                        inline_error_banner = pkg_err;
                        log_buffer.Push(lilith::LogSignal::kFail, "browse", pkg_err);
                    }
                }
            }
        }

        // Poll child process completion.
        if (!child_runner.IsRunning()) {
            lilith::RunResult rr;
            if (child_runner.PollResult(rr) && rr.finished &&
                (progress_label == "Running..." || progress_label == "Running (Safe Mode)..." ||
                 progress_label == "Preparing shaders..." || progress_label == "Running benchmark...")) {
                const std::filesystem::path logs_dir = std::filesystem::path(cfg.data_root) / "logs";
                if (active_run_is_play) {
                    lilith::ClearUncleanEndMarker(logs_dir);
                    bool retry = false;
                    safe_retry_state.OnPlayExited(rr, retry);
                    if (retry) {
                        log_buffer.Push(lilith::LogSignal::kWarn, "safe-mode",
                                        "Exited non-zero; retrying once with Safe Mode...");
                        lilith::LauncherConfig rcfg = cfg;
                        rcfg.safe_mode = true;
                        std::string me;
                        lilith::WriteUncleanEndMarker(logs_dir, lilith::CurrentUtcTimestampCompact(), true, me);
                        const lilith::EnvBuildResult renv =
                            lilith::BuildChildEnvironment(rcfg, lilith::CaptureProcessEnvironment(), logs_dir);
                        const lilith::StageCommand rcmd =
                            lilith::BuildStageCommand(lilith::LaunchStage::kPlay, rcfg, {}, false, logs_dir);
                        std::string se;
                        if (child_runner.Start(rcmd, renv, logs_dir, log_buffer, false, se)) {
                            progress_fraction = 0.25f;
                            progress_label = "Running (Safe Mode)...";
                        } else {
                            active_run_is_play = false;
                            progress_fraction = 1.0f;
                            progress_label = "Retry failed";
                            inline_error_banner = se;
                            log_buffer.Push(lilith::LogSignal::kFail, "safe-mode", se);
                        }
                    } else {
                        active_run_is_play = false;
                        if (play_started_ticks_ms > 0) {
                            const Uint64 elapsed_s = (SDL_GetTicks() - play_started_ticks_ms) / 1000ULL;
                            play_started_ticks_ms = 0;
                            if (elapsed_s > 0) {
                                lilith::AddPlaytimeSeconds(cfg.data_root, elapsed_s);
                                total_playtime_s = lilith::ReadPlaytimeSeconds(cfg.data_root);
                            }
                        }
                        if (cfg.compat_auto_minimize) {
                            RestoreLilithWindow(window);
                        }
                        if (cfg.engine == "compatibility" && !cfg.data_root.empty()) {
                            const auto cdata = lilith::EngineProfileDir(cfg.data_root, "compatibility") / "data";
                            if (lilith::PullCompatSettingsIni(cdata, cfg, cfg.package_dir)) {
                                std::vector<std::string> se;
                                lilith::SaveConfigToFile(config_path, cfg, val_opts, se);
                                sync_editors_from_cfg();
                            }
                        }
                        lilith::CrashEvidenceRecord ev;
                        lilith::BootReportSummary br;
                        lilith::CollectLatestCrashEvidence(logs_dir, ev, br);
                        lilith::CrashClassificationInput cin;
                        cin.record_present = ev.present;
                        cin.record_phase = ev.phase;
                        cin.record_address_class = ev.address_class;
                        cin.record_exception_code = ev.exc_code;
                        cin.boot_exit_class = br.exit_class;
                        cin.fault_class = br.fault_class;
                        cin.fault_code = br.fault_code;
                        cin.exit_code = rr.exit_code >= 0 ? static_cast<std::uint64_t>(rr.exit_code) : 0ULL;
                        cin.memory_class = br.memory_class;
                        cin.device_lost = br.device_lost;
                        cin.device_lost_reason = br.device_lost_reason;
                        cin.unclean_previous_end = safe_retry_state.UncleanPreviousEnd();
                        const lilith::CrashClassificationResult cls = lilith::ClassifyCrashEvidence(cin);
                        if (lilith::ApplyDredPolicy(cfg, cls, rr.outcome)) {
                            std::vector<std::string> se;
                            lilith::SaveConfigToFile(config_path, cfg, val_opts, se);
                        }
                        if (rr.outcome == lilith::RunOutcome::kClean) {
                            progress_fraction = 1.0f;
                            progress_label = "Ready to play";
                            crash_banner = {};
                            retry_logs_banner.clear();
                            inline_error_banner.clear();
                        } else if (rr.outcome == lilith::RunOutcome::kStoppedByUser) {
                            progress_fraction = 0.0f;
                            progress_label = "Stopped";
                        } else {
                            progress_fraction = 1.0f;
                            progress_label = "Last run exited (" + std::to_string(rr.exit_code) + ")";
                            crash_banner = cls;
                            retry_logs_banner = safe_retry_state.FormatFailureSummary();
                            log_buffer.Push(lilith::LogSignal::kFail, "crash", retry_logs_banner);
                            if (win_events_thread.joinable()) win_events_thread.join();
                            win_events_thread = std::thread([&]() {
                                auto evs = lilith::QueryRecentDisplayEventsBounded(1500);
                                std::lock_guard<std::mutex> lock(win_events_mutex);
                                last_win_events = std::move(evs);
                            });
                        }
                    }
                } else if (progress_label == "Running benchmark...") {
                    play_after_warmup = false;
                    if (rr.outcome == lilith::RunOutcome::kClean) {
                        progress_fraction = 1.0f;
                        bench_error.clear();
                        if (lilith::LoadBenchmarkReport(std::filesystem::path(bench_out_dir) / "benchmark.json", bench_report)) {
                            progress_label = "Benchmark complete";
                            std::string save_err;
                            std::filesystem::path saved;
                            if (lilith::SaveBenchmarkHistory(cfg.data_root, bench_out_dir,
                                                             lilith::CurrentUtcTimestampCompact(), saved, save_err)) {
                                bench_saved_dir = saved.string();
                            } else {
                                bench_saved_dir.clear();
                                log_buffer.Push(lilith::LogSignal::kWarn, "benchmark", save_err);
                            }
                            bench_history_loaded = false;
                            bench_selected_run = 0;
                            bench_compare_a = 0;
                            bench_compare_b = bench_report.runs.size() > 1 ? 1 : 0;
                            bench_frame_ms.clear();
                            if (!bench_report.runs.empty()) {
                                bench_frame_ms = lilith::ParseBenchFrameIntervalsMs(
                                    std::filesystem::path(bench_out_dir) / (bench_report.runs[0].FileStem() + ".bench"));
                            }
                            show_toast("Benchmark complete", kColOk);
                        } else {
                            bench_error = bench_report.error.empty() ? std::string("Benchmark report could not be read.") : bench_report.error;
                            progress_label = "Benchmark failed";
                            log_buffer.Push(lilith::LogSignal::kFail, "benchmark", bench_error);
                        }
                    } else if (rr.outcome == lilith::RunOutcome::kStoppedByUser) {
                        progress_fraction = 0.0f;
                        progress_label = "Benchmark cancelled";
                    } else {
                        progress_fraction = 0.0f;
                        bench_error = "Benchmark exited with code " + std::to_string(rr.exit_code);
                        progress_label = "Benchmark failed";
                        log_buffer.Push(lilith::LogSignal::kFail, "benchmark", bench_error);
                    }
                } else {
                    if (rr.outcome == lilith::RunOutcome::kClean) {
                        progress_fraction = 1.0f;
                        progress_label = "Shaders prepared";
                        show_toast("Shader warm-up complete", kColOk);
                        if (play_after_warmup) {
                            play_after_warmup = false;
                            trigger_play();
                        }
                    } else if (rr.outcome == lilith::RunOutcome::kStoppedByUser) {
                        play_after_warmup = false;
                        progress_fraction = 0.0f;
                        progress_label = "Stopped";
                    } else {
                        play_after_warmup = false;
                        progress_fraction = 1.0f;
                        progress_label = "Warm-up exited (" + std::to_string(rr.exit_code) + ")";
                        active_tab = TopTab::kSystem;
                        sys_sub = SystemSubTab::kConsole;
                    }
                }
            }
        } else {
            progress_fraction = 0.45f + 0.40f * (0.5f + 0.5f * std::sin(static_cast<float>(SDL_GetTicks()) * 0.0032f));
        }

        const bool is_running = child_runner.IsRunning();
        const bool is_compat = (cfg.engine == "compatibility");
        // Mod update check at launcher startup (once per session).
        if (!market_startup_checked && !is_running) {
            market_startup_checked = true;
            if (is_compat && cfg.mod_update_check_startup && !cfg.offline_mode && !cfg.data_root.empty()) {
                market_check_updates(true);
            }
        }
        {
            // Open a mod page in the browser when a worker asks for it.
            std::string pending_url;
            {
                std::lock_guard<std::mutex> lk(market_mutex);
                pending_url.swap(market_pending_open_url);
            }
            if (!pending_url.empty()) SDL_OpenURL(pending_url.c_str());
        }
        const bool runner_ok = FileExistsSafe(cfg.runner_path);
        const std::filesystem::path profile_dir = lilith::EngineProfileDir(cfg.data_root, cfg.engine);
        std::string pkg_err_live;
        const bool pkg_ok = !cfg.package_dir.empty() && lilith::ValidatePackageDirectory(cfg.package_dir, pkg_err_live);
        const float time_s = static_cast<float>(SDL_GetTicks()) * 0.001f;

        std::string gpu_label = is_compat ? lilith::i18n::Tr("Compatibility Runtime") : lilith::i18n::Tr("Detecting GPU...");
        std::string gpu_vram = "";
        bool doc_pass = false;
        bool doc_ready = false;
        bool doc_queried = false;
        {
            std::lock_guard<std::mutex> lock(doctor_state.mutex);
            doc_queried = doctor_state.queried;
            if (doctor_state.ready) {
                doc_ready = true;
                if (doctor_state.report.valid) {
                    doc_pass = doctor_state.report.overall_pass;
                    gpu_label = doctor_state.report.adapter_description.empty()
                                    ? "Direct3D 12 GPU"
                                    : doctor_state.report.adapter_description;
                    const double gib = static_cast<double>(doctor_state.report.dedicated_vram_bytes) / (1024.0 * 1024.0 * 1024.0);
                    char vb[48];
                    std::snprintf(vb, sizeof(vb), "%.0f GiB VRAM", gib);
                    gpu_vram = vb;
                } else {
                    doc_pass = doctor_state.error.empty();
                }
            }
        }

        const bool ready_to_play = runner_ok && pkg_ok;
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("LilithCanvas", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        ImDrawList* bg = ImGui::GetWindowDrawList();
        const ImVec2 w0 = vp->WorkPos;
        const ImVec2 w1(vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y);
        const float W = w1.x - w0.x;
        const float H = w1.y - w0.y;
        const float s = layout_scale;

        const bool show_chrome = !show_setup_screen;
        DrawAmbientBackdrop(bg, w0, w1, s, active_tab == TopTab::kPlay, time_s, logo_tex);

        // -----------------------------------------------------------------
        // TOP FLOATING HEADER BAR (brand | capsule nav | engine pill | window controls)
        // -----------------------------------------------------------------
        const bool is_maximized = IsLilithMaximized(window);
        const float top_h = 76.0f * s;
        const float edge_x = 32.0f * s;
        const float brand_sz = 38.0f * s;
        DrawSmallBrandMark(bg, ImVec2(w0.x + edge_x, w0.y + 19.0f * s), brand_sz, icon_tex);
        ImGui::PushFont(fonts.title);
        const ImVec2 bw_sz = ImGui::CalcTextSize("Blackwall");
        bg->AddText(ImVec2(w0.x + edge_x + brand_sz + 12.0f * s, w0.y + 26.0f * s), Col(kColWhite), "Blackwall");
        ImGui::PopFont();
        ImGui::PushFont(fonts.small);
        bg->AddText(ImVec2(w0.x + edge_x + brand_sz + 12.0f * s + bw_sz.x + 12.0f * s, w0.y + 32.0f * s), Col(kColTextMuted), lilith::kVersionString);
        ImGui::PopFont();

        auto Tr = [](const char* s_key) -> const char* { return lilith::i18n::Tr(s_key); };
        // Poll mod install file picker.
        {
            std::lock_guard<std::mutex> lock(mod_install_dialog.mutex);
            if (mod_install_dialog.has_result) {
                mod_install_dialog.has_result = false;
                if (!mod_install_dialog.error.empty()) {
                    log_buffer.Push(lilith::LogSignal::kWarn, "mods", mod_install_dialog.error);
                    mods_status_text = mod_install_dialog.error;
                    mods_status_col = kColFail;
                } else if (!mod_install_dialog.selected_path.empty()) {
                    const std::filesystem::path mods_dir_now =
                        (cfg.engine == "compatibility" && !cfg.compat_mods_dir.empty())
                            ? std::filesystem::path(cfg.compat_mods_dir)
                            : (profile_dir / "mods");
                    const lilith::ModInstallOutcome inst =
                        lilith::InstallModFile(mod_install_dialog.selected_path, mods_dir_now);
                    if (inst.ok) {
                        std::string msg = std::string(Tr("Installed")) + ": ";
                        for (std::size_t i = 0; i < inst.installed.size(); ++i) {
                            if (i > 0) msg += ", ";
                            msg += inst.installed[i];
                        }
                        if (!inst.skipped.empty()) msg += " (" + std::to_string(inst.skipped.size()) + " " + Tr("skipped") + ")";
                        mods_status_text = msg;
                        mods_status_col = kColOk;
                        log_buffer.Push(lilith::LogSignal::kPass, "mods", msg);
                        show_toast(Tr("Mod installed"), kColOk);
                    } else {
                        mods_status_text = inst.error;
                        mods_status_col = kColFail;
                        log_buffer.Push(lilith::LogSignal::kFail, "mods", inst.error);
                        show_toast(Tr("Mod install failed"), kColFail);
                    }
                }
            }
        }

        auto tr_preset_label = [&](const std::string& p) -> const char* {
            if (p == "max-fps") return Tr("Max FPS");
            if (p == "performance") return Tr("Performance");
            if (p == "balanced") return Tr("Balanced");
            if (p == "quality") return Tr("Quality");
            if (p == "max-quality") return Tr("Max Quality");
            if (p == "portwatch") return Tr("PortWatch Test");
            if (p == "custom") return Tr("Custom");
            return Tr("Default");
        };
        auto tr_upscaler_label = [&](const std::string& u) -> std::string {
            if (u == "off") return Tr("Game Default");
            if (u == "dlss") return "DLSS";
            if (u == "fsr") return "FSR";
            if (u == "xess") return "XeSS";
            return u;
        };
        auto tr_upscaler_mode_label = [&](const std::string& m) -> std::string {
            if (m == "auto") return Tr("Auto");
            if (m == "native") return Tr("Native (DLAA)");
            if (m == "ultra quality") return Tr("Ultra Quality");
            if (m == "quality") return Tr("Quality");
            if (m == "balanced") return Tr("Balanced");
            if (m == "performance") return Tr("Performance");
            if (m == "ultra performance") return Tr("Ultra Performance");
            return m;
        };
        auto tr_renderer_label = [&](const std::string& r) -> const char* {
            if (r == "translated") return Tr("Translated");
            if (r == "native") return Tr("Native");
            return Tr("Auto");
        };
        auto tr_profile_label = [&](const std::string& p) -> const char* {
            if (p == "default" || p == "Default") return Tr("Default");
            return p.c_str();
        };
        auto tr_status = [&](const std::string& st) -> const char* {
            return Tr(st.c_str());
        };
        auto draw_play_quick_menu = [&](const char* popup_id) {
            ImGui::PushStyleColor(ImGuiCol_PopupBg, Rgba(0x14141EFFU, 0.98f));
            ImGui::PushStyleColor(ImGuiCol_Border, Rgba(kColWhite, 0.16f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * s, 10.0f * s));
            ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 14.0f * s);
            if (ImGui::BeginPopup(popup_id)) {
                ImGui::PushFont(fonts.body);
                if (ImGui::MenuItem(Tr("Play now (may stutter)"))) {
                    play_after_warmup = false;
                    trigger_play();
                }
                if (ImGui::MenuItem(Tr("Prepare & play"))) {
                    play_after_warmup = true;
                    StartWarmup(cfg, child_runner, log_buffer, active_run_is_play,
                                progress_fraction, progress_label, inline_error_banner, active_tab, sys_sub);
                }
                if (ImGui::MenuItem(Tr("Prepare shaders only"))) {
                    play_after_warmup = false;
                    StartWarmup(cfg, child_runner, log_buffer, active_run_is_play,
                                progress_fraction, progress_label, inline_error_banner, active_tab, sys_sub);
                }
                ImGui::Separator();
                if (ImGui::MenuItem(Tr("Launch options"))) {
                    active_tab = TopTab::kSettings;
                }
                if (ImGui::MenuItem(Tr("Mods"))) {
                    active_tab = TopTab::kMods;
                }
                if (ImGui::MenuItem(Tr("Choose game folder"))) {
                    SDL_ShowOpenFolderDialog(OnFolderDialogResult, &folder_dialog, window,
                                             cfg.package_dir.empty() ? nullptr : cfg.package_dir.c_str(), false);
                }
                ImGui::PopFont();
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
        };

        // Centered capsule navigation bar (hidden during first-time setup and engine picker).
        const char* nav_labels[] = {Tr("Play"), Tr("Settings"), Tr("Saves"), Tr("Mods"), Tr("Multiplayer"), Tr("Shaders"), Tr("Benchmark"), Tr("System")};
        const TopTab nav_tabs[] = {TopTab::kPlay, TopTab::kSettings, TopTab::kSaves, TopTab::kMods, TopTab::kMultiplayer, TopTab::kTools, TopTab::kBenchmark, TopTab::kSystem};
        const float pill_h = 46.0f * s;
        float max_nav_w = 92.0f * s;
        ImGui::PushFont(fonts.body_bold);
        for (int i = 0; i < 8; ++i) {
            max_nav_w = (std::max)(max_nav_w, ImGui::CalcTextSize(nav_labels[i]).x + 28.0f * s);
        }
        ImGui::PopFont();
        const float pill_w = std::clamp(max_nav_w * 8.0f + 8.0f * s, 860.0f * s, (std::min)(1180.0f * s, W - 380.0f * s));
        const float pill_x = w0.x + (W - pill_w) * 0.5f;
        const float pill_y = w0.y + 15.0f * s;
        if (show_chrome) {
            int cur_nav = -1;
            for (int i = 0; i < 8; ++i) {
                if (nav_tabs[i] == active_tab) { cur_nav = i; break; }
            }
            ImGui::SetCursorScreenPos(ImVec2(pill_x, pill_y));
            const int picked_tab = DrawSegmentedControl("top_nav", nav_labels, 8, cur_nav,
                                                        pill_w, pill_h, s, fonts.body_bold);
            if (picked_tab >= 0 && picked_tab < 8 && picked_tab != cur_nav) {
                active_tab = nav_tabs[picked_tab];
            }
        }

        // Right-side floating window controls (minimize, maximize/restore, close).
        const float wb_w = 42.0f * s;
        const float wb_h = 32.0f * s;
        const float wb_y = w0.y + 10.0f * s;
        const float wb_x0 = w1.x - 12.0f * s - wb_w * 3.0f;
        if (DrawWindowControlButton("wb_min", 0, is_maximized, ImVec2(wb_x0, wb_y), ImVec2(wb_w, wb_h), s)) {
            SDL_MinimizeWindow(window);
        }
        if (DrawWindowControlButton("wb_max", 1, is_maximized, ImVec2(wb_x0 + wb_w, wb_y), ImVec2(wb_w, wb_h), s)) {
            if (is_maximized) RestoreLilithWindow(window);
            else MaximizeLilithWindow(window);
        }
        if (DrawWindowControlButton("wb_cls", 2, is_maximized, ImVec2(wb_x0 + wb_w * 2.0f, wb_y), ImVec2(wb_w, wb_h), s)) {
            if (!child_runner.IsRunning()) {
                running = false;
            } else {
                log_buffer.Push(lilith::LogSignal::kWarn, "lilith",
                                "Stop the active run before closing the launcher.");
                active_tab = TopTab::kSystem;
                sys_sub = SystemSubTab::kConsole;
            }
        }

        // Refresh native frameless drag/resize hit-test rectangles.
        hit_state.drag_bar_h = top_h;
        hit_state.resize_margin = 6.0f * s;
        hit_state.maximized = is_maximized;
        hit_state.nav_rect = show_chrome ? HitRect{pill_x - w0.x, pill_y - w0.y, pill_x - w0.x + pill_w, pill_y - w0.y + pill_h} : HitRect{};
        hit_state.eng_rect = HitRect{};
        hit_state.win_btns_rect = {wb_x0 - w0.x, wb_y - w0.y, wb_x0 - w0.x + wb_w * 3.0f, wb_y - w0.y + wb_h};

        // -----------------------------------------------------------------
        // BODY AREA
        // -----------------------------------------------------------------
        const float bottom_bar_h = (active_tab == TopTab::kPlay) ? 104.0f * s : 84.0f * s;
        const float body_y = w0.y + top_h;
        const float body_h = H - top_h - bottom_bar_h;

        if (show_setup_screen) {
            const float sw = (std::min)(W - 96.0f * s, 820.0f * s);
            const float sh = (std::min)(H - top_h - 64.0f * s, 640.0f * s);
            const ImVec2 s0(w0.x + (W - sw) * 0.5f, body_y + (H - top_h - sh) * 0.44f);
            const ImVec2 s1(s0.x + sw, s0.y + sh);
            const float sr = 24.0f * s;

            bg->AddRectFilled(ImVec2(s0.x - 6.0f * s, s0.y + 10.0f * s),
                              ImVec2(s1.x + 6.0f * s, s1.y + 16.0f * s),
                              Col(0x000000FFU, 0.55f), sr + 4.0f * s);
            bg->AddRectFilled(s0, s1, Col(0x101018FFU, 0.94f), sr);
            bg->AddRect(s0, s1, Col(kColWhite, 0.16f), sr, 0, 1.2f);
            bg->AddLine(ImVec2(s0.x + sr, s0.y + 1.0f), ImVec2(s1.x - sr, s0.y + 1.0f),
                        Col(kColWhite, 0.34f), 1.0f);

            const float sp = 36.0f * s;
            const float siw = sw - sp * 2.0f;
            ImGui::SetCursorScreenPos(ImVec2(s0.x + sp, s0.y + sp));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
            ImGui::BeginChild("SetupBody", ImVec2(siw, sh - sp * 2.0f), ImGuiChildFlags_None);

            ImGui::PushFont(fonts.page);
            ImGui::TextColored(Rgba(kColWhite), "%s", Tr("First-Time Setup"));
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
            ImGui::PushFont(fonts.body);
            ImGui::TextColored(Rgba(kColTextSub), "%s",
                               Tr("Choose where Lilith stores your profile folder, saves, shader cache, and settings."));
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, 20.0f * s));

            auto draw_loc_card = [&](int idx, const char* title, const char* badge, const std::string& path_preview, const char* note) {
                const bool sel = (setup_choice == idx);
                const float ch = (idx == 1) ? 124.0f * s : 92.0f * s;
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const ImVec2 p1(p0.x + siw, p0.y + ch);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(p0, p1, Col(sel ? 0x201015FFU : 0x16161FFFU, 0.96f), 14.0f * s);
                dl->AddRect(p0, p1, Col(sel ? kColCrimson : kColWhite, sel ? 0.85f : 0.14f), 14.0f * s, 0, sel ? 1.6f : 1.0f);
                // Radio ring.
                const ImVec2 rc(p0.x + 26.0f * s, p0.y + 30.0f * s);
                dl->AddCircle(rc, 9.0f * s, Col(sel ? kColCrimsonHot : kColTextMuted), 24, 1.8f * s);
                if (sel) dl->AddCircleFilled(rc, 4.8f * s, Col(kColCrimsonHot), 24);

                ImGui::SetCursorScreenPos(p0);
                ImGui::PushID(idx);
                if (ImGui::InvisibleButton("loc_hit", ImVec2(siw, idx == 1 ? 58.0f * s : ch))) {
                    setup_choice = idx;
                    setup_error.clear();
                }
                ImGui::PopID();

                ImGui::PushFont(fonts.title);
                dl->AddText(ImVec2(p0.x + 48.0f * s, p0.y + 15.0f * s), Col(kColWhite), title);
                const ImVec2 tsz = ImGui::CalcTextSize(title);
                ImGui::PopFont();
                if (badge != nullptr && badge[0] != '\0') {
                    DrawChip(dl, ImVec2(p0.x + 48.0f * s + tsz.x + 12.0f * s, p0.y + 15.0f * s),
                             badge, kColOk, fonts.small, s);
                }
                ImGui::PushFont(fonts.small);
                dl->AddText(ImVec2(p0.x + 48.0f * s, p0.y + 46.0f * s), Col(kColTextMuted), note);
                if (idx != 1) {
                    dl->AddText(ImVec2(p0.x + 48.0f * s, p0.y + 66.0f * s), Col(kColTextSub), path_preview.c_str());
                }
                ImGui::PopFont();

                if (idx == 1) {
                    ImGui::SetCursorScreenPos(ImVec2(p0.x + 48.0f * s, p0.y + 72.0f * s));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(siw - 224.0f * s);
                    if (ImGui::InputText("##setup_custom", setup_custom_dir, sizeof(setup_custom_dir))) {
                        setup_choice = 1;
                        setup_error.clear();
                    }
                    ImGui::PopFont();
                    ImGui::SetCursorScreenPos(ImVec2(p1.x - 162.0f * s, p0.y + 72.0f * s));
                    if (DrawGhostPillButton("setup_browse", Tr("Browse..."), ImVec2(140.0f * s, 38.0f * s), false, s, fonts.body)) {
                        setup_choice = 1;
                        SDL_ShowOpenFolderDialog(OnFolderDialogResult, &profile_dialog, window,
                                                 setup_custom_dir[0] ? setup_custom_dir : launcher_dir.string().c_str(), false);
                    }
                }
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 14.0f * s));
            };

            draw_loc_card(0, Tr("Same folder as launcher"), Tr("PORTABLE"),
                          portable_data_dir.string(),
                          Tr("Keeps lilith_config.json and profiles beside lilith-launcher.exe."));
            draw_loc_card(1, Tr("Custom folder"), "", "",
                          Tr("Browse or type any writable folder on your PC."));
            draw_loc_card(2, Tr("Default system folder"), "",
                          default_sys_dir.string(),
                          Tr("Stores profiles inside your Windows user AppData folder."));

            if (!setup_error.empty()) {
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(kColFail), "%s", setup_error.c_str());
                ImGui::PopFont();
            }

            const float cta_y = (sh - sp * 2.0f) - 56.0f * s;
            ImGui::SetCursorPos(ImVec2(0.0f, cta_y + 4.0f * s));
            if (DrawGhostPillButton("setup_import", Tr("Import Profiles & Settings..."), ImVec2(292.0f * s, 44.0f * s), false, s, fonts.small)) {
                SDL_ShowOpenFolderDialog(OnFolderDialogResult, &import_dialog, window, nullptr, false);
            }
            if (!import_status_text.empty()) {
                ImGui::SameLine(0.0f, 14.0f * s);
                ImGui::SetCursorPosY(cta_y + 14.0f * s);
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(import_status_col), "%s", import_status_text.substr(0, 42).c_str());
                ImGui::PopFont();
            }
            ImGui::SetCursorPos(ImVec2(siw - 220.0f * s, cta_y));
            if (DrawBigPlayButton("setup_go", Tr("Continue"), ImVec2(220.0f * s, 52.0f * s), false, fonts.title, s, true, false)) {
                apply_profile_location(setup_choice, setup_custom_dir, setup_error);
            }

            // Shared clear-cache confirm modal (triggered from System > Health or Tools).
            if (show_clear_cache_confirm) {
                ImGui::OpenPopup("clear_cache_confirm");
                show_clear_cache_confirm = false;
            }
            if (ImGui::BeginPopupModal("clear_cache_confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                const std::filesystem::path sc_dir_clr = is_compat
                    ? (cfg.cache_root.empty() ? (profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility"))
                    : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
                ImGui::PushFont(fonts.body);
                ImGui::Text("%s?", Tr("Clear Shader Cache"));
                ImGui::TextColored(Rgba(kColTextMuted), "%s", sc_dir_clr.string().c_str());
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                if (ImGui::Button(Tr("Clear"), ImVec2(120.0f * s, 34.0f * s))) {
                    std::uint64_t freed = 0;
                    std::string cerr;
                    if (lilith::ClearDirectoryContents(sc_dir_clr, freed, cerr)) {
                        cached_shader_count = 0;
                        cached_shader_bytes = 0;
                        last_shader_scan_ms = 0;
                        shader_breakdown_dirty = true;
                        show_toast(std::string(Tr("Cache cleared")) + " (" + FormatBytesShort(freed) + ")", kColOk);
                        log_buffer.Push(lilith::LogSignal::kPass, "cache", "Cleared shader cache: " + FormatBytesShort(freed));
                    } else {
                        show_toast(Tr("Clear failed"), kColFail);
                        log_buffer.Push(lilith::LogSignal::kFail, "cache", cerr);
                    }
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(Tr("Cancel"), ImVec2(100.0f * s, 34.0f * s))) {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        } else if (active_tab == TopTab::kPlay) {
            // Refresh shader cache stats periodically.
            const Uint64 now_ms = SDL_GetTicks();
            if (last_shader_scan_ms == 0 || now_ms - last_shader_scan_ms > 5000ULL) {
                last_shader_scan_ms = now_ms;
                const std::filesystem::path sc_dir = is_compat
                    ? (cfg.cache_root.empty() ? (profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility"))
                    : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
                const auto sc_stats = lilith::MeasureDirectoryStats(sc_dir, 50000);
                cached_shader_count = sc_stats.file_count;
                cached_shader_bytes = sc_stats.total_bytes;
            }

            // Bottom strip (zero configuration card on Play: full unobstructed artwork!).
            const float strip_y = w1.y - bottom_bar_h;
            const float hero_base_y = strip_y - 26.0f * s;

            // Left-bottom hero status headline + GPU line.
            const std::string localized_status = is_running
                ? tr_status(progress_label)
                : ready_to_play ? std::string(Tr("Ready to play"))
                                : (!pkg_ok ? std::string(Tr("Choose game folder")) : std::string(Tr("Runner missing")));
            ImGui::PushFont(fonts.body);
            std::string sub_gpu = gpu_label;
            if (!gpu_vram.empty()) sub_gpu += "  -  " + gpu_vram;
            const ImVec2 sub_sz = ImGui::CalcTextSize(sub_gpu.c_str());
            ImGui::PopFont();

            ImGui::PushFont(fonts.hero);
            const ImVec2 hero_sz = ImGui::CalcTextSize(localized_status.c_str());
            bg->AddText(ImVec2(w0.x + edge_x, hero_base_y - sub_sz.y - 6.0f * s - hero_sz.y),
                        Col(kColWhite), localized_status.c_str());
            ImGui::PopFont();
            ImGui::PushFont(fonts.body);
            bg->AddText(ImVec2(w0.x + edge_x, hero_base_y - sub_sz.y),
                        Col(kColTextSub), sub_gpu.c_str());
            ImGui::PopFont();

            // Left inline error/crash pill if present (floating quietly above headline).
            if (!inline_error_banner.empty() || unclean_prev_banner || (crash_banner.matched && crash_banner.crash_class != "clean-exit")) {
                const float ay1 = hero_base_y - sub_sz.y - hero_sz.y - 26.0f * s;
                const ImVec2 a0(w0.x + edge_x, ay1 - 54.0f * s);
                const float aw = (std::min)(620.0f * s, W * 0.45f);
                const ImVec2 a1(a0.x + aw, ay1);
                const std::uint32_t ac = !inline_error_banner.empty() ? kColFail : (unclean_prev_banner ? kColWarn : kColFail);
                bg->AddRectFilled(a0, a1, Col(0x160D0FFFU, 0.90f), 12.0f * s);
                bg->AddRect(a0, a1, Col(ac, 0.50f), 12.0f * s, 0, 1.0f);
                const std::string atxt = !inline_error_banner.empty()
                                             ? inline_error_banner
                                             : (unclean_prev_banner ? std::string(Tr("Previous session ended uncleanly. Open Settings > Advanced."))
                                                                    : (std::string(Tr("Crash")) + ": " + crash_banner.crash_class));
                ImGui::PushFont(fonts.small);
                ImGui::SetCursorScreenPos(ImVec2(a0.x + 14.0f * s, a0.y + 10.0f * s));
                ImGui::PushTextWrapPos(a1.x - 14.0f * s);
                ImGui::TextColored(Rgba(ac), "%s", atxt.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopFont();
            }

            // Right-bottom split Play pill button matching Image #1 & #2.
            const float cta_w = 246.0f * s;
            const float chev_w = 56.0f * s;
            const float cta_h = 62.0f * s;
            const ImVec2 cta_p0(w1.x - edge_x - cta_w, hero_base_y - cta_h);
            if (!is_running) {
                const ImVec2 main_p1(cta_p0.x + cta_w - chev_w, cta_p0.y + cta_h);
                const ImVec2 ch_p0(main_p1.x, cta_p0.y);
                const ImVec2 ch_p1(cta_p0.x + cta_w, cta_p0.y + cta_h);
                const float r = cta_h * 0.5f;

                ImGui::SetCursorScreenPos(cta_p0);
                const bool play_hit = ImGui::InvisibleButton("hero_play_main", ImVec2(cta_w - chev_w, cta_h));
                const bool play_hov = ImGui::IsItemHovered();
                ImGui::SetCursorScreenPos(ch_p0);
                const bool ch_hit = ImGui::InvisibleButton("hero_play_chev", ImVec2(chev_w, cta_h));
                const bool ch_hov = ImGui::IsItemHovered();

                bg->AddRectFilled(cta_p0, ch_p1, Col(play_hov || ch_hov ? 0xFFFFFFFFU : kColWhite), r);
                bg->AddLine(ImVec2(ch_p0.x, cta_p0.y + 12.0f * s), ImVec2(ch_p0.x, ch_p1.y - 12.0f * s),
                            Col(0x000000FFU, 0.16f), 1.2f);
                if (ch_hov) {
                    bg->AddRectFilled(ch_p0, ch_p1, Col(0x000000FFU, 0.06f), r, ImDrawFlags_RoundCornersRight);
                }
                const ImU32 ink = Col(kColInkDark);
                ImGui::PushFont(fonts.title);
                const char* plbl = Tr("Play");
                const ImVec2 ts = ImGui::CalcTextSize(plbl);
                const float sx = cta_p0.x + ((main_p1.x - cta_p0.x) - (ts.x + 18.0f * s)) * 0.5f;
                const float cy = cta_p0.y + cta_h * 0.5f;
                bg->AddTriangleFilled(ImVec2(sx, cy - 6.5f * s), ImVec2(sx, cy + 6.5f * s), ImVec2(sx + 11.0f * s, cy), ink);
                bg->AddText(ImVec2(sx + 18.0f * s, cy - ts.y * 0.5f), ink, plbl);
                ImGui::PopFont();
                const ImVec2 cc(ch_p0.x + chev_w * 0.5f - 2.0f * s, cy);
                bg->AddLine(ImVec2(cc.x - 5.5f * s, cc.y + 2.5f * s), ImVec2(cc.x, cc.y - 3.0f * s), ink, 1.8f * s);
                bg->AddLine(ImVec2(cc.x, cc.y - 3.0f * s), ImVec2(cc.x + 5.5f * s, cc.y + 2.5f * s), ink, 1.8f * s);

                if (play_hit) {
                    play_after_warmup = false;
                    trigger_play();
                }
                if (ch_hit) open_play_menu_requested = true;
                if (open_play_menu_requested) {
                    ImGui::SetNextWindowPos(ImVec2(cta_p0.x + cta_w, cta_p0.y - 10.0f * s), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
                    ImGui::OpenPopup("play_quick_menu");
                    open_play_menu_requested = false;
                }
                draw_play_quick_menu("play_quick_menu");
            } else {
                ImGui::SetCursorScreenPos(cta_p0);
                if (DrawBigPlayButton("hero_stop", Tr("Stop"), ImVec2(cta_w, cta_h), true, fonts.title, s, false)) {
                    play_after_warmup = false;
                    log_buffer.Push(lilith::LogSignal::kWarn, "lilith", "Stop requested by user...");
                    child_runner.RequestStop(2000);
                }
            }

            // Bottom 4-column spec strip (Graphics, Screen, Shaders, VRAM).
            bg->AddRectFilled(ImVec2(w0.x, strip_y), w1, Col(0x060609FFU, 0.90f));
            bg->AddLine(ImVec2(w0.x, strip_y), ImVec2(w1.x, strip_y), Col(kColWhite, 0.08f), 1.0f);
            if (is_running) {
                const float bw = (W - edge_x * 2.0f) * (std::max)(0.05f, progress_fraction);
                bg->AddLine(ImVec2(w0.x, strip_y), ImVec2(w0.x + bw, strip_y), Col(kColCrimsonHot, 0.95f), 2.5f * s);
            }

            const float col_w = (W - edge_x * 2.0f) / 4.0f;
            auto spec_col = [&](int i, const char* k, const std::string& v) {
                const float x = w0.x + edge_x + col_w * static_cast<float>(i);
                ImGui::PushFont(fonts.small);
                bg->AddText(ImVec2(x, strip_y + 16.0f * s), Col(kColTextMuted), k);
                ImGui::PopFont();
                ImGui::PushFont(fonts.body_bold);
                bg->AddText(ImVec2(x, strip_y + 39.0f * s), Col(kColWhite), v.c_str());
                ImGui::PopFont();
            };

            std::string gfx_summary;
            if (is_compat) {
                gfx_summary = (cfg.compat_console == "series-s") ? "Series S"
                                                                 : ((cfg.compat_max_rt && cfg.compat_ray_reconstruction != "off") ? "PS5 Pro" : "Series X");
                if (cfg.compat_upscaler != "off") {
                    gfx_summary += ", " + tr_upscaler_label(cfg.compat_upscaler);
                    if (cfg.compat_upscaler_mode != "auto") {
                        gfx_summary += " " + tr_upscaler_mode_label(cfg.compat_upscaler_mode);
                    }
                } else {
                    gfx_summary += std::string(", ") + tr_renderer_label(cfg.compat_renderer);
                }
            } else {
                gfx_summary = std::string("Core, ") + (cfg.gpu_backend == "vulkan" ? "Vulkan" : "D3D12");
            }
            const std::string screen_summary = is_compat
                ? (cfg.compat_resolution == "auto" ? std::string(Tr("Auto")) : cfg.compat_resolution)
                : std::string(Tr("Auto"));
            const lilith::PrepareProgress play_pp = child_runner.PrepareProgressCopy();
            const lilith::ShaderPrepState play_sh_state = lilith::DeriveShaderPrepState(play_pp);
            std::string shader_summary;
            if (play_sh_state == lilith::ShaderPrepState::kReady) {
                shader_summary = std::string(Tr("Ready"));
                if (cached_shader_count > 0) {
                    shader_summary += " (" + std::to_string(cached_shader_count) + (cached_shader_count >= 500 ? "+" : "") + ")";
                }
            } else if (play_sh_state == lilith::ShaderPrepState::kWaiting) {
                shader_summary = std::string(Tr("Waiting"));
                if (play_pp.saw_check) {
                    shader_summary += " (" + std::to_string(play_pp.ready_count) + "/" +
                                      std::to_string(play_pp.ready_count + play_pp.waiting_count) + ")";
                }
            } else {
                shader_summary = std::string(Tr("Not checked"));
            }
            std::string vram_summary = gpu_vram.empty() ? std::string(Tr("Detecting...")) : gpu_vram;
            if (is_compat) {
                const double est = lilith::EstimateCompatVramGib(cfg);
                char vb[64];
                if (!gpu_vram.empty()) {
                    std::snprintf(vb, sizeof(vb), "%.1f GB / %s", est, gpu_vram.c_str());
                } else {
                    std::snprintf(vb, sizeof(vb), "~%.1f GB", est);
                }
                vram_summary = vb;
            }
            spec_col(0, Tr("Graphics"), gfx_summary);
            spec_col(1, Tr("Screen"), screen_summary);
            spec_col(2, Tr("Shaders"), shader_summary);
            spec_col(3, Tr("VRAM"), vram_summary);

            ImGui::PushFont(fonts.small);
            const std::string ver_txt = std::string("v") + lilith::kVersionString;
            bg->AddText(ImVec2(w0.x + edge_x, w1.y - 28.0f * s), Col(kColWhite), ver_txt.c_str());
            const float vw = ImGui::CalcTextSize(ver_txt.c_str()).x;
            ImGui::SetCursorScreenPos(ImVec2(w0.x + edge_x + vw + 14.0f * s, w1.y - 30.0f * s));
            ImGui::PushStyleColor(ImGuiCol_Text, Rgba(kColTextMuted));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.06f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.12f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * s, 2.0f * s));
            if (ImGui::Button(update_checking ? Tr("Checking...") : Tr("Check for updates"))) {
                start_update_check();
            }
            if (update_res.ok && update_res.update_available) {
                ImGui::SameLine(0.0f, 10.0f * s);
                ImGui::PushStyleColor(ImGuiCol_Text, Rgba(kColInfo));
                const std::string upd_lbl = std::string(Tr("Update available")) + ": " + update_res.latest_version;
                if (ImGui::Button(upd_lbl.c_str())) {
                    SDL_OpenURL(update_res.release_url.empty()
                                    ? "https://github.com/Blackwall-xs/blackwall-lilith/releases"
                                    : update_res.release_url.c_str());
                }
                ImGui::PopStyleColor();
            }
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
            const char* right_hint = is_compat ? Tr("F10 opens in-game settings, F9 toggles HUD") : Tr("Isolated profile under profiles/blackwall");
            const ImVec2 hsz = ImGui::CalcTextSize(right_hint);
            bg->AddText(ImVec2(w1.x - edge_x - hsz.x, w1.y - 28.0f * s), Col(kColTextMuted), right_hint);
            ImGui::PopFont();
        } else {
            // Secondary Pages fill the full width and height between top navbar and docked bottom bar.
            const float pw = W;
            const float px = 0.0f;
            const float ph = body_h;
            const float py = body_y;
            const ImVec2 p0(w0.x + px, py);
            const ImVec2 p1(p0.x + pw, p0.y + ph);

            bg->AddRectFilled(p0, p1, Col(0x09090EFFU, 0.90f));
            bg->AddLine(p0, ImVec2(p1.x, p0.y), Col(kColWhite, 0.09f), 1.0f);

            const float pad_x = 40.0f * s;
            const float pad_y = 22.0f * s;
            const float cw = pw - pad_x * 2.0f;
            const float ch = ph - pad_y * 2.0f;
            ImGui::SetCursorScreenPos(ImVec2(p0.x + pad_x, p0.y + pad_y));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
            ImGui::BeginChild("PageBody", ImVec2(cw, ch), ImGuiChildFlags_None);

            if (active_tab == TopTab::kSettings) {
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Settings"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 8.0f * s));

                // Underline sub-tabs (Graphics | Display | Controls | Game | Launcher | Advanced)
                // + right-side search box and active profile indicator.
                const char* sub_labels[] = {Tr("Graphics"), Tr("Display"), Tr("Controls"), Tr("Game"), Tr("Launcher"), Tr("Advanced")};
                const float bar_start_y = ImGui::GetCursorScreenPos().y;
                const float bar_start_x = ImGui::GetCursorScreenPos().x;
                float tx = bar_start_x;
                ImGui::PushFont(fonts.body_bold);
                for (int i = 0; i < 6; ++i) {
                    const ImVec2 lsz = ImGui::CalcTextSize(sub_labels[i]);
                    const float tab_w = lsz.x + 18.0f * s;
                    const float tab_h = 36.0f * s;
                    ImGui::SetCursorScreenPos(ImVec2(tx, bar_start_y));
                    ImGui::PushID(i + 500);
                    if (ImGui::InvisibleButton("usub", ImVec2(tab_w, tab_h))) {
                        settings_sub = static_cast<SettingsSubTab>(i);
                    }
                    const bool hov = ImGui::IsItemHovered();
                    const bool sel = (static_cast<int>(settings_sub) == i);
                    ImGui::PopID();
                    ImDrawList* sdl = ImGui::GetWindowDrawList();
                    sdl->AddText(ImVec2(tx + 9.0f * s, bar_start_y + 4.0f * s),
                                 Col(sel ? kColWhite : (hov ? kColTextSub : kColTextMuted)), sub_labels[i]);
                    if (sel) {
                        sdl->AddLine(ImVec2(tx + 6.0f * s, bar_start_y + tab_h),
                                     ImVec2(tx + tab_w - 6.0f * s, bar_start_y + tab_h),
                                     Col(kColCrimsonHot), 2.5f * s);
                    }
                    tx += tab_w + 10.0f * s;
                }
                ImGui::PopFont();

                // Right-side Import button + Changed filter pill + search bar + interactive profile dropdown.
                const int changed_n_hdr = lilith::CountNonDefaultCompatSettings(cfg);
                char chg_pill_lbl[48];
                std::snprintf(chg_pill_lbl, sizeof(chg_pill_lbl), "%s (%d)", Tr("Changed"), changed_n_hdr);
                const float prof_w = 148.0f * s;
                const float srch_w = 212.0f * s;
                const float chg_w = 126.0f * s;
                const float imp_w = 146.0f * s;
                ImGui::SetCursorScreenPos(ImVec2(bar_start_x + cw - prof_w - srch_w - chg_w - imp_w - 30.0f * s, bar_start_y));
                if (DrawGhostPillButton("set_imp_btn", Tr("Import..."), ImVec2(imp_w, 34.0f * s), false, s, fonts.small)) {
                    SDL_ShowOpenFolderDialog(OnFolderDialogResult, &import_dialog, window, nullptr, false);
                }
                ImGui::SetCursorScreenPos(ImVec2(bar_start_x + cw - prof_w - srch_w - chg_w - 20.0f * s, bar_start_y));
                if (DrawGhostPillButton("chg_only_btn", chg_pill_lbl, ImVec2(chg_w, 34.0f * s), changed_only, s, fonts.small)) {
                    changed_only = !changed_only;
                }
                ImGui::SetCursorScreenPos(ImVec2(bar_start_x + cw - prof_w - srch_w - 10.0f * s, bar_start_y));
                ImGui::PushFont(fonts.small);
                ImGui::SetNextItemWidth(srch_w);
                ImGui::InputTextWithHint("##set_search", Tr("Find a setting..."), settings_search, sizeof(settings_search));
                ImGui::PopFont();
                ImGui::SetCursorScreenPos(ImVec2(bar_start_x + cw - prof_w, bar_start_y));
                if (DrawGhostPillButton("prof_badge", tr_profile_label(cfg.active_profile), ImVec2(prof_w, 34.0f * s), show_profile_popup, s, fonts.small)) {
                    show_profile_popup = true;
                }
                if (show_profile_popup) {
                    ImGui::OpenPopup("profiles_mgr_popup");
                    show_profile_popup = false;
                }
                if (ImGui::BeginPopup("profiles_mgr_popup")) {
                    ImGui::PushFont(fonts.body_bold);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Settings profile"));
                    ImGui::PopFont();
                    ImGui::Separator();
                    const auto prof_names = lilith::ListNamedProfiles(cfg.data_root);
                    ImGui::PushFont(fonts.small);
                    for (const auto& pn : prof_names) {
                        const bool is_cur = (pn == cfg.active_profile);
                        if (ImGui::MenuItem(tr_profile_label(pn), nullptr, is_cur)) {
                            if (pn == "Default") {
                                lilith::LauncherConfig cand = cfg;
                                lilith::ApplyCompatibilityPreset(cand, "default");
                                cand.active_profile = "Default";
                                if (save_candidate(std::move(cand), "Switched to Default profile")) sync_editors_from_cfg();
                            } else {
                                lilith::LauncherConfig loaded_p;
                                std::string perr;
                                if (lilith::LoadNamedProfile(cfg.data_root, pn, loaded_p, perr)) {
                                    loaded_p.runner_path = cfg.runner_path;
                                    loaded_p.package_dir = cfg.package_dir;
                                    loaded_p.data_root = cfg.data_root;
                                    loaded_p.cache_root = cfg.cache_root;
                                    if (save_candidate(std::move(loaded_p), "Profile loaded")) sync_editors_from_cfg();
                                } else {
                                    show_toast(perr, kColFail);
                                }
                            }
                        }
                    }
                    ImGui::Separator();
                    ImGui::SetNextItemWidth(190.0f * s);
                    ImGui::InputTextWithHint("##new_prof_in", Tr("New profile name..."), new_profile_name, sizeof(new_profile_name));
                    if (ImGui::Button(Tr("Save as New"))) {
                        std::string perr;
                        if (lilith::SaveNamedProfile(cfg.data_root, new_profile_name, cfg, perr)) {
                            lilith::LauncherConfig cand = cfg;
                            cand.active_profile = new_profile_name;
                            save_candidate(std::move(cand), "Profile created");
                            new_profile_name[0] = '\0';
                            ImGui::CloseCurrentPopup();
                        } else {
                            show_toast(perr, kColWarn);
                        }
                    }
                    if (cfg.active_profile != "Default") {
                        ImGui::SameLine();
                        if (ImGui::Button(Tr("Rename"))) {
                            std::string perr;
                            if (lilith::RenameNamedProfile(cfg.data_root, cfg.active_profile, new_profile_name, perr)) {
                                lilith::LauncherConfig cand = cfg;
                                cand.active_profile = new_profile_name;
                                save_candidate(std::move(cand), "Profile renamed");
                                new_profile_name[0] = '\0';
                                ImGui::CloseCurrentPopup();
                            } else {
                                show_toast(perr, kColWarn);
                            }
                        }
                        ImGui::SameLine();
                        if (ImGui::Button(Tr("Delete"))) {
                            std::string perr;
                            if (lilith::DeleteNamedProfile(cfg.data_root, cfg.active_profile, perr)) {
                                lilith::LauncherConfig cand = cfg;
                                cand.active_profile = "Default";
                                save_candidate(std::move(cand), "Profile deleted");
                                ImGui::CloseCurrentPopup();
                            } else {
                                show_toast(perr, kColFail);
                            }
                        }
                    }
                    ImGui::PopFont();
                    ImGui::EndPopup();
                }

                ImGui::SetCursorScreenPos(ImVec2(bar_start_x, bar_start_y + 38.0f * s));
                ImGui::GetWindowDrawList()->AddLine(ImVec2(bar_start_x, bar_start_y + 38.0f * s),
                                                    ImVec2(bar_start_x + cw, bar_start_y + 38.0f * s),
                                                    Col(kColWhite, 0.10f), 1.0f);
                ImGui::Dummy(ImVec2(0.0f, 16.0f * s));

                // Fit headline + real VRAM breakdown model.
                double total_vram = 0.0;
                bool is_amd_gpu = false;
                {
                    std::lock_guard<std::mutex> lock(doctor_state.mutex);
                    if (doctor_state.ready && doctor_state.report.valid) {
                        total_vram = static_cast<double>(doctor_state.report.dedicated_vram_bytes) / (1024.0 * 1024.0 * 1024.0);
                        is_amd_gpu = (doctor_state.report.vendor_id == 0x1002);
                    }
                }
                const auto vram_br = lilith::EstimateCompatVramBreakdown(cfg, total_vram, is_amd_gpu);
                const double est_vram = vram_br.estimated_gb;
                const bool over_vram = (vram_br.verdict == "over");
                if (is_compat) {
                    const std::string fit_msg = (over_vram ? std::string(Tr("Likely too much VRAM for"))
                                                           : (vram_br.verdict == "tight" ? std::string(Tr("Tight fit on"))
                                                                                         : std::string(Tr("Your setup fits on")))) +
                                                " " + (gpu_label.empty() ? std::string(Tr("your GPU")) : gpu_label);
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(over_vram ? kColWarn : kColWhite), "%s", fit_msg.c_str());
                    ImGui::PopFont();
                    if (over_vram && !vram_br.trim_actions.empty()) {
                        ImGui::SameLine(0.0f, 14.0f * s);
                        if (DrawGhostPillButton("btn_trim_fit", Tr("Trim to fit"), ImVec2(140.0f * s, 32.0f * s), true, s, fonts.small)) {
                            trim_undo_cfg = cfg;
                            lilith::LauncherConfig cand = cfg;
                            if (lilith::ApplyVramTrim(cand, total_vram, is_amd_gpu)) {
                                has_trim_undo = true;
                                if (save_candidate(std::move(cand), "Trimmed settings to fit VRAM")) sync_editors_from_cfg();
                            }
                        }
                    } else if (has_trim_undo) {
                        ImGui::SameLine(0.0f, 14.0f * s);
                        if (DrawGhostPillButton("btn_undo_trim", Tr("Undo"), ImVec2(96.0f * s, 32.0f * s), false, s, fonts.small)) {
                            lilith::LauncherConfig cand = trim_undo_cfg;
                            has_trim_undo = false;
                            if (save_candidate(std::move(cand), "Restored previous settings")) sync_editors_from_cfg();
                        }
                    }
                    ImGui::SameLine(0.0f, 14.0f * s);
                    if (DrawGhostPillButton("btn_hw_preset", Tr("Recommended for this PC"), ImVec2(206.0f * s, 32.0f * s), false, s, fonts.small)) {
                        lilith::HardwareInfo hw = lilith::ProbeHardwareInfo();
                        {
                            std::lock_guard<std::mutex> lock(doctor_state.mutex);
                            if (doctor_state.ready && doctor_state.report.valid) {
                                hw.vram_bytes = doctor_state.report.dedicated_vram_bytes;
                                hw.gpu_vendor_id = static_cast<unsigned int>(doctor_state.report.vendor_id);
                            }
                        }
                        const std::string rec = lilith::RecommendPresetForHardware(hw);
                        lilith::LauncherConfig cand = cfg;
                        lilith::ApplyHardwareMatchedPreset(cand, hw);
                        if (save_candidate(std::move(cand), (std::string("Recommended preset: ") + rec).c_str())) {
                            sync_editors_from_cfg();
                            show_toast((std::string(Tr("Recommended preset applied: ")) + rec).c_str(), kColOk);
                        }
                    }
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                }

                const std::string search_low = [&]() {
                    std::string q(settings_search);
                    std::transform(q.begin(), q.end(), q.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    return q;
                }();
                auto matches_search = [&](const char* title, const char* desc) {
                    if (search_low.empty()) return true;
                    std::string hay = std::string(title ? title : "") + " " + (desc ? desc : "") + " " +
                                      (title ? Tr(title) : "") + " " + (desc ? Tr(desc) : "");
                    std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    return hay.find(search_low) != std::string::npos;
                };

                // 7-card horizontal Quality Preset bar (on Graphics tab, Compatibility mode).
                if (is_compat && settings_sub == SettingsSubTab::kGraphics && search_low.empty()) {
                    const std::string cur_pre = lilith::DetectCompatibilityPreset(cfg);
                    const char* pre_ids[] = {"max-fps", "performance", "balanced", "quality", "max-quality", "portwatch", "custom"};
                    const char* pre_lbls[] = {Tr("Max FPS"), Tr("Performance"), Tr("Balanced"), Tr("Quality"), Tr("Max Quality"), Tr("PortWatch Test"), Tr("Custom")};
                    const char* const kPortWatchDesc =
                        "What a PortWatch report asks for: 4K output from 1440p, ray tracing on, no frame generation, and visible FPS. For 12 GB of VRAM or more. Without a 4K screen, enable DSR or VSR first.";
                    const float pgap = 10.0f * s;
                    const float card_w = (cw - pgap * 6.0f) / 7.0f;
                    const float card_h = 56.0f * s;
                    for (int i = 0; i < 7; ++i) {
                        const bool active_p = (cur_pre == pre_ids[i]);
                        const ImVec2 pp0 = ImGui::GetCursorScreenPos();
                        ImGui::PushID(i + 700);
                        const bool clicked = ImGui::InvisibleButton("qpre", ImVec2(card_w, card_h));
                        const bool hov = ImGui::IsItemHovered();
                        if (hov && std::string(pre_ids[i]) == "portwatch") {
                            insp_title = "PortWatch Test";
                            insp_desc = kPortWatchDesc;
                            insp_fps = "High";
                            insp_vram = "Varies";
                            ImGui::PushFont(fonts.small);
                            ImGui::BeginTooltip();
                            ImGui::PushTextWrapPos(380.0f * s);
                            ImGui::TextUnformatted(Tr(kPortWatchDesc));
                            ImGui::PopTextWrapPos();
                            ImGui::EndTooltip();
                            ImGui::PopFont();
                        }
                        ImGui::PopID();
                        ImDrawList* pdl = ImGui::GetWindowDrawList();
                        pdl->AddRectFilled(pp0, ImVec2(pp0.x + card_w, pp0.y + card_h),
                                           Col(active_p ? kColCrimson : (hov ? 0x22222EFFU : 0x161620FFU), active_p ? 0.92f : 0.95f),
                                           12.0f * s);
                        pdl->AddRect(pp0, ImVec2(pp0.x + card_w, pp0.y + card_h),
                                     Col(active_p ? kColCrimsonHot : kColWhite, active_p ? 0.90f : (hov ? 0.25f : 0.12f)),
                                     12.0f * s, 0, active_p ? 1.5f : 1.0f);
                        ImGui::PushFont(fonts.body_bold);
                        const ImVec2 lsz = ImGui::CalcTextSize(pre_lbls[i]);
                        pdl->AddText(ImVec2(pp0.x + (card_w - lsz.x) * 0.5f, pp0.y + (card_h - lsz.y) * 0.5f),
                                     Col(kColWhite), pre_lbls[i]);
                        ImGui::PopFont();
                        if (clicked && i < 6) {
                            lilith::LauncherConfig cand = cfg;
                            lilith::ApplyCompatibilityPreset(cand, pre_ids[i]);
                            if (save_candidate(std::move(cand), (std::string("Preset: ") + pre_lbls[i]).c_str())) {
                                sync_editors_from_cfg();
                            }
                        }
                        if (i < 6) ImGui::SameLine(0.0f, pgap);
                    }
                    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                }

                // Main split: left scrollable rows, right live Inspector card.
                const float right_w = 368.0f * s;
                const float left_w = cw - right_w - 32.0f * s;
                const float avail_h = (std::max)(220.0f * s, ch - ImGui::GetCursorPosY() - 4.0f * s);
                const ImVec2 cols_start = ImGui::GetCursorScreenPos();

                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
                ImGui::BeginChild("SetScroll", ImVec2(left_w, avail_h), ImGuiChildFlags_None);
                if (settings_sub != prev_settings_sub || search_low != prev_search_low) {
                    ImGui::SetScrollY(0.0f);
                    prev_settings_sub = settings_sub;
                    prev_search_low = search_low;
                }
                ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                const float row_w = left_w - 18.0f * s;

                auto track_hover = [&](const char* title, const char* desc, const char* fps_imp, const char* vram_imp) {
                    if (ImGui::IsItemHovered()) {
                        insp_title = title ? title : "";
                        insp_desc = desc ? desc : "";
                        insp_fps = fps_imp ? fps_imp : "Minimal";
                        insp_vram = vram_imp ? vram_imp : "Minimal";
                    }
                };
                auto begin_row = [&](const char* id, const char* title, const char* desc, const char* fps_i, const char* vram_i,
                                     float ctrl_w, float ctrl_h, float& out_ctrl_x, float& out_ctrl_y, float& out_next_y,
                                     bool modified = false, bool* reset_out = nullptr) {
                    const ImVec2 r0 = ImGui::GetCursorPos();
                    const lilith::SettingRowMeta* meta = lilith::FindSettingRowMeta(id);
                    const char* badge = (meta != nullptr) ? (meta->restart ? "Restart" : "Live") : nullptr;
                    DrawSettingRowHeader(Tr(title), Tr(desc), row_w - ctrl_w - 24.0f * s, fonts, s,
                                         badge, fps_i, vram_i, modified && reset_out != nullptr, reset_out, id);
                    const float hdr_end_y = ImGui::GetCursorPosY();
                    out_ctrl_x = r0.x + row_w - ctrl_w;
                    out_ctrl_y = r0.y + 4.0f * s;
                    out_next_y = (std::max)(hdr_end_y, out_ctrl_y + ctrl_h) + 12.0f * s;
                };
                auto combo_row = [&](const char* id, const char* title, const char* desc,
                                     const char* const* labels, int count, int& idx, float ctrl_w = 240.0f,
                                     const char* fps_i = "Low", const char* vram_i = "Low") {
                    if (!matches_search(title, desc)) return false;
                    const lilith::SettingRowMeta* meta = lilith::FindSettingRowMeta(id);
                    const bool modified = meta != nullptr && meta->reset_to >= 0 && meta->reset_to < count && idx != meta->reset_to;
                    bool do_reset = false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(id, title, desc, fps_i, vram_i, ctrl_w * s, 38.0f * s, cx, cy, ny, modified, &do_reset);
                    std::vector<const char*> tr_labels;
                    tr_labels.reserve(static_cast<std::size_t>(count));
                    for (int i = 0; i < count; ++i) tr_labels.push_back(Tr(labels[i]));
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(ctrl_w * s);
                    const bool chg = ImGui::Combo(id, &idx, tr_labels.data(), count);
                    ImGui::PopFont();
                    track_hover(title, desc, fps_i, vram_i);
                    if (do_reset) idx = meta->reset_to;
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return chg || do_reset;
                };
                auto seg_row = [&](const char* id, const char* title, const char* desc,
                                   const char* const* labels, int count, int& idx, float ctrl_w = 280.0f,
                                   const char* fps_i = "Low", const char* vram_i = "Low") {
                    if (!matches_search(title, desc)) return false;
                    std::vector<const char*> tr_labels;
                    tr_labels.reserve(static_cast<std::size_t>(count));
                    float max_lbl_w = 0.0f;
                    ImGui::PushFont(fonts.small);
                    for (int i = 0; i < count; ++i) {
                        const char* tl = Tr(labels[i]);
                        tr_labels.push_back(tl);
                        max_lbl_w = (std::max)(max_lbl_w, ImGui::CalcTextSize(tl).x);
                    }
                    ImGui::PopFont();
                    const float eff_w = std::clamp(
                        (std::max)(ctrl_w * s, (max_lbl_w + 26.0f * s) * static_cast<float>(count) + 8.0f * s),
                        ctrl_w * s,
                        row_w * 0.63f);
                    const lilith::SettingRowMeta* meta = lilith::FindSettingRowMeta(id);
                    const bool modified = meta != nullptr && meta->reset_to >= 0 && meta->reset_to < count && idx != meta->reset_to;
                    bool do_reset = false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(id, title, desc, fps_i, vram_i, eff_w, 40.0f * s, cx, cy, ny, modified, &do_reset);
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    const int prev = idx;
                    idx = DrawSegmentedControl(id, tr_labels.data(), count, idx, eff_w, 40.0f * s, s, fonts.small);
                    track_hover(title, desc, fps_i, vram_i);
                    if (do_reset) idx = meta->reset_to;
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return idx != prev;
                };
                auto toggle_row = [&](const char* id, const char* title, const char* desc, bool& val,
                                      const char* fps_i = "Low", const char* vram_i = "Low") {
                    if (!matches_search(title, desc)) return false;
                    const lilith::SettingRowMeta* meta = lilith::FindSettingRowMeta(id);
                    const bool modified = meta != nullptr && meta->reset_to >= 0 && (val ? 1 : 0) != meta->reset_to;
                    bool do_reset = false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(id, title, desc, fps_i, vram_i, 54.0f * s, 28.0f * s, cx, cy, ny, modified, &do_reset);
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    const bool chg = DrawCapsuleToggle(id, &val, s);
                    track_hover(title, desc, fps_i, vram_i);
                    if (do_reset) val = meta->reset_to != 0;
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return chg || do_reset;
                };
                auto int_row = [&](const char* id, const char* title, const char* desc, int& val, int lo, int hi) {
                    if (!matches_search(title, desc)) return false;
                    const lilith::SettingRowMeta* meta = lilith::FindSettingRowMeta(id);
                    const bool modified = meta != nullptr && meta->reset_to >= lo && meta->reset_to <= hi && val != meta->reset_to;
                    bool do_reset = false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(id, title, desc, "Varies", "Varies", 168.0f * s, 38.0f * s, cx, cy, ny, modified, &do_reset);
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(168.0f * s);
                    const bool chg = ImGui::InputInt(id, &val);
                    if (chg) val = std::clamp(val, lo, hi);
                    ImGui::PopFont();
                    track_hover(title, desc, "Varies", "Varies");
                    if (do_reset) val = meta->reset_to;
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return chg || do_reset;
                };

                auto slider_row = [&](const char* id, const char* title, const char* desc, int& val, int lo, int hi, const char* fmt = "%d",
                                      const char* fps_i = "Low", const char* vram_i = "Low") {
                    if (!matches_search(title, desc)) return false;
                    const lilith::SettingRowMeta* meta = lilith::FindSettingRowMeta(id);
                    const bool modified = meta != nullptr && meta->reset_to >= lo && meta->reset_to <= hi && val != meta->reset_to;
                    bool do_reset = false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(id, title, desc, fps_i, vram_i, 232.0f * s, 38.0f * s, cx, cy, ny, modified, &do_reset);
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(232.0f * s);
                    const bool chg = ImGui::SliderInt(id, &val, lo, hi, fmt);
                    ImGui::PopFont();
                    track_hover(title, desc, fps_i, vram_i);
                    if (do_reset) val = meta->reset_to;
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return chg || do_reset;
                };
                auto path_picker_row = [&](const char* id_btn, const char* id_in, const char* title, char* buf, std::size_t bsz, FolderDialogState* dlg) {
                    if (!matches_search(title, buf)) return;
                    DrawSettingRowHeader(Tr(title), buf[0] ? buf : Tr("Auto (default)"), row_w, fonts, s);
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                    ImGui::SetNextItemWidth(row_w - 150.0f * s);
                    ImGui::InputText(id_in, buf, bsz);
                    ImGui::SameLine(0.0f, 10.0f * s);
                    if (DrawGhostPillButton(id_btn, Tr("Browse..."), ImVec2(140.0f * s, 36.0f * s), false, s, fonts.small)) {
                        SDL_ShowOpenFolderDialog(OnFolderDialogResult, dlg, window, buf[0] ? buf : nullptr, false);
                    }
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                    DrawHairlineDivider(row_w, s);
                };

                const bool show_all_search = !search_low.empty() || changed_only;
                auto row_modified = [&](bool is_mod) {
                    return !changed_only || is_mod;
                };

                if (is_compat && (show_all_search || settings_sub == SettingsSubTab::kGraphics)) {
                    const std::string cur_con_preset = lilith::DetectCompatibilityPreset(cfg);
                    int con_profile_idx = (cfg.compat_console == "series-s") ? 0
                                        : (cur_con_preset == "ps5-pro-rt") ? 3
                                        : ((cfg.compat_max_rt && cfg.compat_ray_reconstruction != "off") ? 2 : 1);
                    const char* cp_lbls[] = {"Series S", "Series X", "PS5 Pro", "PS5 Pro RT"};
                    if (seg_row("s_cprof", "Console profile",
                                "Series S saves VRAM. Series X adds detail. PS5 Pro adds the high-end RT preset; PS5 Pro RT uses ray-traced sun and local shadows.",
                                cp_lbls, 4, con_profile_idx, 330.0f, "Moderate", "6.2 - 8.9 GB")) {
                        lilith::LauncherConfig cand = cfg;
                        if (con_profile_idx == 0) cand.compat_console = "series-s";
                        else if (con_profile_idx == 1) {
                            cand.compat_console = "series-x";
                            cand.compat_max_rt = false;
                            cand.compat_full_reflections = false;
                        } else if (con_profile_idx == 2) {
                            lilith::ApplyCompatibilityPreset(cand, "ps5-pro");
                        } else {
                            lilith::ApplyCompatibilityPreset(cand, "ps5-pro-rt");
                        }
                        const char* con_msg = con_profile_idx == 3 ? "Applied PS5 Pro RT preset"
                                            : con_profile_idx == 2 ? "Applied PS5 Pro preset"
                                            : "Console profile updated";
                        if (save_candidate(std::move(cand), con_msg)) {
                            sync_editors_from_cfg();
                        }
                    }
                    seg_row("s_up", "Upscaling", "Game Default (TAAU), DLSS, FSR, or XeSS (BWCOMPAT_UPSCALER).", kUpLabels, 4, edit_up_idx, 400.0f, "High", "Moderate");
                    combo_row("##s_upm", "Upscaling mode", "Internal render scale preset (BWCOMPAT_UPSCALER_SCALE).", kUpModeLabels, 7, edit_up_mode_idx, 250.0f, "High", "Moderate");
                    if (lilith::IsUpscalerModeHighCost(kUpModeVals[std::clamp(edit_up_mode_idx, 0, 6)])) {
                        ImGui::PushFont(fonts.small);
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + row_w);
                        ImGui::TextColored(Rgba(kColWarn), "%s",
                                           Tr("Labels are inverted for cost: Quality and Native use more GPU and VRAM than Performance. Pick Performance or Balanced if FPS is low."));
                        ImGui::PopTextWrapPos();
                        ImGui::PopFont();
                        ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                    }
                    combo_row("##s_dlssp", "DLSS model preset", "DLSS Super Resolution model preset A..M (BWCOMPAT_DLSS_PRESET).", kPresetLabels, 10, edit_dlss_preset_idx, 180.0f, "Moderate", "Low");
                    combo_row("##s_rrp", "RR preset", "DLSS Ray Reconstruction model preset A..M (BWCOMPAT_DLSS_RR_PRESET).", kPresetLabels, 10, edit_rr_preset_idx, 180.0f, "Moderate", "Moderate");
                    combo_row("##s_rrm", "RR render scale", "Separate render scale while Ray Reconstruction is active (BWCOMPAT_DLSS_RR_SCALE).", kUpModeLabels, 7, edit_rr_mode_idx, 250.0f, "High", "Moderate");
                    combo_row("##s_i8", "DLSS INT8 mode", "Optional INT8 runtime package mode (BWCOMPAT_DLSS_INT8).", kInt8Labels, 7, edit_int8_idx, 220.0f, "Moderate", "Low");
                    seg_row("s_i8fg", "INT8 FG engine", "Frame generator used with DLSS INT8 (BWCOMPAT_DLSS_INT8_FG_ENGINE).", kInt8FgLabels, 2, edit_int8_fg_idx, 220.0f, "Low", "Low");
                    combo_row("##s_sh", "Sharpness", "Post-upscale sharpening amount (BWCOMPAT_SHARPENING).", kSharpLabels, 12, edit_sharp_idx, 180.0f, "None", "None");
                    seg_row("s_shp", "Sharpener", "AMD RCAS (anti-ringing) or CAS (contrast adaptive).", kSharpenerLabels, 2, edit_sharpener_idx, 220.0f, "None", "None");
                    seg_row("s_fg", "Frame generation", "Generated frames multiplier: Off, 2x, 3x, or 4x (BWCOMPAT_FRAME_GENERATION).", kFgLabels, 4, edit_fg_idx, 280.0f, "High", "+0.5 - 0.8 GB");
                    seg_row("s_fgi", "Frame generation type", "Select DLSS, FSR, or XeSS frame generation (BWCOMPAT_FRAME_GENERATOR).", kFgImplLabels, 4, edit_fg_impl_idx, 360.0f, "Moderate", "Low");
                    seg_row("s_rr", "Ray Reconstruction", "DLSS RT denoiser: Off, On, or Force On (BWCOMPAT_RR).", kRrLabels, 3, edit_rr_idx, 290.0f, "Moderate", "+0.4 GB");
                    toggle_row("s_mrt", "Max Ray Tracing", "Raw reflection rays for Ray Reconstruction (BWCOMPAT_RR_RAW_TITLE).", edit_max_rt, "High", "+0.7 GB");
                    seg_row("s_nr", "Neural Rendering", "Experimental AI-enhanced lighting pass (BWCOMPAT_NEURAL_RENDERING).", kRrLabels, 3, edit_nr_idx, 290.0f, "High", "+0.4 GB");
                    if (edit_nr_idx > 0 || show_all_search) {
                        seg_row("s_nrs", "NR resolution", "Model working resolution for Neural Rendering (25%..100%, 5% steps).", kNrScaleLabels, 16, edit_nr_scale_idx, 300.0f, "Moderate", "Moderate");
                        combo_row("##s_nrst", "NR style", "DLSS 5 look: Standard, Natural, Cinematic, or Style 3 (settings.ini).", kNrStyleLabels, 4, edit_nr_style_idx, 180.0f, "None", "None");
                        combo_row("##s_nrpre", "NR model preset", "DLSS 5 model preset 0..3 (settings.ini).", kNrPresetLabels, 4, edit_nr_preset_idx, 160.0f, "None", "None");
                        combo_row("##s_nri", "NR intensity", "Overall strength of Neural Rendering.", kNrPctLabels, 11, edit_nr_int_idx, 160.0f, "None", "None");
                        combo_row("##s_nrst", "NR structure", "Fine detail preservation in Neural Rendering.", kNrPctLabels, 11, edit_nr_str_idx, 160.0f, "None", "None");
                        combo_row("##s_nrt", "NR local tone", "Local tone contrast adjustment.", kNrPctLabels, 11, edit_nr_tone_idx, 160.0f, "None", "None");
                        combo_row("##s_nrsk", "NR skin detail", "Skin structure level for Neural Rendering.", kNrSkinLabels, 6, edit_nr_skin_idx, 160.0f, "None", "None");
                    }
                    combo_row("##s_exp", "Exposure (EV)", "Scene exposure offset in stops (settings.ini).", kExpLabels, 9, edit_exp_idx, 180.0f, "None", "None");
                    toggle_row("s_fw", "Reflex 2 Frame Warp", "Warps camera view to latest aim just before present (settings.ini).", edit_fw_on, "Low", "+0.1 - 0.3 GB");
                    if (edit_fw_on || show_all_search) {
                        combo_row("##s_fwr", "Frame Warp reach", "Max degrees shifted per frame (BWCOMPAT_FRAME_WARP_MAX_DEG).", kFwReachLabels, 6, edit_fw_reach_idx, 180.0f, "Low", "None");
                    }
                    seg_row("s_tex", "Texture detail", "Lower levels save VRAM on streamed textures (BWCOMPAT_TEXTURE_DETAIL).", kTexLabels, 3, edit_tex_idx, 360.0f, "Low", "-0.9 to -1.6 GB");
                    toggle_row("s_aniso", "16x Anisotropic Filtering", "Force crisp 16x anisotropic texture filtering (BWCOMPAT_ANISO_16).", edit_aniso, "Negligible", "Minimal");
                    toggle_row("s_frefl", "Full-Detail Reflections", "Trace RT reflections at full grid detail (BWCOMPAT_FULL_REFLECTIONS).", edit_full_refl, "Moderate", "+0.4 GB");
                    toggle_row("s_slight", "Steady Indirect Light", "Keep more GI history across frames in Native mode (BWCOMPAT_STEADY_INDIRECT_LIGHT).", edit_steady_light, "Low", "Minimal");
                    combo_row("##s_draw", "Draw distance", "Scale object, grass, and LOD distances (BWCOMPAT_DRAW_SCALE).", kDrawLabels, 6, edit_draw_idx, 180.0f, "High", "Moderate");
                    combo_row("##s_crowd", "Pedestrian density", "Ambient pedestrian spawn density (BWCOMPAT_CROWD_DENSITY).", kDensLabels, 8, edit_crowd_idx, 180.0f, "Moderate", "Low");
                    combo_row("##s_traf", "Traffic density", "Road and parked vehicle spawn density (BWCOMPAT_TRAFFIC_DENSITY).", kDensLabels, 8, edit_traffic_idx, 180.0f, "Moderate", "Low");
                    seg_row("s_mb", "Motion blur", "Enable or disable title motion blur (settings.ini).", kTriLabels, 3, edit_mb_idx, 240.0f, "Low", "None");
                    combo_row("##s_mbl", "Motion blur limit", "Maximum blur length in pixels (settings.ini).", kMbLimLabels, 7, edit_mb_lim_idx, 160.0f, "Low", "None");
                    combo_row("##s_mbs", "Motion blur strength", "Scale multiplier on blur length (settings.ini).", kMbScLabels, 7, edit_mb_sc_idx, 160.0f, "Low", "None");
                    combo_row("##s_taa", "Temporal AA", "Title TAA mode (settings.ini).", kTaaLabels, 4, edit_taa_idx, 180.0f, "Low", "None");
                    seg_row("s_taaoff", "Allow TAA off", "Allow disabling TAA completely (BWCOMPAT_ALLOW_TAA_OFF).", kTriLabels, 3, edit_allow_taa_off_idx, 240.0f, "Low", "None");
                    combo_row("##s_scmode", "Title render scale", "Fallback scale when external upscalers are off.", kScaleModeLabels, 8, edit_scale_mode_idx, 180.0f, "High", "Low");
                    seg_row("s_ttess", "Tree tessellation", "Allow tree tessellation on restart (BWCOMPAT_TREE_TESSELLATION_ALLOW).", kTriLabels, 3, edit_tree_tess_idx, 240.0f, "Low", "None");
                    seg_row("s_dof", "Depth of field", "Off disables depth-of-field blur (BWCOMPAT_DEPTH_OF_FIELD).", kTriLabels, 3, edit_dof_idx, 240.0f, "Low", "None");
                    seg_row("s_vig", "Vignette", "Off removes darkened screen corners (BWCOMPAT_VIGNETTE).", kTriLabels, 3, edit_vig_idx, 240.0f, "None", "None");
                    seg_row("s_avig", "Aim vignette", "Off removes vignette while aiming or driving fast (BWCOMPAT_AIM_VIGNETTE).", kTriLabels, 3, edit_aim_vig_idx, 240.0f, "None", "None");
                    seg_row("s_dedg", "Dark edges", "Off removes composite dark edge gradient (BWCOMPAT_DARK_EDGES).", kTriLabels, 3, edit_dark_edges_idx, 240.0f, "None", "None");
                    seg_row("s_haze", "Heat haze", "Off skips heat shimmer distortion (BWCOMPAT_HEAT_HAZE).", kTriLabels, 3, edit_haze_idx, 240.0f, "Low", "None");
                    combo_row("##s_yel", "Yellow filter", "Strength of the warm tint (BWCOMPAT_YELLOW_FILTER).", kYelLabels, 6, edit_yel_idx, 180.0f, "None", "None");
                    toggle_row("s_sfix", "Sharp shadows", "High-resolution sun and nighttime local shadows (BWCOMPAT_SHADOW_FIX).", edit_shadow_fix, "Moderate", "Low");
                    toggle_row("s_afol", "AMD foliage fix", "RDNA 2 foliage outline fix (BWCOMPAT_KILLS_GO_ON=all).", edit_amd_foliage, "Low", "None");
                    (void)row_modified;
                }
                if (show_all_search || settings_sub == SettingsSubTab::kDisplay) {
                    if (is_compat) {
                        combo_row("##s_res", "Resolution", "Output window and backbuffer resolution (BWCOMPAT_RESOLUTION). Custom accepts even WxH in 640..7680 x 360..4320.", kResLabels, 9, edit_res_idx, 250.0f, "High", "+0.6 - 1.5 GB");
                        if (edit_res_idx == 8 && matches_search("Custom resolution", "Even width 640..7680 and height 360..4320 (BWCOMPAT_RESOLUTION).")) {
                            float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                            begin_row("##s_reswh", "Custom resolution", "Even width 640..7680 and height 360..4320 (BWCOMPAT_RESOLUTION).", "High", "+0.6 - 1.5 GB", 340.0f * s, 38.0f * s, cx, cy, ny);
                            ImGui::SetCursorPos(ImVec2(cx, cy));
                            ImGui::PushFont(fonts.body);
                            ImGui::SetNextItemWidth(150.0f * s);
                            if (ImGui::InputInt("##s_resw", &edit_res_w, 2, 20)) {
                                edit_res_w = std::clamp((edit_res_w + 1) & ~1, 640, 7680);
                                edit_res_idx = 8;
                            }
                            ImGui::SameLine(0.0f, 8.0f * s);
                            ImGui::TextUnformatted("x");
                            ImGui::SameLine(0.0f, 8.0f * s);
                            ImGui::SetNextItemWidth(150.0f * s);
                            if (ImGui::InputInt("##s_resh", &edit_res_h, 2, 20)) {
                                edit_res_h = std::clamp((edit_res_h + 1) & ~1, 360, 4320);
                                edit_res_idx = 8;
                            }
                            ImGui::PopFont();
                            track_hover("Custom resolution", "Even width 640..7680 and height 360..4320 (BWCOMPAT_RESOLUTION).", "High", "+0.6 - 1.5 GB");
                            ImGui::SetCursorPos(ImVec2(0.0f, ny));
                            DrawHairlineDivider(row_w, s);
                        }
                        combo_row("##s_display", "Monitor", "Monitor to open the game window on (BWCOMPAT_DISPLAY). Auto picks the primary monitor.", kDisplayLabels, 17, edit_display_idx, 190.0f, "None", "None");
                        seg_row("s_disp", "Display mode", "Borderless fullscreen or movable window (BWCOMPAT_DISPLAY_MODE).", kDispLabels, 3, edit_disp_idx, 320.0f, "None", "None");
                        seg_row("s_vsync", "VSync", "Explicit presentation vertical sync (BWCOMPAT_VSYNC).", kVsyncLabels, 3, edit_vsync_idx, 240.0f, "Low", "None");
                        seg_row("s_tear", "Allow tearing", "Variable refresh / low-latency tearing (BWCOMPAT_NO_TEARING).", kTriLabels, 3, edit_tearing_idx, 240.0f, "None", "None");
                        int_row("##s_fcap", "Frame rate limit", "-1 leaves frame rate uncapped (BWCOMPAT_FRAME_RATE).", edit_frame_cap, -1, 1000);
                        seg_row("s_pace", "Smooth frame pacing", "Keep frames evenly spaced under the cap (BWCOMPAT_SMOOTH_FRAME_PACING).", kTriLabels, 3, edit_pacing_idx, 240.0f, "Low", "None");
                        slider_row("##s_sync", "Sync interval", "0 default, else refreshes per frame with VSync on.", edit_sync_int, 0, 4, edit_sync_int == 0 ? "Auto" : "%d");
                        slider_row("##s_gamma", "Gamma", "-1 default (15 = 2.4). Adjust SDR mid-tone brightness.", edit_gamma, -1, 30, edit_gamma < 0 ? "Auto" : "%d");
                        seg_row("s_hdr", "HDR", "SDR, HDR10, or RenoDX HDR grading (BWCOMPAT_HDR).", kHdrLabels, 3, edit_hdr_idx, 340.0f, "Low", "Low");
                        slider_row("##s_hdrpw", "HUD brightness", "0 default (150 nits) (BWCOMPAT_HDR_PAPER_WHITE).", edit_hdr_pw, 0, 500, edit_hdr_pw == 0 ? "Auto" : "%d nits");
                        slider_row("##s_hdrpk", "Peak brightness", "0 auto; display peak nits (BWCOMPAT_HDR_PEAK_NITS).", edit_hdr_peak, 0, 4000, edit_hdr_peak == 0 ? "Auto" : "%d nits");
                        slider_row("##s_hdrblk", "HDR black level", "-1 default (50). Lower gives deeper blacks.", edit_hdr_black, -1, 100, edit_hdr_black < 0 ? "Auto" : "%d");
                        slider_row("##s_hdrbr", "HDR brightness", "-1 default (50). Overall HDR scene brightness.", edit_hdr_bright, -1, 100, edit_hdr_bright < 0 ? "Auto" : "%d");
                        toggle_row("s_uw", "Ultrawide", "Enable built-in ultrawide aspect ratio patch (BWCOMPAT_ULTRAWIDE).", edit_ultrawide, "Low", "Low");
                        combo_row("##s_hud", "HUD placement", "On screens wider than 16:9, keep the HUD centered or at the screen edges (settings.ini).", kHudLabels, 2, edit_hud_idx, 220.0f, "None", "None");
                        combo_row("##s_f10", "F10 menu style", "In-game F10 menu style: Blackwall Compatibility or Game (settings.ini).", kF10Labels, 2, edit_f10_idx, 250.0f, "None", "None");
                        seg_row("s_ref", "NVIDIA Reflex", "Low-latency mode: Auto, Off, On, or Boost (BWCOMPAT_REFLEX).", kReflexLabels, 4, edit_reflex_idx, 310.0f, "Low", "None");
                        toggle_row("s_pov", "Performance overlay", "Show in-game performance overlay at boot (BWCOMPAT_PERF_OVERLAY).", edit_perf_ov, "Negligible", "None");
                        seg_row("s_palert", "Perf alerts", "Warn when VRAM or shaders slow FPS (F11 dismisses).", kPerfAlertsLabels, 3, edit_perf_alerts_idx, 260.0f, "None", "None");
                        combo_row("##s_pscl", "Overlay size", "Resize F9 performance overlay (BWCOMPAT_PANEL_SCALE).", kPanelScaleLabels, 6, edit_panel_scale_idx, 160.0f, "None", "None");
                        combo_row("##s_pop", "Overlay opacity", "Glass opacity of F9 overlay (BWCOMPAT_PANEL_OPACITY).", kPanelOpLabels, 7, edit_panel_op_idx, 160.0f, "None", "None");
                        combo_row("##s_pcrn", "Overlay position", "Screen corner for F9 panel (BWCOMPAT_PANEL_CORNER).", kPanelCornerLabels, 5, edit_panel_corner_idx, 190.0f, "None", "None");
                        combo_row("##s_ovth", "Overlay theme", "In-game F9/F10 color theme (BWCOMPAT_OVERLAY_THEME).", kOvThemeLabels, 8, edit_ov_theme_idx, 190.0f, "None", "None");
                        toggle_row("s_hban", "Shader progress bar", "Hide compiling pipelines banner (BWCOMPAT_HIDE_PIPELINE_BANNER).", edit_hide_banner, "None", "None");
                    } else {
                        const char* bs[] = {"D3D12", "Vulkan"};
                        seg_row("s_gpu", "Core GPU Backend", "Select D3D12 or Vulkan for Blackwall Core.", bs, 2, edit_gpu_idx, 230.0f);
                        int_row("##s_fcap", "Frame rate limit", "-1 leaves frame rate uncapped (BLACKWALL_FCAP).", edit_frame_cap, -1, 1000);
                    }
                }
                if (is_compat && (show_all_search || settings_sub == SettingsSubTab::kControls)) {
                    seg_row("s_mnk", "Mouse & keyboard", "Off leaves input to controllers alone (BWCOMPAT_MNK).", kTriLabels, 3, edit_mnk_idx, 240.0f, "None", "None");
                    toggle_row("b_naim", "Raw mouse aim", "Direct mouse aim without stick acceleration (bindings.ini).", edit_bindings.native_aim, "None", "None");
                    toggle_row("b_invy", "Invert Y axis", "Invert vertical camera look (bindings.ini).", edit_bindings.invert_y, "None", "None");
                    toggle_row("b_mm", "Mouse cursor in menus", "Click menus and drag the map with the mouse (bindings.ini).", edit_bindings.menu_mouse, "None", "None");
                    toggle_row("b_whl", "Scroll switches weapons", "Scroll wheel cycles weapon wheel (bindings.ini).", edit_bindings.wheel_weapon_switch, "None", "None");
                    seg_row("b_prm", "Button prompts", "On-screen button icon style (bindings.ini).", kPromptLabels, 4, edit_b_prompts_idx, 360.0f, "None", "None");
                    toggle_row("b_act", "Extra PC keys", "Enable dedicated PC action shortcuts (bindings.ini).", edit_bindings.native_actions, "None", "None");
                    toggle_row("b_apl", "Match controller layout", "Sync keyboard keys with in-game pad layout (bindings.ini).", edit_bindings.auto_pad_layout, "None", "None");
                    toggle_row("b_kbd", "Keyboard driving", "PC-style vehicle controls, F5 toggles in game (bindings.ini).", edit_bindings.keyboard_driving, "None", "None");
                    seg_row("b_ac", "Vehicle auto-center", "Camera recenter after mouse stop, F8 toggles (bindings.ini).", kAutoCenterLabels, 3, edit_b_autocenter_idx, 260.0f, "None", "None");
                    combo_row("##b_gas", "Gas ramp", "Gradual keyboard throttle ramp (bindings.ini).", kGasLabels, 6, edit_b_gas_idx, 180.0f, "None", "None");
                    seg_row("b_spr", "Sprint input", "How Sprint key maps to the pad (bindings.ini).", kSprintLabels, 4, edit_b_sprint_idx, 340.0f, "None", "None");
                    toggle_row("b_byaw", "Aircraft bumper yaw", "Use bumpers for aircraft yaw (bindings.ini).", edit_bindings.aircraft_bumper_yaw, "None", "None");
                    toggle_row("b_tkl", "Tenkeyless aircraft layout", "Aircraft layout without numpad (bindings.ini).", edit_bindings.aircraft_tenkeyless, "None", "None");
                    if (DrawGhostPillButton("b_save", Tr("Save Controls (bindings.ini)"), ImVec2(270.0f * s, 38.0f * s), true, s, fonts.small)) {
                        edit_bindings.prompts = kPromptVals[std::clamp(edit_b_prompts_idx, 0, 3)];
                        edit_bindings.vehicle_auto_center = kAutoCenterVals[std::clamp(edit_b_autocenter_idx, 0, 2)];
                        edit_bindings.sprint_mode = kSprintVals[std::clamp(edit_b_sprint_idx, 0, 3)];
                        edit_bindings.gas_rise_ms = std::atoi(kGasVals[std::clamp(edit_b_gas_idx, 0, 5)]);
                        std::string berr;
                        if (lilith::SaveCompatBindings(active_bindings_path(), edit_bindings, berr)) {
                            show_toast(Tr("Controls saved"), kColOk);
                        } else {
                            show_toast(berr, kColFail);
                        }
                    }
                    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                    DrawHairlineDivider(row_w, s);
                    seg_row("s_hp", "Audio output", "Auto, Headphones, or Speakers spatial mode (BWCOMPAT_AUDIO_HEADPHONES).", kHpLabels, 3, edit_hp_idx, 330.0f, "None", "None");
                    slider_row("##s_abuf", "Audio buffer (ms)", "0 auto; higher reduces crackling (BWCOMPAT_AUDIO_BUFFER_MS).", edit_audio_buf, 0, 200, edit_audio_buf == 0 ? "Auto" : "%d ms");
                    seg_row("s_amm", "Audio MMCSS priority", "Use Windows audio scheduling (BWCOMPAT_AUDIO_MMCSS).", kTriLabels, 3, edit_audio_mmcss_idx, 240.0f, "None", "None");
                    seg_row("s_hap", "DualSense haptics", "Toggle DualSense haptic feedback (BWCOMPAT_DS_HAPTICS).", kTriLabels, 3, edit_haptics_idx, 240.0f, "None", "None");
                    seg_row("s_trg", "Adaptive triggers", "Toggle DualSense adaptive triggers (BWCOMPAT_DS_TRIGGERS).", kTriLabels, 3, edit_triggers_idx, 240.0f, "None", "None");
                    combo_row("##s_tstr", "Trigger strength", "Adaptive trigger resistance (BWCOMPAT_DS_TRIGGER_STRENGTH).", kTrigStrLabels, 5, edit_ds_trig_str_idx, 180.0f, "None", "None");
                    seg_row("s_trmb", "Trigger rumble", "Rumble routed to triggers (BWCOMPAT_DS_TRIGGER_RUMBLE).", kTriLabels, 3, edit_ds_trig_rumb_idx, 240.0f, "None", "None");
                    seg_row("s_dsdl", "PlayStation SDL input", "Force SDL backend for DualSense (BWCOMPAT_DS_SDL).", kTriLabels, 3, edit_ds_sdl_idx, 240.0f, "None", "None");
                    seg_row("s_tp", "DualSense touchpad", "Toggle DualSense touchpad input (BWCOMPAT_DS_TOUCHPAD).", kTriLabels, 3, edit_touchpad_idx, 240.0f, "None", "None");
                    combo_row("##s_dspk", "DualSense speaker", "What plays on the controller speaker (BWCOMPAT_DS_SPEAKER).", kSpeakerLabels, 4, edit_ds_speaker_idx, 220.0f, "None", "None");
                    seg_row("s_btsp", "Bluetooth speaker", "Allow DualSense speaker over BT (BWCOMPAT_DS_BT_SPEAKER).", kTriLabels, 3, edit_ds_bt_spk_idx, 240.0f, "None", "None");
                    seg_row("s_prad", "Police radio speaker", "Route police radio to DualSense (BWCOMPAT_DS_POLICE_RADIO).", kTriLabels, 3, edit_ds_radio_idx, 240.0f, "None", "None");
                    slider_row("##s_dsgn", "Speaker gain (dB)", "Controller speaker volume gain (BWCOMPAT_DS_SPEAKER_GAIN_DB).", edit_ds_gain, -12, 12, "%+d dB");
                    seg_row("s_dsl", "DualSense lightbar", "Controller lightbar mode (BWCOMPAT_DS_LIGHTBAR).", kLedLabels, 3, edit_ds_lightbar_idx, 270.0f, "None", "None");
                    seg_row("s_dsf", "DualSense PS5 feel", "PS5-style rumble curve and R2 feel (BWCOMPAT_DS_PS5_FEEL).", kTriLabels, 3, edit_ds_feel_idx, 240.0f, "None", "None");
                    seg_row("s_xled", "Xbox controller LED", "Xbox controller LED mode (BWCOMPAT_XBOX_LED).", kLedLabels, 3, edit_xbox_led_idx, 270.0f, "None", "None");
                }
                if (is_compat && (show_all_search || settings_sub == SettingsSubTab::kGame)) {
                    const char* rs[] = {"Auto", "Translated", "Native"};
                    seg_row("s_cr", "Compatibility Mode", "Auto, Translated (classic), or Native PC runtime (BWCOMPAT_ENGINE).", rs, 3, edit_compat_renderer_idx, 330.0f, "High", "Moderate");
                    combo_row("##s_lang", "Game language", "Override the game locale (BWCOMPAT_GAME_LANGUAGE).", kLangLabels, 14, edit_lang_idx, 230.0f, "None", "None");
                    toggle_row("s_fp", "First-person camera", "Start in first-person camera mode (BWCOMPAT_FIRST_PERSON).", edit_fp, "None", "None");
                    slider_row("##s_fpfov", "First-person FOV", "0 uses game default; horizontal FOV at 16:9 (70..120).", edit_fp_fov, 0, 120, edit_fp_fov < 70 ? "Auto" : "%d deg");
                    seg_row("s_rain", "Rain fix", "Override launcher rain rendering fix (BWCOMPAT_RAIN_FIX).", kTriLabels, 3, edit_rain_idx, 240.0f, "Low", "None");
                    seg_row("s_wfix", "Weather fix", "Enable or disable dynamic weather fix (BWCOMPAT_WEATHER_FIX).", kTriLabels, 3, edit_weather_idx, 240.0f, "Low", "None");
                    seg_row("s_ach", "Achievements", "Track unlocked achievements locally (BWCOMPAT_ACHIEVEMENTS).", kTriLabels, 3, edit_ach_idx, 240.0f, "None", "None");
                    seg_row("s_acht", "Achievement toasts", "Show popup notice when unlocking (BWCOMPAT_ACHIEVEMENT_TOASTS).", kTriLabels, 3, edit_ach_toast_idx, 240.0f, "None", "None");
                }
                if (show_all_search || settings_sub == SettingsSubTab::kLauncher) {
                    if (matches_search("Language", "Launcher interface language (16 languages + Auto).")) {
                        std::vector<const char*> loc_names;
                        loc_names.reserve(kLocales.size());
                        for (const auto& l : kLocales) loc_names.push_back(l.display_name);
                        if (combo_row("##s_uilang", "Language", "Launcher interface language (16 languages + Auto).",
                                      loc_names.data(), static_cast<int>(loc_names.size()), edit_lang_ui_idx, 270.0f, "None", "None")) {
                            const char* code = kLocales[std::clamp(edit_lang_ui_idx, 0, static_cast<int>(kLocales.size()) - 1)].code;
                            lilith::i18n::SetLanguage(code);
                            fonts = RebuildFonts(io, renderer, layout_scale, pixel_density, true);
                            lilith::LauncherConfig cand = cfg;
                            cand.launcher_language = code;
                            save_candidate(std::move(cand), "Language updated");
                        }
                    }
                    if (matches_search("Update channel", "Stable uses full releases; Nightly opts into prerelease builds.")) {
                        const char* ch_labels[] = {"Stable", "Nightly"};
                        int ch_idx = cfg.update_channel == "nightly" ? 1 : 0;
                        if (combo_row("##s_uchan", "Update channel",
                                      "Stable uses full releases; Nightly opts into prerelease builds.",
                                      ch_labels, 2, ch_idx, 250.0f, "None", "None")) {
                            lilith::LauncherConfig cand = cfg;
                            cand.update_channel = ch_idx == 1 ? "nightly" : "stable";
                            if (save_candidate(std::move(cand), "Update channel updated")) sync_editors_from_cfg();
                        }
                    }
                    if (matches_search("Updates", "Signed launcher updates and rollback to the previous version.")) {
                        DrawSettingRowHeader(Tr("Launcher updates"),
                                             Tr("Signed manifests only; previous version is kept for rollback."),
                                             row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                        if (DrawGhostPillButton("s_upd_check", update_checking ? Tr("Checking...") : Tr("Check for updates"),
                                                ImVec2(200.0f * s, 40.0f * s), false, s, fonts.small)) {
                            start_update_check();
                        }
                        if (update_res.ok && update_res.update_available) {
                            ImGui::SameLine(0.0f, 10.0f * s);
                            if (DrawGhostPillButton("s_upd_install",
                                                    update_apply_running ? Tr("Installing...") : Tr("Install update"),
                                                    ImVec2(180.0f * s, 40.0f * s), true, s, fonts.small)) {
                                start_apply_update();
                            }
                        }
                        const std::filesystem::path latest_backup = lilith::LatestUpdateBackup(updates_backup_root());
                        if (!latest_backup.empty()) {
                            ImGui::SameLine(0.0f, 10.0f * s);
                            if (DrawGhostPillButton("s_upd_rollback",
                                                    update_rollback_running ? Tr("Restoring...") : Tr("Roll back previous version"),
                                                    ImVec2(230.0f * s, 40.0f * s), false, s, fonts.small)) {
                                start_rollback_update();
                            }
                        }
                        ImGui::PushFont(fonts.small);
                        if (update_res.ok && update_res.update_available) {
                            ImGui::TextColored(Rgba(kColInfo), "%s: %s (%s)", Tr("Update available"),
                                               update_res.latest_version.c_str(), lilith::UpdateChannelName(
                                                   lilith::ParseUpdateChannelOrDefault(cfg.update_channel)));
                        }
                        {
                            std::lock_guard<std::mutex> lock(update_op_mutex);
                            if (!update_apply_res.error.empty()) {
                                ImGui::PushTextWrapPos(row_w);
                                ImGui::TextColored(Rgba(kColFail), "%s", update_apply_res.error.c_str());
                                ImGui::PopTextWrapPos();
                            }
                            if (!update_rollback_error.empty()) {
                                ImGui::PushTextWrapPos(row_w);
                                ImGui::TextColored(Rgba(kColFail), "%s", update_rollback_error.c_str());
                                ImGui::PopTextWrapPos();
                            }
                        }
                        ImGui::PopFont();
                        ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                        DrawHairlineDivider(row_w, s);
                    }
                    if (matches_search("Profile folder", cfg.data_root.c_str())) {
                        DrawSettingRowHeader(Tr("Profile folder"),
                                             cfg.data_root.empty() ? Tr("Not configured yet.") : cfg.data_root.c_str(),
                                             row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                        const bool using_portable_dir = (!cfg.data_root.empty() && cfg.data_root == portable_data_dir.string());
                        if (DrawGhostPillButton("s_prof_port", Tr("Use Launcher Folder"), ImVec2(228.0f * s, 40.0f * s), using_portable_dir, s, fonts.small)) {
                            std::string perr;
                            if (!apply_profile_location(0, "", perr)) {
                                inline_error_banner = perr;
                                show_toast(perr, kColFail);
                            }
                        }
                        ImGui::SameLine(0.0f, 10.0f * s);
                        if (DrawGhostPillButton("s_prof_setup", Tr("Change Folder..."), ImVec2(190.0f * s, 40.0f * s), false, s, fonts.small)) {
                            setup_error.clear();
                            setup_from_settings = true;
                            show_setup_screen = true;
                        }
                        ImGui::SameLine(0.0f, 10.0f * s);
                        if (DrawGhostPillButton("s_prof_imp", Tr("Import..."), ImVec2(138.0f * s, 40.0f * s), false, s, fonts.small)) {
                            SDL_ShowOpenFolderDialog(OnFolderDialogResult, &import_dialog, window, nullptr, false);
                        }
                        ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                        DrawHairlineDivider(row_w, s);
                    }
                    if (matches_search("Game folder", cfg.package_dir.c_str())) {
                        float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                        begin_row("s_game_folder", "Game folder", cfg.package_dir.empty() ? "No package selected yet." : cfg.package_dir.c_str(), "None", "None", 154.0f * s, 40.0f * s, cx, cy, ny);
                        ImGui::SetCursorPos(ImVec2(cx, cy));
                        if (DrawGhostPillButton("s_browse", Tr("Browse..."), ImVec2(154.0f * s, 40.0f * s), false, s, fonts.small)) {
                            SDL_ShowOpenFolderDialog(OnFolderDialogResult, &folder_dialog, window,
                                                     cfg.package_dir.empty() ? nullptr : cfg.package_dir.c_str(), false);
                        }
                        ImGui::SetCursorPos(ImVec2(0.0f, ny));
                        DrawHairlineDivider(row_w, s);
                    }
                    if (is_compat && matches_search("Compatibility Title Exe", edit_compat_exe)) {
                        DrawSettingRowHeader(Tr("Compatibility Title Exe"), Tr("Direct path to the game executable for bwcompat run."), row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                        ImGui::SetNextItemWidth(row_w);
                        ImGui::InputText("##s_cexe", edit_compat_exe, sizeof(edit_compat_exe));
                        ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                        DrawHairlineDivider(row_w, s);
                    }
                    if (!is_compat && matches_search("Save Root (optional)", edit_save_root)) {
                        DrawSettingRowHeader(Tr("Save Root (optional)"), Tr("Override default save folder location (BLACKWALL_SAVE_ROOT)."), row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                        ImGui::SetNextItemWidth(row_w);
                        ImGui::InputText("##s_save", edit_save_root, sizeof(edit_save_root));
                        ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                        DrawHairlineDivider(row_w, s);
                    }
                    combo_row("##s_uiscl", "Interface size", "Scale launcher UI text and spacing.", kUiScaleLabels, 6, edit_ui_scale_idx, 160.0f, "None", "None");
                    toggle_row("s_amin", "Minimize while playing", "Minimize launcher during gameplay and restore on exit.", edit_auto_min, "None", "None");
                    toggle_row("s_rwin", "Remember window state", "Save launcher window size and maximized state.", edit_rem_win, "None", "None");
                    toggle_row("s_ptshow", "Show playtime", "Show tracked playtime in the launcher. Tracking stays on when hidden.", edit_show_playtime, "None", "None");
                    if (edit_show_playtime && matches_search("Total playtime", "Reset")) {
                        const std::uint64_t mins = total_playtime_s / 60ULL;
                        char pt_txt[64];
                        std::snprintf(pt_txt, sizeof(pt_txt), "%lluh %llum",
                                      static_cast<unsigned long long>(mins / 60ULL),
                                      static_cast<unsigned long long>(mins % 60ULL));
                        float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                        begin_row("s_ptime", "Total playtime", pt_txt, "None", "None", 140.0f * s, 38.0f * s, cx, cy, ny);
                        ImGui::SetCursorPos(ImVec2(cx, cy));
                        if (DrawGhostPillButton("s_pt_rst", Tr("Reset"), ImVec2(140.0f * s, 38.0f * s), false, s, fonts.small)) {
                            lilith::ResetPlaytimeSeconds(cfg.data_root);
                            total_playtime_s = 0;
                            show_toast(Tr("Playtime reset"), kColOk);
                        }
                        ImGui::SetCursorPos(ImVec2(0.0f, ny));
                        DrawHairlineDivider(row_w, s);
                    }
                    if (matches_search("Desktop shortcut", "Blackwall Launcher")) {
                        DrawSettingRowHeader(Tr("Desktop shortcut"), Tr("Create a quick-launch shortcut on your Desktop."), row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                        if (DrawGhostPillButton("s_sc_add", Tr("Create shortcut"), ImVec2(190.0f * s, 38.0f * s), false, s, fonts.small)) {
                            std::string smsg;
                            const bool ok = lilith::CreateLauncherDesktopShortcut(
                                std::filesystem::path(argc > 0 ? argv[0] : "lilith-launcher.exe"), smsg);
                            show_toast(smsg, ok ? kColOk : kColFail);
                        }
                        ImGui::SameLine(0.0f, 10.0f * s);
                        if (DrawGhostPillButton("s_sc_rm", Tr("Remove shortcut"), ImVec2(190.0f * s, 38.0f * s), false, s, fonts.small)) {
                            std::string smsg;
                            const bool ok = lilith::RemoveLauncherDesktopShortcut(smsg);
                            show_toast(smsg, ok ? kColOk : kColFail);
                        }
                        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                        DrawHairlineDivider(row_w, s);
                    }
                    if (is_compat) {
                        path_picker_row("b_fsr", "##in_fsr", "FSR runtime folder (BWCOMPAT_FSR_PATH)", edit_fsr_path, sizeof(edit_fsr_path), &fsr_dialog);
                        path_picker_row("b_xess", "##in_xess", "XeSS runtime folder (BWCOMPAT_XESS_PATH)", edit_xess_path, sizeof(edit_xess_path), &xess_dialog);
                        path_picker_row("b_dlss", "##in_dlss", "DLSS runtime folder (BWCOMPAT_DLSS_PATH)", edit_dlss_path, sizeof(edit_dlss_path), &dlss_dialog);
                        path_picker_row("b_srep", "##in_srep", "Shader replacements folder (BWCOMPAT_SHADER_REPLACE)", edit_shader_replace, sizeof(edit_shader_replace), &shader_replace_dialog);
                        DrawSettingRowHeader(Tr("MFG unlocker DLL (BWCOMPAT_MFG_UNLOCKER)"), edit_mfg_unlocker[0] ? edit_mfg_unlocker : Tr("Auto (default)"), row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                        ImGui::SetNextItemWidth(row_w);
                        ImGui::InputText("##in_mfg", edit_mfg_unlocker, sizeof(edit_mfg_unlocker));
                        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                        DrawHairlineDivider(row_w, s);
                        DrawSettingRowHeader(Tr("Custom bindings.ini (BWCOMPAT_MNK_BINDINGS)"), edit_bindings_path[0] ? edit_bindings_path : Tr("Auto (default)"), row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                        ImGui::SetNextItemWidth(row_w);
                        ImGui::InputText("##in_bind", edit_bindings_path, sizeof(edit_bindings_path));
                        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                        DrawHairlineDivider(row_w, s);
                    }
                }
                if (show_all_search || settings_sub == SettingsSubTab::kAdvanced) {
                    int_row("##s_pw", "Pipeline workers", "0 chooses an automatic thread count.", edit_pipeline_workers, 0, 128);
                    int_row("##s_stcap", "Shader warm-up threads", "Worker thread cap for prepare-shaders; 0 uses every CPU.", edit_shader_cap, 0, 64);
                    toggle_row("s_squiet", "Quiet background warm-up", "Idle priority with EcoQoS power throttling while shaders prepare.", edit_shader_quiet, "None", "None");
                    if (is_compat) {
                        seg_row("s_prep", "Shader preparation", "Offline preparation depth (prepare-shaders --prepare-mode).", kPrepModeLabels, 3, edit_prep_mode_idx, 280.0f, "Low", "None");
                        slider_row("##s_subw", "Rendering threads", "0 auto; CPU threads preparing frames (BWCOMPAT_SUBRENDER_WORKERS).", edit_subrender, 0, 8, edit_subrender == 0 ? "Auto" : "%d");
                        seg_row("s_lazyp", "Lazy pipelines", "Compile pipelines on demand (faster boot, more stutter).", kTriLabels, 3, edit_lazy_pipe_idx, 240.0f, "Low", "None");
                        seg_row("s_async", "Async compute", "Run compute work asynchronously where supported (BWCOMPAT_ASYNC_COMPUTE).", kTriLabels, 3, edit_async_idx, 240.0f, "Moderate", "None");
                        toggle_row("s_lp", "Large pages", "Request OS large pages for guest memory (BWCOMPAT_LARGE_PAGES).", edit_large_pages, "Low", "None");
                        seg_row("s_gpuup", "ReBAR / GPU upload", "Use GPU upload heaps when Resizable BAR and Above 4G Decoding are enabled (BWCOMPAT_PC_RENDER_GPU_UPLOAD).", kGpuUploadLabels, 2, edit_gpu_upload_idx, 260.0f, "Moderate", "None");
                        seg_row("s_dred", "GPU crash diagnostics", "Record D3D12 DRED breadcrumbs on GPU crash (BWCOMPAT_D3D12_DRED).", kDredLabels, 3, edit_dred_idx, 270.0f, "Low", "None");
                        toggle_row("s_nomod", "Disable all mods", "Boot without loading any mods (BWCOMPAT_NO_MODS).", edit_no_mods, "None", "None");
                        DrawSettingRowHeader(Tr("Texture mip bias (BWCOMPAT_MIP_BIAS)"), Tr("Negative values (-0.5) sharpen textures; empty uses default."), row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                        ImGui::SetNextItemWidth(220.0f * s);
                        ImGui::InputText("##s_mipb", edit_mip_bias, sizeof(edit_mip_bias));
                        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                        DrawHairlineDivider(row_w, s);
                        int_row("##s_cachegb", "Shader cache limit (GB)", "0 disables limit (BWCOMPAT_CACHE_MAX_GB).", edit_cache_gb, 0, 200);
                        int_row("##s_strb", "Stream budget (MB)", "0 uses console default (--stream-budget).", edit_stream_mb, 0, 65536);
                        int_row("##s_cardb", "Card budget (MB)", "0 uses system VRAM (--card-budget).", edit_card_mb, 0, 65536);
                        int_row("##s_kmips", "Kept mips (MB)", "0 uses runtime default (BWCOMPAT_KEPT_MIPS_MB).", edit_kept_mips, 0, 16384);
                        int_row("##s_dsgb", "DirectStorage cache (GB)", "0 uses default (BWCOMPAT_DSTORAGE_CACHE_GB).", edit_dstorage_gb, 0, 200);
                        DrawSettingRowHeader(Tr("Custom environment variables"), Tr("Extra BWCOMPAT_* pairs separated by semicolons."), row_w, fonts, s);
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                        ImGui::SetNextItemWidth(row_w);
                        ImGui::InputTextWithHint("##s_cenv", "BWCOMPAT_FOO=1;BWCOMPAT_BAR=2", edit_custom_env, sizeof(edit_custom_env));
                        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                        DrawHairlineDivider(row_w, s);

                        // Collapsible Engine Overrides ([untested] settings.ini keys).
                        if (DrawGhostPillButton("s_eng_ov_btn",
                                                show_engine_overrides ? Tr("Hide Engine Overrides") : Tr("Show Engine Overrides"),
                                                ImVec2(240.0f * s, 38.0f * s), show_engine_overrides, s, fonts.small)) {
                            show_engine_overrides = !show_engine_overrides;
                        }
                        if (show_engine_overrides) {
                            static const char* const kOvKeys[] = {
                                "directional_shadow_quality", "global_illumination_quality", "lighting_quality",
                                "local_shadow_quality", "mirror_quality", "particle_quality", "reflection_quality",
                                "subsurface_scatter_quality", "tessellation", "texture_quality", "volumetrics_quality",
                                "water_quality", "bvh_quality", "tree_quality", "rt_directional_shadows",
                                "rt_local_shadows", "shadow_soft_shadows", "water_lighting_quality",
                                "water_simulation_quality", "water_tessellation_quality", "timecycle_quality",
                            };
                            ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                            for (const char* okey : kOvKeys) {
                                std::string cur_v = "default";
                                for (const auto& [ek, ev] : cfg.compat_engine_overrides) {
                                    if (ek == okey) { cur_v = ev; break; }
                                }
                                int oidx = index_of(kQualityOvVals, 5, cur_v);
                                char cid[96];
                                std::snprintf(cid, sizeof(cid), "##ov_%s", okey);
                                if (combo_row(cid, okey, "Engine override written to settings.ini [untested].",
                                              kQualityOvLabels, 5, oidx, 180.0f, "Varies", "Varies")) {
                                    const std::string new_v = kQualityOvVals[std::clamp(oidx, 0, 4)];
                                    auto& vec = cfg.compat_engine_overrides;
                                    vec.erase(std::remove_if(vec.begin(), vec.end(),
                                                             [&](const auto& kv) { return kv.first == okey; }),
                                              vec.end());
                                    if (new_v != "default") vec.emplace_back(okey, new_v);
                                }
                            }
                        }
                    } else {
                        toggle_row("s_sm", "Safe Mode", "Launch with conservative runtime settings.", cfg.safe_mode);
                        toggle_row("s_asr", "Auto-Retry Safe Mode", "Automatically retry once in Safe Mode after a crash exit.", cfg.auto_safe_mode_retry);
                    }
                }

                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();

                // Right live Inspector panel (VRAM meter + hovered option details + View changes + Reset + Save).
                ImGui::SetCursorScreenPos(ImVec2(cols_start.x + left_w + 32.0f * s, cols_start.y));
                ImGui::BeginGroup();

                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141DFFU, 0.92f));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
                const float vcard_h = vram_expanded ? (82.0f + static_cast<float>(vram_br.segments.size()) * 20.0f) * s : 72.0f * s;
                ImGui::BeginChild("VramCard", ImVec2(right_w, vcard_h), ImGuiChildFlags_Borders);
                {
                    const ImVec2 vc0 = ImGui::GetWindowPos();
                    ImDrawList* vdl = ImGui::GetWindowDrawList();
                    ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
                    if (ImGui::InvisibleButton("vram_expand_hit", ImVec2(right_w, 68.0f * s))) {
                        vram_expanded = !vram_expanded;
                    }
                    ImGui::PushFont(fonts.small);
                    vdl->AddText(ImVec2(vc0.x + 18.0f * s, vc0.y + 14.0f * s), Col(kColWhite),
                                 vram_expanded ? Tr("VRAM Breakdown") : Tr("VRAM"));
                    char vtxt[64];
                    const double cap_gb = vram_br.budget_gb > 0.5 ? vram_br.budget_gb : (total_vram > 1.0 ? total_vram : 12.0);
                    std::snprintf(vtxt, sizeof(vtxt), "%.1f / %.1f GB", est_vram, cap_gb);
                    const ImVec2 vsz = ImGui::CalcTextSize(vtxt);
                    vdl->AddText(ImVec2(vc0.x + right_w - 18.0f * s - vsz.x, vc0.y + 14.0f * s),
                                 Col(over_vram ? kColWarn : kColTextSub), vtxt);
                    const float bar_x = vc0.x + 18.0f * s;
                    const float bar_w = right_w - 36.0f * s;
                    const float bar_y = vc0.y + 44.0f * s;
                    vdl->AddRectFilled(ImVec2(bar_x, bar_y), ImVec2(bar_x + bar_w, bar_y + 8.0f * s), Col(0xFFFFFF18U), 4.0f * s);
                    const float fill_frac = std::clamp(static_cast<float>(est_vram / cap_gb), 0.05f, 1.0f);
                    vdl->AddRectFilled(ImVec2(bar_x, bar_y), ImVec2(bar_x + bar_w * fill_frac, bar_y + 8.0f * s),
                                       Col(over_vram ? kColWarn : kColCrimsonHot), 4.0f * s);
                    if (vram_expanded) {
                        float sy = vc0.y + 66.0f * s;
                        for (const auto& seg : vram_br.segments) {
                            char sv[32];
                            std::snprintf(sv, sizeof(sv), "%+.2f GB", seg.gb);
                            const ImVec2 ssz = ImGui::CalcTextSize(sv);
                            vdl->AddText(ImVec2(vc0.x + 18.0f * s, sy), Col(kColTextMuted), Tr(seg.label.c_str()));
                            vdl->AddText(ImVec2(vc0.x + right_w - 18.0f * s - ssz.x, sy),
                                         Col(seg.gb < 0.0 ? kColOk : kColWhite), sv);
                            sy += 20.0f * s;
                        }
                    }
                    ImGui::PopFont();
                }
                ImGui::EndChild();
                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));

                ImGui::BeginChild("InspCard", ImVec2(right_w, 214.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                ImGui::BeginGroup();
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr(insp_title.c_str()));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                ImGui::PushFont(fonts.small);
                ImGui::PushTextWrapPos(right_w - 22.0f * s);
                ImGui::TextColored(Rgba(kColTextSub), "%s", Tr(insp_desc.c_str()));
                ImGui::PopTextWrapPos();
                ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("FPS impact"));
                ImGui::SameLine(right_w - 138.0f * s);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr(insp_fps.c_str()));
                ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("VRAM usage"));
                ImGui::SameLine(right_w - 138.0f * s);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr(insp_vram.c_str()));
                ImGui::PopFont();
                ImGui::EndGroup();
                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();

                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                const int changed_n = lilith::CountNonDefaultCompatSettings(cfg);
                char chg_lbl[64];
                std::snprintf(chg_lbl, sizeof(chg_lbl), "%s (%d)", Tr("View changes"), changed_n);
                if (DrawGhostPillButton("s_view_chg", chg_lbl, ImVec2(174.0f * s, 38.0f * s), false, s, fonts.small)) {
                    show_changes_popup = true;
                }
                ImGui::SameLine(0.0f, 8.0f * s);
                if (DrawGhostPillButton("s_rst_sec", Tr("Reset section"), ImVec2(158.0f * s, 38.0f * s), false, s, fonts.small)) {
                    show_reset_confirm = true;
                }
                if (show_reset_confirm) {
                    ImGui::OpenPopup("reset_confirm_modal");
                    show_reset_confirm = false;
                }
                if (ImGui::BeginPopupModal("reset_confirm_modal", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::PushFont(fonts.body);
                    ImGui::Text("%s", Tr("Reset current section to defaults?"));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                    if (ImGui::Button(Tr("Reset"), ImVec2(120.0f * s, 34.0f * s))) {
                        lilith::LauncherConfig cand = cfg;
                        lilith::LauncherConfig def;
                        if (settings_sub == SettingsSubTab::kGraphics) {
                            lilith::ApplyCompatibilityPreset(cand, "default");
                        } else if (settings_sub == SettingsSubTab::kDisplay) {
                            cand.compat_resolution = def.compat_resolution;
                            cand.compat_display = def.compat_display;
                            cand.compat_hud_placement = def.compat_hud_placement;
                            cand.compat_f10_style = def.compat_f10_style;
                            cand.compat_display_mode = def.compat_display_mode;
                            cand.compat_vsync = def.compat_vsync;
                            cand.compat_allow_tearing = def.compat_allow_tearing;
                            cand.compat_smooth_frame_pacing = def.compat_smooth_frame_pacing;
                            cand.compat_hdr = def.compat_hdr;
                            cand.compat_hdr_paper_white = def.compat_hdr_paper_white;
                            cand.compat_hdr_peak_nits = def.compat_hdr_peak_nits;
                            cand.compat_hdr_black_level = def.compat_hdr_black_level;
                            cand.compat_hdr_brightness = def.compat_hdr_brightness;
                            cand.compat_gamma = def.compat_gamma;
                            cand.compat_ultrawide = def.compat_ultrawide;
                            cand.compat_perf_overlay = def.compat_perf_overlay;
                            cand.compat_perf_alerts = def.compat_perf_alerts;
                            cand.compat_panel_scale = def.compat_panel_scale;
                            cand.compat_panel_opacity = def.compat_panel_opacity;
                            cand.compat_panel_corner = def.compat_panel_corner;
                            cand.compat_overlay_theme = def.compat_overlay_theme;
                            cand.compat_hide_pipeline_banner = def.compat_hide_pipeline_banner;
                            cand.frame_cap = def.frame_cap;
                        } else if (settings_sub == SettingsSubTab::kControls) {
                            cand.compat_mnk = def.compat_mnk;
                            cand.compat_audio_headphones = def.compat_audio_headphones;
                            cand.compat_audio_buffer_ms = def.compat_audio_buffer_ms;
                            cand.compat_audio_mmcss = def.compat_audio_mmcss;
                            cand.compat_ds_haptics = def.compat_ds_haptics;
                            cand.compat_ds_triggers = def.compat_ds_triggers;
                            cand.compat_ds_trigger_strength = def.compat_ds_trigger_strength;
                            cand.compat_ds_trigger_rumble = def.compat_ds_trigger_rumble;
                            cand.compat_ds_sdl = def.compat_ds_sdl;
                            cand.compat_ds_touchpad = def.compat_ds_touchpad;
                            cand.compat_ds_speaker = def.compat_ds_speaker;
                            cand.compat_ds_bt_speaker = def.compat_ds_bt_speaker;
                            cand.compat_ds_police_radio = def.compat_ds_police_radio;
                            cand.compat_ds_speaker_gain_db = def.compat_ds_speaker_gain_db;
                            cand.compat_ds_lightbar = def.compat_ds_lightbar;
                            cand.compat_ds_ps5_feel = def.compat_ds_ps5_feel;
                            cand.compat_xbox_led = def.compat_xbox_led;
                        } else if (settings_sub == SettingsSubTab::kGame) {
                            cand.compat_game_language = def.compat_game_language;
                            cand.compat_first_person = def.compat_first_person;
                            cand.compat_first_person_fov = def.compat_first_person_fov;
                            cand.compat_rain_fix = def.compat_rain_fix;
                            cand.compat_weather_fix = def.compat_weather_fix;
                            cand.compat_achievements = def.compat_achievements;
                            cand.compat_achievement_toasts = def.compat_achievement_toasts;
                        } else if (settings_sub == SettingsSubTab::kAdvanced) {
                            cand.compat_prepare_mode = def.compat_prepare_mode;
                            cand.compat_subrender_workers = def.compat_subrender_workers;
                            cand.compat_lazy_pipelines = def.compat_lazy_pipelines;
                            cand.compat_async_compute = def.compat_async_compute;
                            cand.compat_large_pages = def.compat_large_pages;
                            cand.compat_gpu_upload = def.compat_gpu_upload;
                            cand.compat_dred = def.compat_dred;
                            cand.compat_no_mods = def.compat_no_mods;
                            cand.compat_mip_bias = def.compat_mip_bias;
                            cand.compat_custom_env = def.compat_custom_env;
                            cand.compat_engine_overrides.clear();
                        }
                        if (save_candidate(std::move(cand), "Section reset to defaults")) sync_editors_from_cfg();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button(Tr("Cancel"), ImVec2(120.0f * s, 34.0f * s))) {
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                if (show_changes_popup) {
                    ImGui::OpenPopup("changes_modal");
                    show_changes_popup = false;
                }
                if (ImGui::BeginPopup("changes_modal")) {
                    const lilith::LauncherConfig def;
                    ImGui::PushFont(fonts.body_bold);
                    ImGui::TextColored(Rgba(kColWhite), "%s (%d)", Tr("View changes"), changed_n);
                    ImGui::PopFont();
                    ImGui::Separator();
                    ImGui::BeginChild("changes_scroll", ImVec2(480.0f * s, 280.0f * s), ImGuiChildFlags_None);
                    ImGui::PushFont(fonts.small);
                    int shown = 0;
                    auto diff_str = [&](const char* label, const std::string& cur, const std::string& base) {
                        if (cur != base) {
                            ImGui::TextColored(Rgba(kColTextMuted), "%s:", label);
                            ImGui::SameLine(200.0f * s);
                            ImGui::TextColored(Rgba(kColWhite), "%s -> %s",
                                               base.empty() ? "(empty)" : base.c_str(),
                                               cur.empty() ? "(empty)" : cur.c_str());
                            ++shown;
                        }
                    };
                    auto diff_bool = [&](const char* label, bool cur, bool base) {
                        if (cur != base) {
                            diff_str(label, cur ? "on" : "off", base ? "on" : "off");
                        }
                    };
                    auto diff_int = [&](const char* label, int cur, int base) {
                        if (cur != base) {
                            diff_str(label, std::to_string(cur), std::to_string(base));
                        }
                    };
                    diff_str("Console", cfg.compat_console, def.compat_console);
                    diff_str("Mode", cfg.compat_renderer, def.compat_renderer);
                    diff_str("Resolution", cfg.compat_resolution, def.compat_resolution);
                    diff_str("Monitor", cfg.compat_display, def.compat_display);
                    diff_str("Display mode", cfg.compat_display_mode, def.compat_display_mode);
                    diff_str("HUD placement", cfg.compat_hud_placement, def.compat_hud_placement);
                    diff_str("F10 style", cfg.compat_f10_style, def.compat_f10_style);
                    diff_str("VSync", cfg.compat_vsync, def.compat_vsync);
                    diff_str("Allow tearing", cfg.compat_allow_tearing, def.compat_allow_tearing);
                    diff_str("HDR", cfg.compat_hdr, def.compat_hdr);
                    diff_int("HDR paper white", cfg.compat_hdr_paper_white, def.compat_hdr_paper_white);
                    diff_int("HDR peak nits", cfg.compat_hdr_peak_nits, def.compat_hdr_peak_nits);
                    diff_int("HDR black level", cfg.compat_hdr_black_level, def.compat_hdr_black_level);
                    diff_int("HDR brightness", cfg.compat_hdr_brightness, def.compat_hdr_brightness);
                    diff_int("Gamma", cfg.compat_gamma, def.compat_gamma);
                    diff_str("Smooth pacing", cfg.compat_smooth_frame_pacing, def.compat_smooth_frame_pacing);
                    diff_str("Perf alerts", cfg.compat_perf_alerts, def.compat_perf_alerts);
                    diff_str("Panel scale", cfg.compat_panel_scale, def.compat_panel_scale);
                    diff_str("Panel opacity", cfg.compat_panel_opacity, def.compat_panel_opacity);
                    diff_str("Panel corner", cfg.compat_panel_corner, def.compat_panel_corner);
                    diff_str("Overlay theme", cfg.compat_overlay_theme, def.compat_overlay_theme);
                    diff_bool("Ultrawide", cfg.compat_ultrawide, def.compat_ultrawide);
                    diff_bool("Hide banner", cfg.compat_hide_pipeline_banner, def.compat_hide_pipeline_banner);
                    diff_bool("Perf overlay", cfg.compat_perf_overlay, def.compat_perf_overlay);
                    diff_str("Game language", cfg.compat_game_language, def.compat_game_language);
                    diff_str("Upscaling", cfg.compat_upscaler, def.compat_upscaler);
                    diff_str("Upscaling mode", cfg.compat_upscaler_mode, def.compat_upscaler_mode);
                    diff_str("RR mode", cfg.compat_rr_mode, def.compat_rr_mode);
                    diff_str("DLSS preset", cfg.compat_dlss_preset, def.compat_dlss_preset);
                    diff_str("RR preset", cfg.compat_rr_preset, def.compat_rr_preset);
                    diff_str("INT8 DLSS", cfg.compat_dlss_int8, def.compat_dlss_int8);
                    diff_str("INT8 FG engine", cfg.compat_dlss_int8_fg_engine, def.compat_dlss_int8_fg_engine);
                    diff_str("Sharpness", cfg.compat_sharpening, def.compat_sharpening);
                    diff_str("Sharpener", cfg.compat_sharpener, def.compat_sharpener);
                    diff_str("Frame gen", cfg.compat_frame_generation, def.compat_frame_generation);
                    diff_str("FG engine", cfg.compat_frame_generator, def.compat_frame_generator);
                    diff_str("Reflex", cfg.compat_reflex, def.compat_reflex);
                    diff_bool("Frame Warp", cfg.compat_frame_warp, def.compat_frame_warp);
                    diff_str("Frame Warp reach", cfg.compat_frame_warp_reach, def.compat_frame_warp_reach);
                    diff_str("Ray Recon", cfg.compat_ray_reconstruction, def.compat_ray_reconstruction);
                    diff_bool("Max RT", cfg.compat_max_rt, def.compat_max_rt);
                    diff_str("Neural Rendering", cfg.compat_neural_rendering, def.compat_neural_rendering);
                    diff_str("NR scale", cfg.compat_nr_scale, def.compat_nr_scale);
                    diff_str("NR style", cfg.compat_nr_style, def.compat_nr_style);
                    diff_str("NR preset", cfg.compat_nr_preset, def.compat_nr_preset);
                    diff_str("NR intensity", cfg.compat_nr_intensity, def.compat_nr_intensity);
                    diff_str("NR structure", cfg.compat_nr_structure, def.compat_nr_structure);
                    diff_str("NR tone", cfg.compat_nr_tone, def.compat_nr_tone);
                    diff_str("NR skin", cfg.compat_nr_skin, def.compat_nr_skin);
                    diff_str("Exposure", cfg.compat_exposure, def.compat_exposure);
                    diff_str("Texture detail", cfg.compat_texture_detail, def.compat_texture_detail);
                    diff_bool("16x Aniso", cfg.compat_aniso_16, def.compat_aniso_16);
                    diff_bool("Full reflections", cfg.compat_full_reflections, def.compat_full_reflections);
                    diff_str("Draw scale", cfg.compat_draw_scale, def.compat_draw_scale);
                    diff_str("Crowd density", cfg.compat_crowd_density, def.compat_crowd_density);
                    diff_str("Traffic density", cfg.compat_traffic_density, def.compat_traffic_density);
                    diff_str("Depth of field", cfg.compat_depth_of_field, def.compat_depth_of_field);
                    diff_str("Vignette", cfg.compat_vignette, def.compat_vignette);
                    diff_str("Aim vignette", cfg.compat_aim_vignette, def.compat_aim_vignette);
                    diff_str("Dark edges", cfg.compat_dark_edges, def.compat_dark_edges);
                    diff_str("Heat haze", cfg.compat_heat_haze, def.compat_heat_haze);
                    diff_str("Yellow filter", cfg.compat_yellow_filter, def.compat_yellow_filter);
                    diff_str("Rain fix", cfg.compat_rain_fix, def.compat_rain_fix);
                    diff_str("Weather fix", cfg.compat_weather_fix, def.compat_weather_fix);
                    diff_bool("Shadow fix", cfg.compat_shadow_fix, def.compat_shadow_fix);
                    diff_bool("AMD foliage fix", cfg.compat_amd_foliage_fix, def.compat_amd_foliage_fix);
                    diff_bool("Steady light", cfg.compat_steady_light, def.compat_steady_light);
                    diff_bool("First person", cfg.compat_first_person, def.compat_first_person);
                    diff_int("FP FOV", cfg.compat_first_person_fov, def.compat_first_person_fov);
                    diff_str("Scaling mode", cfg.compat_scaling_mode, def.compat_scaling_mode);
                    diff_str("TAA", cfg.compat_taa, def.compat_taa);
                    diff_str("Allow TAA off", cfg.compat_allow_taa_off, def.compat_allow_taa_off);
                    diff_str("Motion blur", cfg.compat_motion_blur, def.compat_motion_blur);
                    diff_str("MB limit", cfg.compat_motion_blur_limit, def.compat_motion_blur_limit);
                    diff_str("MB scale", cfg.compat_motion_blur_scale, def.compat_motion_blur_scale);
                    diff_int("Sync interval", cfg.compat_sync_interval, def.compat_sync_interval);
                    diff_str("Tree tessellation", cfg.compat_tree_tessellation, def.compat_tree_tessellation);
                    diff_str("Async compute", cfg.compat_async_compute, def.compat_async_compute);
                    diff_bool("Large pages", cfg.compat_large_pages, def.compat_large_pages);
                    diff_str("ReBAR / GPU upload", cfg.compat_gpu_upload, def.compat_gpu_upload);
                    diff_int("Subrender workers", cfg.compat_subrender_workers, def.compat_subrender_workers);
                    diff_str("Lazy pipelines", cfg.compat_lazy_pipelines, def.compat_lazy_pipelines);
                    diff_str("Prepare mode", cfg.compat_prepare_mode, def.compat_prepare_mode);
                    diff_str("DRED", cfg.compat_dred, def.compat_dred);
                    diff_str("Mip bias", cfg.compat_mip_bias, def.compat_mip_bias);
                    diff_bool("No mods", cfg.compat_no_mods, def.compat_no_mods);
                    diff_int("Cache max GB", cfg.compat_cache_max_gb, def.compat_cache_max_gb);
                    diff_int("Stream budget MB", cfg.compat_stream_budget_mb, def.compat_stream_budget_mb);
                    diff_int("Card budget MB", cfg.compat_card_budget_mb, def.compat_card_budget_mb);
                    diff_int("Kept mips MB", cfg.compat_kept_mips_mb, def.compat_kept_mips_mb);
                    diff_int("DStorage GB", cfg.compat_dstorage_cache_gb, def.compat_dstorage_cache_gb);
                    diff_str("Headphones", cfg.compat_audio_headphones, def.compat_audio_headphones);
                    diff_int("Audio buffer ms", cfg.compat_audio_buffer_ms, def.compat_audio_buffer_ms);
                    diff_str("Audio MMCSS", cfg.compat_audio_mmcss, def.compat_audio_mmcss);
                    diff_str("M&K", cfg.compat_mnk, def.compat_mnk);
                    diff_str("Bindings path", cfg.compat_bindings_path, def.compat_bindings_path);
                    diff_str("DS haptics", cfg.compat_ds_haptics, def.compat_ds_haptics);
                    diff_str("DS triggers", cfg.compat_ds_triggers, def.compat_ds_triggers);
                    diff_str("DS trigger strength", cfg.compat_ds_trigger_strength, def.compat_ds_trigger_strength);
                    diff_str("DS trigger rumble", cfg.compat_ds_trigger_rumble, def.compat_ds_trigger_rumble);
                    diff_str("DS SDL", cfg.compat_ds_sdl, def.compat_ds_sdl);
                    diff_str("DS touchpad", cfg.compat_ds_touchpad, def.compat_ds_touchpad);
                    diff_str("DS speaker", cfg.compat_ds_speaker, def.compat_ds_speaker);
                    diff_str("DS BT speaker", cfg.compat_ds_bt_speaker, def.compat_ds_bt_speaker);
                    diff_str("DS police radio", cfg.compat_ds_police_radio, def.compat_ds_police_radio);
                    diff_int("DS speaker gain dB", cfg.compat_ds_speaker_gain_db, def.compat_ds_speaker_gain_db);
                    diff_str("DS lightbar", cfg.compat_ds_lightbar, def.compat_ds_lightbar);
                    diff_str("DS PS5 feel", cfg.compat_ds_ps5_feel, def.compat_ds_ps5_feel);
                    diff_str("Xbox LED", cfg.compat_xbox_led, def.compat_xbox_led);
                    diff_str("Achievements", cfg.compat_achievements, def.compat_achievements);
                    diff_str("Ach. toasts", cfg.compat_achievement_toasts, def.compat_achievement_toasts);
                    diff_str("Mods dir", cfg.compat_mods_dir, def.compat_mods_dir);
                    diff_str("FSR path", cfg.compat_fsr_path, def.compat_fsr_path);
                    diff_str("XeSS path", cfg.compat_xess_path, def.compat_xess_path);
                    diff_str("DLSS path", cfg.compat_dlss_path, def.compat_dlss_path);
                    diff_str("MFG unlocker", cfg.compat_mfg_unlocker, def.compat_mfg_unlocker);
                    diff_str("Shader replace", cfg.compat_shader_replace, def.compat_shader_replace);
                    diff_str("Custom env", cfg.compat_custom_env, def.compat_custom_env);
                    diff_int("Frame cap", cfg.frame_cap, def.frame_cap);
                    for (const auto& kv : cfg.compat_engine_overrides) {
                        ImGui::TextColored(Rgba(kColInfo), "untested.%s = %s", kv.first.c_str(), kv.second.c_str());
                        ++shown;
                    }
                    if (shown == 0) {
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("All settings match defaults."));
                    }
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::EndPopup();
                }

                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                ImGui::EndGroup();
            } else if (active_tab == TopTab::kSaves) {
                const std::filesystem::path saves_root_base = is_compat
                    ? lilith::ResolveCompatSavesDir(profile_dir / "data")
                    : (cfg.save_root.empty() ? (profile_dir / "saves") : std::filesystem::path(cfg.save_root));
                const std::filesystem::path backups_dir = profile_dir / "save-backups";
                const lilith::SaveOverview ov = lilith::ScanCompatSaveOverview(saves_root_base);
                const auto backups = lilith::ListSaveBackups(backups_dir);

                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Saves"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 8.0f * s));

                const float sv_head_y = ImGui::GetCursorPosY();
                char slot_head[96];
                if (ov.slot_count == 0) std::snprintf(slot_head, sizeof(slot_head), "%s", Tr("No story saves yet."));
                else if (ov.slot_count == 1) std::snprintf(slot_head, sizeof(slot_head), "%s", Tr("1 save slot"));
                else std::snprintf(slot_head, sizeof(slot_head), "%d %s", ov.slot_count, Tr("save slots"));

                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", slot_head);
                ImGui::PopFont();
                ImGui::PushFont(fonts.small);
                if (ov.slot_count > 0 && !ov.latest_time_str.empty()) {
                    ImGui::TextColored(Rgba(kColTextSub), "%s: %s - %s",
                                       Tr("Latest save"), ov.latest_time_str.c_str(), ov.latest_slot_name.c_str());
                }
                if (cfg.show_playtime) {
                    const std::uint64_t pt_mins = total_playtime_s / 60ULL;
                    ImGui::TextColored(Rgba(kColTextMuted), "%s: %lluh %llum",
                                       Tr("Total playtime"),
                                       static_cast<unsigned long long>(pt_mins / 60ULL),
                                       static_cast<unsigned long long>(pt_mins % 60ULL));
                }
                ImGui::PopFont();

                // Top-right actions (Open folder opens actual <data>/<title-id>/saves + Back up now).
                ImGui::SetCursorPos(ImVec2(cw - 392.0f * s, sv_head_y + 2.0f * s));
                if (DrawGhostPillButton("sv_open", Tr("Open folder"), ImVec2(180.0f * s, 40.0f * s), false, s, fonts.small)) {
                    OpenDirectoryInExplorer(saves_root_base);
                }
                ImGui::SameLine(0.0f, 10.0f * s);
                if (DrawGhostPillButton("sv_bkp", Tr("Back up now"), ImVec2(202.0f * s, 40.0f * s), true, s, fonts.small)) {
                    std::filesystem::path out_bkp;
                    std::string berr;
                    if (BackupSavesFolder(saves_root_base, backups_dir, out_bkp, berr)) {
                        saves_status_text = std::string(Tr("Backup created")) + ": " + out_bkp.filename().string();
                        saves_status_col = kColOk;
                        log_buffer.Push(lilith::LogSignal::kPass, "saves", saves_status_text);
                        show_toast(Tr("Saves backed up"), kColOk);
                    } else {
                        saves_status_text = berr;
                        saves_status_col = kColWarn;
                        show_toast(Tr("Backup skipped"), kColWarn);
                    }
                }

                if (!saves_status_text.empty()) {
                    ImGui::SetCursorPosY(sv_head_y + 82.0f * s);
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(saves_status_col), "%s", saves_status_text.c_str());
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                } else {
                    ImGui::SetCursorPosY(sv_head_y + 92.0f * s);
                }
                const float sv_gap = 28.0f * s;
                const float sv_rw = 348.0f * s;
                const float sv_lw = cw - sv_gap - sv_rw;
                const float sv_h = (std::max)(260.0f * s, ch - ImGui::GetCursorPosY() - 8.0f * s);

                // Left column: Backups (matching clean hairline list) + Current save slots.
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
                ImGui::BeginChild("SavesMainCol", ImVec2(sv_lw, sv_h), ImGuiChildFlags_None);
                ImGui::PushFont(fonts.body_bold);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Backups"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                DrawHairlineDivider(sv_lw, s);

                if (backups.empty()) {
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No backups created yet."));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                    DrawHairlineDivider(sv_lw, s);
                } else {
                    for (const auto& b : backups) {
                        ImGui::PushID(b.id.c_str());
                        const float ry = ImGui::GetCursorPosY();
                        ImGui::PushFont(fonts.body_bold);
                        ImGui::TextColored(Rgba(kColWhite), "%s", Tr(b.reason.c_str()));
                        ImGui::PopFont();
                        ImGui::PushFont(fonts.small);
                        char meta[128];
                        std::snprintf(meta, sizeof(meta), "%s  -  %d %s",
                                      b.created_str.c_str(), b.slot_count,
                                      b.slot_count == 1 ? Tr("slot") : Tr("save slots"));
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", meta);
                        ImGui::PopFont();
                        const float row_end_y = ImGui::GetCursorPosY() + 8.0f * s;

                        ImGui::SetCursorPos(ImVec2(sv_lw - 328.0f * s, ry + 8.0f * s));
                        if (DrawGhostPillButton("bkp_rst", Tr("Restore backup"), ImVec2(166.0f * s, 34.0f * s), false, s, fonts.small)) {
                            pending_restore_backup_id = b.id;
                            ImGui::OpenPopup("restore_backup_confirm");
                        }
                        ImGui::SameLine(0.0f, 8.0f * s);
                        if (DrawGhostPillButton("bkp_opn", Tr("Open"), ImVec2(72.0f * s, 34.0f * s), false, s, fonts.small)) {
                            OpenDirectoryInExplorer(b.path);
                        }
                        ImGui::SameLine(0.0f, 8.0f * s);
                        if (DrawGhostPillButton("bkp_del", Tr("Delete"), ImVec2(74.0f * s, 34.0f * s), false, s, fonts.small)) {
                            pending_delete_backup_id = b.id;
                            ImGui::OpenPopup("delete_backup_confirm");
                        }
                        ImGui::SetCursorPosY(row_end_y);
                        DrawHairlineDivider(sv_lw, s);
                        ImGui::PopID();
                    }
                }

                ImGui::Dummy(ImVec2(0.0f, 18.0f * s));
                ImGui::PushFont(fonts.body_bold);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Current Save Files"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                DrawHairlineDivider(sv_lw, s);
                if (ov.slots.empty()) {
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No save files found in this profile folder yet."));
                    ImGui::PopFont();
                } else {
                    for (const auto& sl : ov.slots) {
                        ImGui::PushID(sl.folder_name.c_str());
                        const float ry = ImGui::GetCursorPosY();
                        ImGui::PushFont(fonts.body_bold);
                        ImGui::TextColored(Rgba(sl.is_story_slot ? kColWhite : kColInfo), "%s", sl.display_name.c_str());
                        ImGui::PopFont();
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s  -  %s",
                                           sl.time_str.c_str(), FormatBytesShort(sl.bytes).c_str());
                        ImGui::PopFont();
                        const float row_end_y = ImGui::GetCursorPosY() + 8.0f * s;
                        ImGui::SetCursorPos(ImVec2(sv_lw - 102.0f * s, ry + 8.0f * s));
                        if (DrawGhostPillButton("sl_del", Tr("Delete"), ImVec2(96.0f * s, 34.0f * s), false, s, fonts.small)) {
                            pending_delete_save_name = sl.full_path.string();
                            ImGui::OpenPopup("delete_save_confirm");
                        }
                        ImGui::SetCursorPosY(row_end_y);
                        DrawHairlineDivider(sv_lw, s);
                        ImGui::PopID();
                    }
                }

                if (ImGui::BeginPopupModal("restore_backup_confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::PushFont(fonts.body);
                    ImGui::Text("%s: %s", Tr("Restore backup"), pending_restore_backup_id.c_str());
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("A safety backup of current saves will be created first."));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                    if (ImGui::Button(Tr("Restore"), ImVec2(120.0f * s, 34.0f * s))) {
                        std::filesystem::path safety;
                        std::string rerr;
                        if (lilith::RestoreSaveBackup(backups_dir / pending_restore_backup_id, saves_root_base, backups_dir, safety, rerr)) {
                            saves_status_text = std::string(Tr("Restored")) + ": " + pending_restore_backup_id +
                                                " (" + Tr("safety backup") + ": " + safety.filename().string() + ")";
                            saves_status_col = kColOk;
                            show_toast(Tr("Backup restored"), kColOk);
                        } else {
                            saves_status_text = rerr;
                            saves_status_col = kColFail;
                            show_toast(Tr("Restore failed"), kColFail);
                        }
                        pending_restore_backup_id.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button(Tr("Cancel"), ImVec2(100.0f * s, 34.0f * s))) {
                        pending_restore_backup_id.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                if (ImGui::BeginPopupModal("delete_backup_confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::PushFont(fonts.body);
                    ImGui::Text("%s: %s", Tr("Delete backup"), pending_delete_backup_id.c_str());
                    ImGui::TextColored(Rgba(kColWarn), "%s", Tr("This removes the file or folder permanently."));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                    if (ImGui::Button(Tr("Delete"), ImVec2(120.0f * s, 34.0f * s))) {
                        std::error_code rec;
                        std::filesystem::remove_all(backups_dir / pending_delete_backup_id, rec);
                        if (!rec) {
                            saves_status_text = std::string(Tr("Deleted")) + ": " + pending_delete_backup_id;
                            saves_status_col = kColOk;
                            show_toast(Tr("Backup deleted"), kColOk);
                        } else {
                            saves_status_text = rec.message();
                            saves_status_col = kColFail;
                            show_toast(Tr("Delete failed"), kColFail);
                        }
                        pending_delete_backup_id.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button(Tr("Cancel"), ImVec2(100.0f * s, 34.0f * s))) {
                        pending_delete_backup_id.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                if (ImGui::BeginPopupModal("delete_save_confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    const std::filesystem::path del_p(pending_delete_save_name);
                    ImGui::PushFont(fonts.body);
                    ImGui::Text("%s: %s", Tr("Delete save"), del_p.filename().string().c_str());
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("A safety backup of current saves will be created first."));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                    if (ImGui::Button(Tr("Delete"), ImVec2(120.0f * s, 34.0f * s))) {
                        std::filesystem::path safety;
                        std::string berr;
                        BackupSavesFolder(saves_root_base, backups_dir, safety, berr);
                        if (!safety.empty()) {
                            std::error_code rec;
                            const std::filesystem::path new_safety = backups_dir / ("before-delete-" + lilith::CurrentUtcTimestampCompact());
                            std::filesystem::rename(safety, new_safety, rec);
                        }
                        std::error_code rec;
                        const bool is_d = std::filesystem::is_directory(del_p, rec);
                        if (is_d) std::filesystem::remove_all(del_p, rec);
                        else std::filesystem::remove(del_p, rec);
                        if (!rec) {
                            saves_status_text = std::string(Tr("Deleted")) + ": " + del_p.filename().string();
                            saves_status_col = kColOk;
                            show_toast(Tr("Save deleted"), kColOk);
                        } else {
                            saves_status_text = rec.message();
                            saves_status_col = kColFail;
                            show_toast(Tr("Delete failed"), kColFail);
                        }
                        pending_delete_save_name.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button(Tr("Cancel"), ImVec2(100.0f * s, 34.0f * s))) {
                        pending_delete_save_name.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();

                // Right glass card: "Other save folders" (matches layout in screenshot).
                ImGui::SameLine(0.0f, sv_gap);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x13131CFFU, 0.94f));
                ImGui::BeginChild("OtherSaveFoldersCard", ImVec2(sv_rw, 260.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(22.0f * s, 20.0f * s));
                ImGui::BeginGroup();
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Other save folders"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                ImGui::PushFont(fonts.small);
                ImGui::PushTextWrapPos(sv_rw - 24.0f * s);
                ImGui::TextColored(Rgba(kColTextSub), "%s",
                                   Tr("Missing progress after an update? Import saves or profiles from another launcher folder."));
                ImGui::PopTextWrapPos();
                ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                ImGui::PushTextWrapPos(sv_rw - 24.0f * s);
                ImGui::TextColored(Rgba(kColTextMuted), "%s", saves_root_base.string().c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 16.0f * s));
                if (DrawGhostPillButton("sv_choose_other", Tr("Choose folder"), ImVec2(198.0f * s, 40.0f * s), false, s, fonts.small)) {
                    SDL_ShowOpenFolderDialog(OnFolderDialogResult, &import_dialog, window, nullptr, false);
                }
                ImGui::EndGroup();
                ImGui::EndChild();
                ImGui::PopStyleColor();
            } else if (active_tab == TopTab::kMods) {
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Mods"));
                ImGui::PopFont();
                const std::filesystem::path default_mods_dir = profile_dir / "mods";
                const std::filesystem::path active_mods_dir =
                    (is_compat && !cfg.compat_mods_dir.empty()) ? std::filesystem::path(cfg.compat_mods_dir) : default_mods_dir;
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                   is_compat ? Tr("Extra mods directory passed via BWCOMPAT_MODS_DIR (searched before built-in mods).")
                                             : Tr("Mods are currently supported by Blackwall Compatibility."));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                ImGui::PushFont(fonts.body);
                ImGui::SetNextItemWidth(cw - 472.0f * s);
                ImGui::InputText("##mods_dir_in", edit_mods_dir, sizeof(edit_mods_dir));
                ImGui::PopFont();
                ImGui::SameLine(0.0f, 10.0f * s);
                if (DrawGhostPillButton("md_brw", Tr("Browse..."), ImVec2(132.0f * s, 38.0f * s), false, s, fonts.small)) {
                    SDL_ShowOpenFolderDialog(OnFolderDialogResult, &mods_dialog, window,
                                             active_mods_dir.string().c_str(), false);
                }
                ImGui::SameLine(0.0f, 10.0f * s);
                if (DrawGhostPillButton("md_sav", Tr("Save"), ImVec2(104.0f * s, 38.0f * s), true, s, fonts.small)) {
                    lilith::LauncherConfig cand = cfg;
                    cand.compat_mods_dir = edit_mods_dir;
                    save_candidate(std::move(cand), "Mods folder saved");
                }
                ImGui::SameLine(0.0f, 10.0f * s);
                if (DrawGhostPillButton("md_opn", Tr("Open Mods Folder"), ImVec2(198.0f * s, 38.0f * s), false, s, fonts.small)) {
                    OpenDirectoryInExplorer(active_mods_dir);
                }
                ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                if (DrawGhostPillButton("md_inst", Tr("+ Install Mod (.dll / .asi / .zip)"), ImVec2(300.0f * s, 36.0f * s), true, s, fonts.small)) {
                    static const SDL_DialogFileFilter mod_filters[] = {
                        {"Mod files", "dll;asi;zip"},
                        {"All files", "*"},
                    };
                    std::error_code mec;
                    std::filesystem::create_directories(active_mods_dir, mec);
                    SDL_ShowOpenFileDialog(OnFolderDialogResult, &mod_install_dialog, window, mod_filters, 2,
                                           active_mods_dir.string().c_str(), false);
                }
                ImGui::SameLine(0.0f, 12.0f * s);
                {
                    const lilith::ModHostStatus hs = lilith::DetectModHosts(active_mods_dir);
                    ImGui::PushFont(fonts.small);
                    if (hs.asi_loader_present) {
                        ImGui::TextColored(Rgba(kColOk), "%s: %s  |  %s: %d", Tr("Plugin host"), hs.asi_loader_name.c_str(),
                                           Tr(".asi mods"), static_cast<int>(hs.asi_mods.size()));
                    } else if (!hs.host_dlls.empty() || !hs.asi_mods.empty()) {
                        ImGui::TextColored(Rgba(kColWarn), "%s: %s  |  %s: %d",
                                           Tr("No ASI loader detected"),
                                           hs.host_dlls.empty() ? "-" : hs.host_dlls.front().c_str(),
                                           Tr(".asi mods"), static_cast<int>(hs.asi_mods.size()));
                    } else {
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No plugin host or .asi mods in this folder yet."));
                    }
                    ImGui::PopFont();
                }
                ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                bool all_off = lilith::AreAllModsDisabledByMarker(active_mods_dir);
                ImGui::PushFont(fonts.body);
                const float aoff_y = ImGui::GetCursorPosY();
                ImGui::SetCursorPosY(aoff_y + 4.0f * s);
                ImGui::TextColored(Rgba(all_off ? kColWarn : kColTextSub), "%s", Tr("Disable all mods"));
                ImGui::PopFont();
                ImGui::SameLine(0.0f, 12.0f * s);
                ImGui::SetCursorPosY(aoff_y);
                if (DrawCapsuleToggle("md_alloff", &all_off, s)) {
                    std::string merr;
                    if (lilith::SetAllModsDisabledMarker(active_mods_dir, all_off, merr)) {
                        mods_status_text = all_off ? Tr("All mods disabled (all-off.txt)") : Tr("All mods re-enabled");
                        mods_status_col = all_off ? kColWarn : kColOk;
                    } else {
                        mods_status_text = merr;
                        mods_status_col = kColFail;
                    }
                }
                ImGui::SameLine(0.0f, 18.0f * s);
                if (!mods_status_text.empty()) {
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(mods_status_col), "%s", mods_status_text.c_str());
                    ImGui::PopFont();
                }
                ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                {
                    ImGui::PushFont(fonts.small);
                    const float off_y = ImGui::GetCursorPosY();
                    ImGui::SetCursorPosY(off_y + 3.0f * s);
                    ImGui::TextColored(Rgba(cfg.offline_mode ? kColWarn : kColTextMuted), "%s", Tr("Offline mode"));
                    ImGui::PopFont();
                    ImGui::SameLine(0.0f, 10.0f * s);
                    bool offline = cfg.offline_mode;
                    ImGui::SetCursorPosY(off_y);
                    if (DrawCapsuleToggle("md_offline", &offline, s)) {
                        lilith::LauncherConfig cand = cfg;
                        cand.offline_mode = offline;
                        save_candidate(std::move(cand), offline ? "Offline mode on" : "Offline mode off");
                    }
                    ImGui::SameLine(0.0f, 16.0f * s);
                    const std::filesystem::path manifest_path = active_mods_dir / "tools.json";
                    std::error_code tec;
                    if (!std::filesystem::exists(manifest_path, tec)) {
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Verified tool updates: add mods/tools.json with https url and sha256."));
                        ImGui::PopFont();
                    } else {
                        std::string merr;
                        const auto tools = lilith::LoadToolManifest(manifest_path, merr);
                        ImGui::PushFont(fonts.small);
                        if (!merr.empty()) {
                            ImGui::TextColored(Rgba(kColFail), "%s: %s", Tr("Tool manifest error"), merr.c_str());
                        } else if (tools.empty()) {
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Tool manifest has no valid entries."));
                        } else {
                            ImGui::TextColored(Rgba(kColTextSub), "%s (%d)", Tr("Verified tool updates"), static_cast<int>(tools.size()));
                        }
                        ImGui::PopFont();
                    }
                }
                ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU, 0.94f));
                ImGui::BeginChild("ModsList", ImVec2(cw, ch - 340.0f * s), ImGuiChildFlags_Borders);
                ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                if (is_compat) {
                    std::string m_status;
                    std::uint32_t m_status_col = kColOk;
                    std::map<std::string, lilith::RecommendedLatest> m_latest;
                    std::map<std::string, std::string> m_outdated;
                    std::vector<lilith::MarketMod> m_list;
                    std::string m_list_msg;
                    std::uint32_t m_list_col = kColTextMuted;
                    int m_list_page = 1;
                    bool m_busy = market_busy.load();
                    {
                        std::lock_guard<std::mutex> lk(market_mutex);
                        m_status = market_status;
                        m_status_col = market_status_col;
                        m_latest = market_rec_latest;
                        m_outdated = market_outdated;
                        m_list = market_mods;
                        m_list_msg = market_list_msg;
                        m_list_col = market_list_col;
                        m_list_page = market_list_page;
                    }
                    // Installed records, re-read from disk periodically and after actions.
                    static lilith::MarketState market_state_cache;
                    static Uint64 market_state_read_ms = 0;
                    const Uint64 market_now_ms = SDL_GetTicks();
                    if (market_now_ms < market_state_read_ms || market_now_ms - market_state_read_ms > 400) {
                        market_state_cache = lilith::LoadMarketState(active_mods_dir);
                        market_state_read_ms = market_now_ms;
                    }

                    // --- Recommended mods (Compatibility mode) ---
                    ImGui::SetCursorPosX(18.0f * s);
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Recommended mods (Compatibility mode)"));
                    ImGui::PopFont();
                    ImGui::SameLine(0.0f, 12.0f * s);
                    if (ImGui::SmallButton(Tr("Check updates"))) market_check_updates(false);
                    ImGui::SameLine(0.0f, 10.0f * s);
                    {
                        bool startup = cfg.mod_update_check_startup;
                        if (DrawCapsuleToggle("mk_startup_chk", &startup, s)) {
                            lilith::LauncherConfig cand = cfg;
                            cand.mod_update_check_startup = startup;
                            save_candidate(std::move(cand), startup ? "Mod update check at startup on" : "Mod update check at startup off");
                        }
                        ImGui::SameLine(0.0f, 6.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Check at startup"));
                        ImGui::PopFont();
                    }
                    if (!m_outdated.empty()) {
                        ImGui::SameLine(0.0f, 10.0f * s);
                        if (ImGui::SmallButton(Tr("Update all"))) market_update_all();
                        ImGui::SameLine(0.0f, 6.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColWarn), "%d %s", static_cast<int>(m_outdated.size()), Tr("update(s) available"));
                        ImGui::PopFont();
                    }
                    if (m_busy) {
                        ImGui::SameLine(0.0f, 10.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Working..."));
                        ImGui::PopFont();
                    }
                    if (!m_status.empty()) {
                        ImGui::SetCursorPosX(18.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(m_status_col), "%s", m_status.c_str());
                        ImGui::PopFont();
                    }
                    ImGui::SetCursorPosX(18.0f * s);
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Use only one control mod at a time: enabling one disables the other."));
                    ImGui::PopFont();
                    for (const auto& rec : lilith::RecommendedCompatibilityMods()) {
                        ImGui::PushID(("rec_" + rec.id).c_str());
                        const std::string key = "rec:" + rec.id;
                        const auto rec_it = market_state_cache.find(key);
                        bool enabled = false;
                        const bool installed = rec_it != market_state_cache.end() &&
                                               lilith::IsMarketRecordInstalled(active_mods_dir, rec_it->second, &enabled);
                        const auto lat_it = m_latest.find(rec.id);
                        const lilith::RecommendedLatest* latest = lat_it != m_latest.end() ? &lat_it->second : nullptr;
                        const bool has_update = m_outdated.find(key) != m_outdated.end();
                        ImGui::SetCursorPosX(24.0f * s);
                        ImGui::PushFont(fonts.body);
                        ImGui::TextColored(Rgba(kColWhite), "%s", rec.name.c_str());
                        ImGui::PopFont();
                        ImGui::SameLine(0.0f, 8.0f * s);
                        ImGui::PushFont(fonts.small);
                        std::string rmeta = rec.source_label;
                        if (installed) rmeta += "  " + std::string(Tr("installed")) + " v" + rec_it->second.version;
                        else rmeta += "  " + std::string(Tr("not installed"));
                        if (latest != nullptr && !latest->version.empty()) rmeta += "  " + std::string(Tr("latest")) + " v" + latest->version;
                        ImGui::TextColored(Rgba(installed ? kColOk : kColTextMuted), "%s", rmeta.c_str());
                        ImGui::PopFont();
                        ImGui::SetCursorPosX(24.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::PushTextWrapPos(cw - 40.0f * s);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", rec.description.c_str());
                        ImGui::PopTextWrapPos();
                        ImGui::PopFont();
                        ImGui::SetCursorPosX(24.0f * s);
                        if (has_update || !installed) {
                            if (ImGui::SmallButton(has_update ? Tr("Update") : Tr("Install"))) market_install_recommended(rec);
                            ImGui::SameLine(0.0f, 8.0f * s);
                        }
                        if (installed) {
                            bool want = enabled;
                            if (DrawCapsuleToggle("rec_en", &want, s)) {
                                std::vector<std::string> changed;
                                std::string rerr;
                                if (lilith::EnableRecommendedMod(active_mods_dir, rec.id, want, changed, rerr)) {
                                    mods_status_text = rec.name + (want ? " enabled" : " disabled");
                                    mods_status_col = kColOk;
                                    market_state_read_ms = 0;
                                } else {
                                    mods_status_text = rerr;
                                    mods_status_col = kColFail;
                                }
                            }
                            ImGui::SameLine(0.0f, 8.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(want ? kColOk : kColTextMuted), "%s", Tr("Enabled"));
                            ImGui::PopFont();
                            ImGui::SameLine(0.0f, 8.0f * s);
                        }
                        if (ImGui::SmallButton(Tr("Open page"))) SDL_OpenURL(rec.page_url.c_str());
                        if (has_update) {
                            ImGui::SameLine(0.0f, 8.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColWarn), "%s %s", Tr("Update available:"), m_outdated.find(key)->second.c_str());
                            ImGui::PopFont();
                        }
                        if (!installed && latest != nullptr && latest->needs_browser && !rec.manual_note.empty()) {
                            ImGui::SetCursorPosX(24.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::PushTextWrapPos(cw - 40.0f * s);
                            ImGui::TextColored(Rgba(kColWarn), "%s", rec.manual_note.c_str());
                            ImGui::PopTextWrapPos();
                            ImGui::PopFont();
                        }
                        ImGui::PopID();
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                    }

                    // --- Mod marketplace ---
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                    ImGui::SetCursorPosX(18.0f * s);
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Mod marketplace"));
                    ImGui::PopFont();
                    if (cfg.offline_mode) {
                        ImGui::SameLine(0.0f, 10.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Offline mode is on: the marketplace is not fetched."));
                        ImGui::PopFont();
                    }
                    std::vector<lilith::MarketSource> all_sources = market_all_sources();
                    if (market_source_sel < 0 || market_source_sel >= static_cast<int>(all_sources.size())) market_source_sel = 0;
                    const lilith::MarketSource cur_src = all_sources[static_cast<std::size_t>(market_source_sel)];
                    ImGui::SetCursorPosX(18.0f * s);
                    ImGui::SetNextItemWidth(240.0f * s);
                    if (ImGui::BeginCombo("##market_src", cur_src.name.c_str())) {
                        for (int i = 0; i < static_cast<int>(all_sources.size()); ++i) {
                            const bool sel = (i == market_source_sel);
                            if (ImGui::Selectable(all_sources[static_cast<std::size_t>(i)].name.c_str(), sel) && !sel) {
                                market_source_sel = i;
                                market_list_loaded_once = true;
                                market_fetch_listing(all_sources[static_cast<std::size_t>(i)], 1);
                            }
                            if (sel) ImGui::SetItemDefaultFocus();
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine(0.0f, 8.0f * s);
                    if (ImGui::SmallButton(Tr("Refresh"))) {
                        market_list_loaded_once = true;
                        market_fetch_listing(cur_src, 1);
                    }
                    ImGui::SameLine(0.0f, 6.0f * s);
                    if (ImGui::SmallButton(Tr("Prev")) && m_list_page > 1) market_fetch_listing(cur_src, m_list_page - 1);
                    ImGui::SameLine(0.0f, 6.0f * s);
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s %d", Tr("Page"), m_list_page);
                    ImGui::PopFont();
                    ImGui::SameLine(0.0f, 6.0f * s);
                    if (ImGui::SmallButton(Tr("Next"))) market_fetch_listing(cur_src, m_list_page + 1);
                    // Initial fetch when the Mods tab lists this source for the first time.
                    if (!market_list_loaded_once && !market_busy.load() && !cfg.offline_mode) {
                        market_list_loaded_once = true;
                        market_fetch_listing(cur_src, 1);
                    }
                    // User-added sources.
                    ImGui::SetCursorPosX(18.0f * s);
                    ImGui::SetNextItemWidth(360.0f * s);
                    ImGui::InputTextWithHint("##market_src_add", Tr("https://example.com/mods/index.json"), market_source_input,
                                             sizeof(market_source_input));
                    ImGui::SameLine(0.0f, 8.0f * s);
                    if (ImGui::SmallButton(Tr("Add source"))) {
                        std::string aerr;
                        const std::string combined = cfg.mod_sources + "\n" + market_source_input;
                        const auto added = lilith::ParseUserSources(combined, aerr);
                        if (market_source_input[0] == '\0' || added.empty()) {
                            mods_status_text = aerr.empty() ? "Enter an https:// source URL." : aerr;
                            mods_status_col = kColFail;
                        } else {
                            lilith::LauncherConfig cand = cfg;
                            cand.mod_sources = lilith::JoinUserSources(added);
                            if (save_candidate(std::move(cand), "Mod source added")) {
                                market_source_input[0] = '\0';
                                market_list_loaded_once = false;
                                market_state_read_ms = 0;
                            }
                        }
                    }
                    for (std::size_t i = 0; i < all_sources.size(); ++i) {
                        const auto& src = all_sources[i];
                        if (src.builtin) continue;
                        ImGui::SetCursorPosX(26.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", src.url.c_str());
                        ImGui::PopFont();
                        ImGui::SameLine(0.0f, 8.0f * s);
                        ImGui::PushID(("rm_" + src.id).c_str());
                        if (ImGui::SmallButton(Tr("Remove"))) {
                            std::vector<lilith::MarketSource> remain;
                            for (const auto& o : all_sources) {
                                if (!o.builtin && o.id != src.id) remain.push_back(o);
                            }
                            lilith::LauncherConfig cand = cfg;
                            cand.mod_sources = lilith::JoinUserSources(remain);
                            if (save_candidate(std::move(cand), "Mod source removed")) {
                                if (market_source_sel >= static_cast<int>(i)) market_source_sel = 0;
                                market_list_loaded_once = false;
                                market_state_read_ms = 0;
                            }
                        }
                        ImGui::PopID();
                    }
                    if (!m_list_msg.empty()) {
                        ImGui::SetCursorPosX(18.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(m_list_col), "%s", m_list_msg.c_str());
                        ImGui::PopFont();
                    }
                    for (const auto& mod : m_list) {
                        const std::string key = mod.source_id + ":" + mod.id;
                        ImGui::PushID(key.c_str());
                        const auto st_it = market_state_cache.find(key);
                        bool installed = false;
                        if (st_it != market_state_cache.end()) {
                            installed = lilith::IsMarketRecordInstalled(active_mods_dir, st_it->second, nullptr);
                        }
                        bool update_avail = false;
                        if (installed && !mod.version.empty() && !st_it->second.version.empty() &&
                            lilith::CompareModVersions(st_it->second.version, mod.version) < 0) {
                            update_avail = true;
                        }
                        if (m_outdated.find(key) != m_outdated.end()) update_avail = true;
                        ImGui::SetCursorPosX(24.0f * s);
                        ImGui::PushFont(fonts.body);
                        ImGui::TextColored(Rgba(kColWhite), "%s", mod.name.c_str());
                        ImGui::PopFont();
                        ImGui::SameLine(0.0f, 8.0f * s);
                        ImGui::PushFont(fonts.small);
                        std::string meta;
                        if (!mod.version.empty()) meta += "v" + mod.version;
                        if (!mod.author.empty()) meta += (meta.empty() ? "" : "  ") + mod.author;
                        if (installed) meta += (meta.empty() ? "" : "  ") + std::string(Tr("installed"));
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", meta.c_str());
                        ImGui::PopFont();
                        if (!mod.summary.empty()) {
                            ImGui::SetCursorPosX(24.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::PushTextWrapPos(cw - 40.0f * s);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", mod.summary.c_str());
                            ImGui::PopTextWrapPos();
                            ImGui::PopFont();
                        }
                        ImGui::SetCursorPosX(24.0f * s);
                        const char* action_label = update_avail ? Tr("Update")
                            : (installed ? Tr("Reinstall") : (mod.needs_browser ? Tr("Get") : Tr("Install")));
                        if (ImGui::SmallButton(action_label)) market_install_market_mod(mod);
                        if (mod.needs_browser) {
                            ImGui::SameLine(0.0f, 8.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Download needs a browser login"));
                            ImGui::PopFont();
                        }
                        if (!mod.page_url.empty()) {
                            ImGui::SameLine(0.0f, 8.0f * s);
                            if (ImGui::SmallButton(Tr("Open page"))) SDL_OpenURL(mod.page_url.c_str());
                        }
                        if (update_avail) {
                            ImGui::SameLine(0.0f, 8.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Update available"));
                            ImGui::PopFont();
                        }
                        ImGui::PopID();
                        ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
                    }
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                }
                {
                    const std::filesystem::path tmanifest = active_mods_dir / "tools.json";
                    std::error_code tmec;
                    if (std::filesystem::exists(tmanifest, tmec)) {
                        std::string tmerr;
                        const auto tools = lilith::LoadToolManifest(tmanifest, tmerr);
                        for (const auto& tool : tools) {
                            const std::filesystem::path target = active_mods_dir / (tool.id + ".dll");
                            const lilith::ToolUpdateResult tr = lilith::CheckToolUpdate(tool, target, cfg.offline_mode);
                            ImGui::PushID(tool.id.c_str());
                            ImGui::SetCursorPosX(18.0f * s);
                            ImGui::PushFont(fonts.small);
                            const std::uint32_t tcol = tr.state == lilith::ToolUpdateState::kUpToDate ? kColOk
                                : (tr.state == lilith::ToolUpdateState::kUpdateAvailable ? kColWarn : kColTextMuted);
                            ImGui::TextColored(Rgba(tcol), "%s  %s", tool.name.c_str(), tr.detail.c_str());
                            ImGui::PopFont();
                            if (tr.state == lilith::ToolUpdateState::kUpdateAvailable) {
                                ImGui::SameLine(0.0f, 12.0f * s);
                                if (ImGui::SmallButton(Tr("Download and verify"))) {
                                    std::string derr;
                                    if (lilith::DownloadVerifiedToolUpdate(tool, target, derr)) {
                                        mods_status_text = std::string(Tr("Verified update installed")) + ": " + tool.name;
                                        mods_status_col = kColOk;
                                        show_toast(Tr("Verified update installed"), kColOk);
                                    } else {
                                        mods_status_text = derr;
                                        mods_status_col = kColFail;
                                        show_toast(Tr("Update failed"), kColFail);
                                    }
                                }
                            }
                            ImGui::PopID();
                        }
                    }
                }
                // #8: packs, conflicts and tidy inside the scrollable list.
                {
                    const std::filesystem::path packs_path = active_mods_dir / "packs.json";
                    std::error_code pcec;
                    if (std::filesystem::exists(packs_path, pcec)) {
                        std::string pkerr;
                        const auto packs = lilith::LoadModPacks(packs_path, pkerr);
                        ImGui::SetCursorPosX(18.0f * s);
                        ImGui::PushFont(fonts.small);
                        if (!pkerr.empty()) {
                            ImGui::TextColored(Rgba(kColFail), "%s: %s", Tr("Packs error"), pkerr.c_str());
                        } else {
                            ImGui::TextColored(Rgba(kColTextSub), "%s (%d)", Tr("Packs"), static_cast<int>(packs.size()));
                        }
                        ImGui::PopFont();
                        for (const auto& pk : packs) {
                            ImGui::PushID(("pack_" + pk.id).c_str());
                            ImGui::SetCursorPosX(30.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s (%d %s)", pk.name.c_str(), static_cast<int>(pk.mods.size()),
                                               Tr("mods"));
                            ImGui::PopFont();
                            ImGui::SameLine(0.0f, 12.0f * s);
                            if (ImGui::SmallButton(Tr("Enable pack"))) {
                                std::vector<std::string> changed;
                                std::string perr;
                                const bool ok = lilith::ApplyModPack(pk, active_mods_dir, true, changed, perr);
                                mods_status_text = ok ? (pk.name + ": " + Tr("enabled") + " " + std::to_string(changed.size()))
                                                      : perr;
                                mods_status_col = ok ? kColOk : kColWarn;
                            }
                            ImGui::SameLine(0.0f, 6.0f * s);
                            if (ImGui::SmallButton(Tr("Disable pack"))) {
                                std::vector<std::string> changed;
                                std::string perr;
                                const bool ok = lilith::ApplyModPack(pk, active_mods_dir, false, changed, perr);
                                mods_status_text = ok ? (pk.name + ": " + Tr("disabled") + " " + std::to_string(changed.size()))
                                                      : perr;
                                mods_status_col = ok ? kColOk : kColWarn;
                            }
                            ImGui::PopID();
                        }
                    }
                    const auto conflicts = lilith::DetectModConflicts(active_mods_dir);
                    if (!conflicts.empty()) {
                        ImGui::PushFont(fonts.small);
                        for (const auto& cf : conflicts) {
                            ImGui::SetCursorPosX(18.0f * s);
                            ImGui::TextColored(Rgba(kColWarn), "%s: %s <> %s (%s)", Tr("Conflict"), cf.a.c_str(), cf.b.c_str(),
                                               cf.reason.c_str());
                        }
                        ImGui::PopFont();
                    }
                    const lilith::ModTidyPlan tidy_plan = lilith::PlanModTidy(active_mods_dir);
                    if (!tidy_plan.items.empty()) {
                        ImGui::SetCursorPosX(18.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColWarn), "%s: %d (%s)", Tr("Unused files"), static_cast<int>(tidy_plan.items.size()),
                                           FormatBytesShort(tidy_plan.total_bytes).c_str());
                        ImGui::PopFont();
                        ImGui::SameLine(0.0f, 10.0f * s);
                        if (ImGui::SmallButton(Tr("Tidy to backup"))) {
                            std::filesystem::path moved_to;
                            std::uint64_t freed = 0;
                            std::string terr;
                            const std::filesystem::path backup_root =
                                std::filesystem::path(cfg.data_root) / "mod-backups" / lilith::CurrentUtcTimestampCompact();
                            if (lilith::MoveModTidy(tidy_plan, active_mods_dir, backup_root, moved_to, freed, terr)) {
                                mods_status_text = std::string(Tr("Moved to backup")) + ": " + FormatBytesShort(freed);
                                mods_status_col = kColOk;
                                show_toast(Tr("Unused mod files moved to backup"), kColOk);
                            } else {
                                mods_status_text = terr;
                                mods_status_col = kColFail;
                            }
                        }
                    }
                }
                ImGui::Dummy(ImVec2(0.0f, 4.0f * s));

                std::vector<lilith::ModEntry> mods;
                for (const auto& em : lilith::ListCompatMods(active_mods_dir)) {
                    const std::string low_name = LowerAsciiMod(em.file_name);
                    if (low_name == "packs.json" || low_name == "tools.json" || low_name == "load-order.txt" ||
                        low_name == "all-off.txt" || low_name == "disabled") {
                        continue;
                    }
                    if (low_name.size() > 9 && low_name.compare(low_name.size() - 9, 9, ".mod.json") == 0) continue;
                    if (em.is_dir) {
                        bool has_binary = false;
                        std::error_code bec;
                        for (const auto& sub : std::filesystem::recursive_directory_iterator(
                                 em.full_path, std::filesystem::directory_options::skip_permission_denied, bec)) {
                            if (bec) break;
                            if (!sub.is_regular_file(bec)) continue;
                            const std::string ext = LowerAsciiMod(sub.path().extension().string());
                            if (ext == ".dll" || ext == ".asi") {
                                has_binary = true;
                                break;
                            }
                        }
                        if (!has_binary) continue;
                    }
                    mods.push_back(em);
                }
                if (mods.empty()) {
                    ImGui::SetCursorPos(ImVec2(22.0f * s, 22.0f * s));
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s: %s", Tr("No mods found in"), active_mods_dir.string().c_str());
                    ImGui::PopFont();
                } else {
                    for (const auto& m : mods) {
                        ImGui::PushID(m.file_name.c_str());
                        std::string man_err;
                        const lilith::ModManifest manifest =
                            lilith::LoadModManifest(m.full_path, m.is_dir, active_mods_dir, man_err);
                        ImGui::SetCursorPosX(18.0f * s);
                        bool en = m.enabled;
                        if (DrawCapsuleToggle("m_en", &en, s)) {
                            std::string merr;
                            bool toggle_ok = false;
                            const std::string rec_id = is_compat ? lilith::RecommendedIdForModName(m.name) : std::string();
                            if (!rec_id.empty()) {
                                // Recommended control mods: enabling one disables the other.
                                std::vector<std::string> rchanged;
                                toggle_ok = lilith::EnableRecommendedMod(active_mods_dir, rec_id, en, rchanged, merr);
                            } else {
                                toggle_ok = lilith::ToggleCompatMod(m, en, merr);
                                if (toggle_ok) {
                                    std::string syerr;
                                    lilith::SyncLoadOrderWithMods(active_mods_dir, syerr);
                                }
                            }
                            if (toggle_ok) {
                                mods_status_text = (manifest.has_manifest ? manifest.name : m.name) + (en ? " enabled" : " disabled");
                                mods_status_col = kColOk;
                            } else {
                                mods_status_text = merr;
                                mods_status_col = kColFail;
                            }
                        }
                        ImGui::SameLine(0.0f, 14.0f * s);
                        ImGui::PushFont(fonts.mono);
                        ImGui::TextColored(Rgba(m.enabled ? (m.is_dir ? kColOk : kColWhite) : kColTextMuted),
                                           "%s %s%s", m.is_dir ? "[MOD]" : "[FILE]", m.name.c_str(),
                                           m.enabled ? "" : Tr(" (disabled)"));
                        ImGui::PopFont();
                        const int order_idx = lilith::LoadOrderIndex(active_mods_dir, m.file_name);
                        if (!m.enabled || order_idx < 0) {
                            ImGui::SameLine(0.0f, 10.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", m.enabled ? "" : Tr("off"));
                            ImGui::PopFont();
                        } else {
                            ImGui::SameLine(0.0f, 10.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "#%d", order_idx + 1);
                            ImGui::PopFont();
                        }
                        if (!m.is_dir) {
                            ImGui::SameLine(cw - 210.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", FormatBytesShort(m.bytes).c_str());
                            ImGui::PopFont();
                        }
                        ImGui::SameLine(cw - 108.0f * s);
                        if (ImGui::SmallButton(Tr("Delete"))) {
                            pending_delete_mod_name = m.file_name;
                            ImGui::OpenPopup("delete_mod_confirm");
                        }
                        // Mod card line: manifest details, badges, readme and update actions.
                        const std::string card_name = manifest.has_manifest ? manifest.name : m.name;
                        if (manifest.has_manifest || !manifest.description.empty()) {
                            ImGui::SetCursorPosX(64.0f * s);
                            ImGui::PushFont(fonts.small);
                            std::string meta;
                            if (!manifest.version.empty()) meta += "v" + manifest.version;
                            if (!manifest.author.empty()) meta += (meta.empty() ? "" : "  ") + std::string(Tr("by")) + " " + manifest.author;
                            if (!manifest.description.empty()) meta += (meta.empty() ? "" : "  -  ") + manifest.description;
                            ImGui::PushTextWrapPos(cw - 30.0f * s);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", meta.c_str());
                            ImGui::PopTextWrapPos();
                            ImGui::PopFont();
                        }
                        ImGui::SetCursorPosX(64.0f * s);
                        {
                            std::string rtext;
                            std::filesystem::path rpath;
                            const bool has_readme =
                                lilith::LoadModReadme(manifest, m.full_path, m.is_dir, active_mods_dir, rtext, rpath);
                            if (has_readme && ImGui::SmallButton(Tr("Readme"))) {
                                mod_readme_title = card_name;
                                mod_readme_text = rtext;
                                mod_preview_path.clear();
                                if (mod_preview_tex != nullptr) {
                                    SDL_DestroyTexture(mod_preview_tex);
                                    mod_preview_tex = nullptr;
                                }
                                std::filesystem::path pv;
                                if (lilith::ResolveModPreviewPath(manifest, m.full_path, m.is_dir, active_mods_dir, pv)) {
                                    mod_preview_path = pv;
                                    if (LowerAsciiMod(pv.extension().string()) == ".bmp") {
                                        SDL_Surface* psurf = SDL_LoadBMP(pv.string().c_str());
                                        if (psurf != nullptr) {
                                            mod_preview_tex = SDL_CreateTextureFromSurface(renderer, psurf);
                                            SDL_DestroySurface(psurf);
                                        }
                                    }
                                }
                                mod_readme_open_request = true;
                            }
                            if (!manifest.source_url.empty()) {
                                if (has_readme) ImGui::SameLine(0.0f, 6.0f * s);
                                if (ImGui::SmallButton(Tr("Check update"))) {
                                    lilith::ModUpdateCheck chk =
                                        lilith::CheckModUpdate(manifest, cfg.offline_mode, true);
                                    mods_status_text = card_name + ": " + chk.detail;
                                    mods_status_col = chk.state == lilith::ModUpdateState::kUpdateAvailable ? kColWarn
                                        : (chk.state == lilith::ModUpdateState::kUpToDate ? kColOk : kColTextMuted);
                                    mod_update_checks[m.file_name] = chk;
                                }
                                const auto uchk = mod_update_checks.find(m.file_name);
                                if (uchk != mod_update_checks.end() &&
                                    uchk->second.state == lilith::ModUpdateState::kUpdateAvailable) {
                                    ImGui::SameLine(0.0f, 6.0f * s);
                                    if (ImGui::SmallButton(Tr("Install update"))) {
                                        std::string uerr;
                                        if (lilith::StageModUpdate(manifest, m.full_path, m.is_dir, active_mods_dir,
                                                                   uchk->second.info, uerr)) {
                                            mods_status_text = card_name + ": " + Tr("update installed");
                                            mods_status_col = kColOk;
                                            show_toast(Tr("Mod update installed"), kColOk);
                                            mod_update_checks.erase(m.file_name);
                                        } else {
                                            mods_status_text = uerr;
                                            mods_status_col = kColFail;
                                        }
                                    }
                                    ImGui::SameLine(0.0f, 6.0f * s);
                                    ImGui::PushFont(fonts.small);
                                    ImGui::TextColored(Rgba(kColWarn), "%s %s", Tr("Update"), uchk->second.info.version.c_str());
                                    ImGui::PopFont();
                                }
                            }
                        }
                        ImGui::PopID();
                        ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                    }
                }
                if (ImGui::BeginPopupModal("delete_mod_confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::PushFont(fonts.body);
                    ImGui::Text("%s: %s", Tr("Delete mod"), pending_delete_mod_name.c_str());
                    ImGui::TextColored(Rgba(kColWarn), "%s", Tr("This removes the file or folder permanently."));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                    if (ImGui::Button(Tr("Delete"), ImVec2(120.0f * s, 34.0f * s))) {
                        for (const auto& m : mods) {
                            if (m.file_name == pending_delete_mod_name) {
                                std::string merr;
                                if (lilith::DeleteCompatMod(m, merr)) {
                                    mods_status_text = std::string(Tr("Deleted")) + ": " + m.name;
                                    mods_status_col = kColOk;
                                    mod_update_checks.erase(m.file_name);
                                    std::string syerr;
                                    lilith::SyncLoadOrderWithMods(active_mods_dir, syerr);
                                    show_toast(Tr("Mod deleted"), kColOk);
                                } else {
                                    mods_status_text = merr;
                                    mods_status_col = kColFail;
                                    show_toast(Tr("Delete failed"), kColFail);
                                }
                                break;
                            }
                        }
                        pending_delete_mod_name.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button(Tr("Cancel"), ImVec2(100.0f * s, 34.0f * s))) {
                        pending_delete_mod_name.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                if (mod_readme_open_request) {
                    ImGui::OpenPopup("mod_readme_view");
                    mod_readme_open_request = false;
                }
                if (ImGui::BeginPopupModal("mod_readme_view", nullptr,
                                           ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar)) {
                    if (ImGui::IsWindowAppearing()) ImGui::SetWindowSize(ImVec2(680.0f * s, 520.0f * s));
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(kColWhite), "%s", mod_readme_title.c_str());
                    ImGui::PopFont();
                    if (mod_preview_tex != nullptr) {
                        ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(mod_preview_tex)),
                                     ImVec2(240.0f * s, 135.0f * s));
                    }
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU));
                    ImGui::BeginChild("mod_readme_scroll", ImVec2(620.0f * s, 360.0f * s), ImGuiChildFlags_Borders);
                    ImGui::PushFont(fonts.small);
                    ImGui::PushTextWrapPos(600.0f * s);
                    ImGui::TextUnformatted(mod_readme_text.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                    if (ImGui::Button(Tr("Close"), ImVec2(120.0f * s, 34.0f * s))) {
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();
            } else if (active_tab == TopTab::kMultiplayer) {
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Multiplayer"));
                ImGui::PopFont();
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                   Tr("Play online with FasterMP, an optional mod by other authors. Servers are run by players, so join only those you trust."));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));

                std::vector<std::filesystem::path> mp_dirs;
                if (!cfg.compat_mods_dir.empty()) mp_dirs.emplace_back(cfg.compat_mods_dir);
                if (!cfg.runner_path.empty()) mp_dirs.push_back(std::filesystem::path(cfg.runner_path).parent_path() / "mods");
                mp_dirs.push_back(profile_dir / "mods");
                const std::filesystem::path mp_default_dir =
                    !cfg.runner_path.empty() ? (std::filesystem::path(cfg.runner_path).parent_path() / "mods") : (profile_dir / "mods");
                const lilith::FasterMpStatus mp_st = lilith::GetFasterMpStatus(mp_dirs);

                auto start_mp_refresh = [&]() {
                    if (mp_loading.load()) return;
                    if (mp_servers_thread.joinable()) mp_servers_thread.join();
                    mp_loading.store(true);
                    {
                        std::lock_guard<std::mutex> lock(mp_mutex);
                        mp_failed = false;
                        mp_error.clear();
                    }
                    mp_servers_thread = std::thread([&]() {
                        std::vector<lilith::FasterMpServer> fetched;
                        std::string err;
                        const bool ok = lilith::FetchFasterMpServers(fetched, err);
                        {
                            std::lock_guard<std::mutex> lock(mp_mutex);
                            if (ok) {
                                mp_servers = std::move(fetched);
                                mp_failed = false;
                                mp_error.clear();
                            } else {
                                mp_failed = true;
                                mp_error = std::move(err);
                            }
                            mp_loaded_once = true;
                        }
                        mp_loading.store(false);
                    });
                };

                if (!mp_name_loaded) {
                    const std::string saved_name = lilith::LoadFasterMpPlayerName();
                    std::snprintf(mp_name, sizeof(mp_name), "%s", saved_name.c_str());
                    mp_name_loaded = true;
                }
                if (mp_st.supported_platform && mp_st.installed && !mp_loaded_once && !mp_loading.load()) {
                    start_mp_refresh();
                }

                std::string local_mp_err;
                std::string local_mp_status;
                bool local_mp_failed = false;
                std::vector<lilith::FasterMpServer> local_servers;
                {
                    std::lock_guard<std::mutex> lock(mp_mutex);
                    local_mp_err = mp_error;
                    local_mp_status = mp_status;
                    local_mp_failed = mp_failed;
                    local_servers = mp_servers;
                }

                if (!mp_st.supported_platform) {
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColWarn), "%s", Tr("FasterMP is available on Windows only."));
                    ImGui::PopFont();
                } else if (!is_compat) {
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColWarn), "%s",
                                       Tr("Multiplayer runs with Blackwall Compatibility."));
                    ImGui::PopFont();
                } else if (!mp_st.installed) {
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x0D0D14FFU, 0.94f));
                    ImGui::BeginChild("MpInstallCard", ImVec2(cw, 184.0f * s), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(24.0f * s, 24.0f * s));
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Install FasterMP"));
                    ImGui::PopFont();
                    ImGui::SetCursorPosX(24.0f * s);
                    ImGui::PushFont(fonts.small);
                    ImGui::PushTextWrapPos(cw - 32.0f * s);
                    ImGui::TextColored(Rgba(kColTextSub), "%s",
                                       Tr("Optional download from fastermp.app (about 48 MB). Verified against the authors' Ed25519 signature and SHA-256 before writing. FasterMP loads only when you press Play online."));
                    ImGui::PopTextWrapPos();
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                    ImGui::SetCursorPosX(24.0f * s);
                    const bool busy_inst = mp_installing.load();
                    if (DrawGhostPillButton("mp_inst_btn",
                                            busy_inst ? Tr("Downloading...") : Tr("Install FasterMP"),
                                            ImVec2(236.0f * s, 44.0f * s), true, s, fonts.body_bold) &&
                        !busy_inst) {
                        if (mp_install_thread.joinable()) mp_install_thread.join();
                        mp_installing.store(true);
                        {
                            std::lock_guard<std::mutex> lock(mp_mutex);
                            mp_error.clear();
                            mp_status = Tr("Downloading and verifying FasterMP...");
                        }
                        mp_install_thread = std::thread([mp_dirs, mp_default_dir, &mp_mutex, &mp_installing, &mp_error, &mp_status, &mp_loaded_once]() {
                            std::string err;
                            const bool ok = lilith::InstallOrEnableFasterMp(mp_dirs, mp_default_dir, err);
                            {
                                std::lock_guard<std::mutex> lock(mp_mutex);
                                if (ok) {
                                    mp_error.clear();
                                    mp_status = "FasterMP installed and verified.";
                                    mp_loaded_once = false;
                                } else {
                                    mp_error = std::move(err);
                                    mp_status.clear();
                                }
                            }
                            mp_installing.store(false);
                        });
                    }
                    if (!local_mp_err.empty()) {
                        ImGui::SameLine(0.0f, 16.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColFail), "%s", local_mp_err.c_str());
                        ImGui::PopFont();
                    } else if (!local_mp_status.empty()) {
                        ImGui::SameLine(0.0f, 16.0f * s);
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColInfo), "%s", local_mp_status.c_str());
                        ImGui::PopFont();
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                } else {
                    if (cfg.compat_no_mods) {
                        ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x22160CFFU, 0.94f));
                        ImGui::BeginChild("MpModsOff", ImVec2(cw, 66.0f * s), ImGuiChildFlags_Borders);
                        ImGui::SetCursorPos(ImVec2(20.0f * s, 20.0f * s));
                        ImGui::PushFont(fonts.body);
                        ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Mods are off"));
                        ImGui::PopFont();
                        ImGui::SameLine(cw - 178.0f * s);
                        ImGui::SetCursorPosY(14.0f * s);
                        if (DrawGhostPillButton("mp_mods_on", Tr("Turn on mods"), ImVec2(156.0f * s, 36.0f * s), false, s, fonts.small)) {
                            lilith::LauncherConfig cand = cfg;
                            cand.compat_no_mods = false;
                            save_candidate(std::move(cand), "Mods enabled");
                        }
                        ImGui::EndChild();
                        ImGui::PopStyleColor();
                        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                    }

                    // Name row
                    const std::string name_trimmed = [&]() {
                        std::string v(mp_name);
                        while (!v.empty() && v.front() == ' ') v.erase(v.begin());
                        while (!v.empty() && v.back() == ' ') v.pop_back();
                        return v;
                    }();
                    const bool name_valid = lilith::ValidateFasterMpPlayerName(name_trimmed);

                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x0D0D14FFU, 0.94f));
                    ImGui::BeginChild("MpNameCard", ImVec2(cw, 108.0f * s), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                    ImGui::PushFont(fonts.body_bold);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Your name"));
                    ImGui::PopFont();
                    ImGui::SameLine(0.0f, 14.0f * s);
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(name_valid ? kColOk : (name_trimmed.empty() ? kColWarn : kColFail)),
                                       "%s", name_valid ? Tr("Valid") : Tr("3 to 16 English letters or digits; spaces, _ and - inside."));
                    ImGui::PopFont();
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 44.0f * s));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(340.0f * s);
                    ImGui::InputText("##mp_player_name", mp_name, sizeof(mp_name));
                    ImGui::PopFont();
                    ImGui::SameLine(0.0f, 18.0f * s);
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Other players see this name in game."));
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));

                    // Server browser card
                    const float mp_footer_h = 84.0f * s;
                    const float srv_card_h = (std::max)(220.0f * s, ch - 230.0f * s - (cfg.compat_no_mods ? 76.0f * s : 0.0f) - mp_footer_h);
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x0D0D14FFU, 0.94f));
                    ImGui::BeginChild("MpServersCard", ImVec2(cw, srv_card_h), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                    ImGui::PushFont(fonts.body_bold);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Server"));
                    ImGui::PopFont();
                    ImGui::SameLine(cw - 140.0f * s);
                    ImGui::SetCursorPosY(10.0f * s);
                    const bool is_loading_srv = mp_loading.load();
                    if (DrawGhostPillButton("mp_ref_btn",
                                            is_loading_srv ? Tr("Loading...") : Tr("Refresh"),
                                            ImVec2(120.0f * s, 32.0f * s), false, s, fonts.small) &&
                        !is_loading_srv) {
                        start_mp_refresh();
                    }
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 48.0f * s));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(cw - 40.0f * s);
                    ImGui::InputTextWithHint("##mp_srv_search", Tr("Search servers"), mp_search, sizeof(mp_search));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));

                    ImGui::SetCursorPosX(20.0f * s);
                    ImGui::BeginChild("MpSrvScroll", ImVec2(cw - 40.0f * s, srv_card_h - 102.0f * s), ImGuiChildFlags_None);
                    auto srv_id_of = [](const lilith::FasterMpServer& sv) { return sv.mode + " " + sv.join; };
                    auto draw_srv_row = [&](const std::string& id, const char* title, const std::string& sub,
                                            const std::string& players_str, const std::string& tooltip) {
                        const bool sel = (mp_chosen == id);
                        ImGui::PushID(id.empty() ? "__f8__" : id.c_str());
                        if (ImGui::RadioButton("##rb", sel)) {
                            mp_chosen = id;
                        }
                        ImGui::SameLine(0.0f, 10.0f * s);
                        ImGui::PushFont(fonts.body_bold);
                        ImGui::TextColored(Rgba(sel ? kColWhite : kColTextSub), "%s", title);
                        ImGui::PopFont();
                        if (!players_str.empty()) {
                            const float pw = ImGui::CalcTextSize(players_str.c_str()).x;
                            ImGui::SameLine((std::max)(260.0f * s, cw - 72.0f * s - pw));
                            ImGui::PushFont(fonts.mono);
                            ImGui::TextColored(Rgba(kColOk), "%s", players_str.c_str());
                            ImGui::PopFont();
                        }
                        if (!sub.empty()) {
                            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 34.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", sub.c_str());
                            ImGui::PopFont();
                        }
                        if (!tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                            ImGui::SetTooltip("%s", tooltip.c_str());
                        }
                        DrawHairlineDivider(cw - 56.0f * s, s);
                        ImGui::PopID();
                    };

                    draw_srv_row("", Tr("Choose in the game with F8"), "", "", "");
                    if (is_loading_srv && local_servers.empty()) {
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Loading servers..."));
                        ImGui::PopFont();
                    } else if (local_mp_failed) {
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColFail), "%s %s", Tr("The server list could not be loaded."), local_mp_err.c_str());
                        ImGui::PopFont();
                    } else {
                        std::string qlow(mp_search);
                        std::transform(qlow.begin(), qlow.end(), qlow.begin(),
                                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        std::vector<const lilith::FasterMpServer*> matches;
                        const lilith::FasterMpServer* pinned = nullptr;
                        for (const auto& sv : local_servers) {
                            if (srv_id_of(sv) == mp_chosen) pinned = &sv;
                            if (qlow.empty()) {
                                matches.push_back(&sv);
                                continue;
                            }
                            std::string hay = sv.name + " " + sv.description;
                            for (const auto& tg : sv.tags) hay += " " + tg;
                            std::transform(hay.begin(), hay.end(), hay.begin(),
                                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                            if (hay.find(qlow) != std::string::npos) matches.push_back(&sv);
                        }
                        auto emit_sv = [&](const lilith::FasterMpServer* sv) {
                            std::string tags_line;
                            for (const auto& tg : sv->tags) {
                                if (tg.rfind("build-", 0) == 0) continue;
                                if (!tags_line.empty()) tags_line += " | ";
                                tags_line += tg;
                            }
                            draw_srv_row(srv_id_of(*sv), sv->name.c_str(), tags_line,
                                         std::to_string(sv->players) + "/" + std::to_string(sv->max_players),
                                         sv->description);
                        };
                        if (pinned != nullptr) emit_sv(pinned);
                        int shown = 0;
                        for (const auto* sv : matches) {
                            if (sv == pinned) continue;
                            emit_sv(sv);
                            if (++shown >= 60) break;
                        }
                        if (matches.empty()) {
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No server matches."));
                            ImGui::PopFont();
                        }
                    }
                    ImGui::EndChild();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));

                    // Play online footer card
                    const bool can_play_online =
                        mp_st.installed && !cfg.compat_no_mods && name_valid && !child_runner.IsRunning() && !mp_installing.load();
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x0D0D14FFU, 0.94f));
                    ImGui::BeginChild("MpStartCard", ImVec2(cw, 74.0f * s), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 16.0f * s));
                    if (!can_play_online) ImGui::BeginDisabled();
                    if (DrawGhostPillButton("mp_play_online", Tr("Play online"), ImVec2(198.0f * s, 42.0f * s), true, s, fonts.body_bold)) {
                        std::string err;
                        const bool name_ok = lilith::SaveFasterMpPlayerName(name_trimmed, err);
                        if (!name_ok) {
                            std::lock_guard<std::mutex> lock(mp_mutex);
                            mp_error = err;
                        } else if (!mp_st.enabled && !lilith::InstallOrEnableFasterMp(mp_dirs, mp_default_dir, err)) {
                            std::lock_guard<std::mutex> lock(mp_mutex);
                            mp_error = err;
                        } else {
                            std::optional<lilith::FasterMpJoinChoice> join_opt;
                            for (const auto& sv : local_servers) {
                                if (srv_id_of(sv) == mp_chosen) {
                                    join_opt = lilith::FasterMpJoinChoice{sv.join, sv.fingerprint, sv.mode};
                                    break;
                                }
                            }
                            if (lilith::SaveFasterMpJoinChoice(join_opt, err)) {
                                trigger_play(true);
                            } else {
                                std::lock_guard<std::mutex> lock(mp_mutex);
                                mp_error = err;
                            }
                        }
                    }
                    if (!can_play_online) ImGui::EndDisabled();
                    ImGui::SameLine(0.0f, 18.0f * s);
                    ImGui::SetCursorPosY(20.0f * s);
                    ImGui::PushFont(fonts.small);
                    ImGui::PushTextWrapPos(cw - 24.0f * s);
                    if (!local_mp_err.empty()) {
                        ImGui::TextColored(Rgba(kColFail), "%s", local_mp_err.c_str());
                    } else {
                        ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                           Tr("Joins the selected server once the world loads. FasterMP loads only when you start here."));
                    }
                    ImGui::PopTextWrapPos();
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                }
            } else if (active_tab == TopTab::kSystem) {
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("System"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                const char* ssubs[] = {Tr("Health"), Tr("Console"), Tr("Check my PC")};
                sys_sub = static_cast<SystemSubTab>(DrawSegmentedControl("sys_sub", ssubs, 3,
                                                                         sys_sub == SystemSubTab::kSelfTest ? 2 : static_cast<int>(sys_sub),
                                                                         460.0f * s, 42.0f * s, s, fonts.body_bold));
                ImGui::Dummy(ImVec2(0.0f, 18.0f * s));

                if (sys_sub == SystemSubTab::kHealth) {
                    const float hw = cw - 368.0f * s;
                    auto hrow = [&](const char* label, const std::string& val, std::uint32_t c) {
                        const float ry = ImGui::GetCursorPosY();
                        ImGui::PushFont(fonts.body_bold);
                        ImGui::TextColored(Rgba(kColWhite), "%s", label);
                        ImGui::PopFont();
                        ImGui::SetCursorPos(ImVec2(246.0f * s, ry));
                        ImGui::PushTextWrapPos(hw - 8.0f * s);
                        ImGui::TextColored(Rgba(c), "%s", val.c_str());
                        ImGui::PopTextWrapPos();
                        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                        DrawHairlineDivider(hw, s);
                    };
                    const std::filesystem::path sc_dir_sys = is_compat
                        ? (cfg.cache_root.empty() ? (profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility"))
                        : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
                    const Uint64 now_sys_ms = SDL_GetTicks();
                    if (last_shader_scan_ms == 0 || now_sys_ms - last_shader_scan_ms > 5000ULL) {
                        last_shader_scan_ms = now_sys_ms;
                        const auto st = lilith::MeasureDirectoryStats(sc_dir_sys, 50000);
                        cached_shader_count = st.file_count;
                        cached_shader_bytes = st.total_bytes;
                    }
                    hrow(Tr("GPU Adapter"), gpu_label + (gpu_vram.empty() ? "" : ("  (" + gpu_vram + ")")), kColTextSub);
                    hrow(Tr("Host Check"),
                         !doc_queried ? Tr("Not checked") : (doc_ready ? (doc_pass ? Tr("PASS") : Tr("WARN")) : Tr("Running...")),
                         !doc_queried ? kColTextMuted : (doc_ready ? (doc_pass ? kColOk : kColWarn) : kColWarn));
                    hrow(Tr("Game folder"), pkg_ok ? cfg.package_dir : Tr("Not selected"), pkg_ok ? kColOk : kColWarn);
                    hrow(Tr("Runner Binary"), runner_ok ? cfg.runner_path : Tr("MISSING"), runner_ok ? kColOk : kColFail);
                    hrow(Tr("Profile Isolation"), profile_dir.filename().string(), kColInfo);
                    hrow(Tr("Shader Cache"),
                         std::to_string(cached_shader_count) + " " + Tr("files") + " (" + FormatBytesShort(cached_shader_bytes) + ")",
                         cached_shader_count > 0 ? kColOk : kColTextMuted);

                    const float health_rows_end = ImGui::GetCursorPosY();
                    ImGui::SetCursorPos(ImVec2(hw + 30.0f * s, 124.0f * s));
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                    ImGui::BeginChild("HelpBox", ImVec2(336.0f * s, 356.0f * s), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(22.0f * s, 20.0f * s));
                    ImGui::BeginGroup();
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Diagnostics"));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                    ImGui::PushTextWrapPos(312.0f * s);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Export a redacted local zip containing logs, config, and doctor output."));
                    ImGui::PopTextWrapPos();
                    ImGui::Dummy(ImVec2(0.0f, 16.0f * s));
                    if (DrawGhostPillButton("sys_zip", Tr("Export Support Zip"), ImVec2(288.0f * s, 42.0f * s), false, s, fonts.small)) {
                        std::filesystem::path zp, bd;
                        std::string err, doc_raw;
                        { std::lock_guard<std::mutex> lock(doctor_state.mutex); doc_raw = doctor_state.raw_json; }
                        std::vector<lilith::WindowsEventRecord> we;
                        { std::lock_guard<std::mutex> lock(win_events_mutex); we = last_win_events; }
                        if (lilith::ExportSupportBundleZip(cfg.data_root, cfg, log_buffer.Snapshot(), doc_raw, we, zp, bd, err)) {
                            log_buffer.Push(lilith::LogSignal::kPass, "diagnostics", "Exported: " + zp.string());
                            show_toast(Tr("Support zip exported"), kColOk);
                        } else {
                            inline_error_banner = err;
                            show_toast(Tr("Export failed"), kColFail);
                        }
                    }
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                    if (DrawGhostPillButton("sys_logs", Tr("Open Logs Folder"), ImVec2(288.0f * s, 42.0f * s), false, s, fonts.small)) {
                        OpenDirectoryInExplorer(std::filesystem::path(cfg.data_root) / "logs");
                    }
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                    if (DrawGhostPillButton("sys_clrcache", Tr("Clear Shader Cache"), ImVec2(288.0f * s, 42.0f * s), false, s, fonts.small)) {
                        show_clear_cache_confirm = true;
                    }
                    ImGui::EndGroup();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();

                    // Pre-flight system checklist (issue #1): compatibility mode.
                    if (!preflight_state.started) start_preflight_probe();
                    std::vector<lilith::PreflightItem> pf_items;
                    bool pf_ready = false;
                    {
                        std::lock_guard<std::mutex> lock(preflight_state.mutex);
                        pf_ready = preflight_state.ready;
                        pf_items = preflight_state.items;
                    }
                    const float pf_top = (std::max)(health_rows_end, 124.0f * s + 356.0f * s + 14.0f * s);
                    ImGui::SetCursorPos(ImVec2(0.0f, pf_top));
                    const float pf_screen_y = ImGui::GetCursorScreenPos().y;
                    const float pf_bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y - 8.0f * s;
                    const float pf_h = (std::max)(180.0f * s, pf_bottom - pf_screen_y);
                    static bool pf_show_dismissed = false;
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                    ImGui::BeginChild("PreflightCard", ImVec2(cw, pf_h), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(22.0f * s, 10.0f * s));
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Pre-flight checklist"));
                    ImGui::PopFont();
                    ImGui::SameLine(0.0f, 16.0f * s);
                    if (DrawGhostPillButton("pf_recheck", pf_ready ? Tr("Recheck") : Tr("Checking..."), ImVec2(132.0f * s, 30.0f * s), false, s, fonts.small)) {
                        start_preflight_probe();
                    }
                    const int pf_dismissed_n = lilith::PreflightDismissedCount(cfg.preflight_dismissed);
                    if (pf_dismissed_n > 0) {
                        ImGui::SameLine(0.0f, 8.0f * s);
                        char pf_dlbl[64];
                        std::snprintf(pf_dlbl, sizeof(pf_dlbl), "%s (%d)", pf_show_dismissed ? Tr("Hide dismissed") : Tr("Show dismissed"), pf_dismissed_n);
                        if (DrawGhostPillButton("pf_dism_toggle", pf_dlbl, ImVec2(170.0f * s, 30.0f * s), pf_show_dismissed, s, fonts.small)) {
                            pf_show_dismissed = !pf_show_dismissed;
                        }
                    }
                    int pf_warn_n = 0, pf_pass_n = 0, pf_info_n = 0;
                    for (const auto& it : pf_items) {
                        if (lilith::PreflightIsDismissed(cfg.preflight_dismissed, it.id)) continue;
                        if (it.status == lilith::PreflightStatus::kWarn || it.status == lilith::PreflightStatus::kFail) ++pf_warn_n;
                        else if (it.status == lilith::PreflightStatus::kPass) ++pf_pass_n;
                        else ++pf_info_n;
                    }
                    static bool pf_show_all = false;
                    if (pf_ready && pf_pass_n > 0) {
                        char pf_all_lbl[64];
                        std::snprintf(pf_all_lbl, sizeof(pf_all_lbl), "%s (%d)", pf_show_all ? Tr("Issues only") : Tr("Show all checks"), pf_pass_n);
                        ImGui::SameLine(0.0f, 8.0f * s);
                        if (DrawGhostPillButton("pf_all_toggle", pf_all_lbl, ImVec2(180.0f * s, 30.0f * s), pf_show_all, s, fonts.small)) {
                            pf_show_all = !pf_show_all;
                        }
                    }
                    ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
                    ImGui::PushFont(fonts.small);
                    if (pf_ready) {
                        char pf_sum[160];
                        if (pf_warn_n > 0) {
                            std::snprintf(pf_sum, sizeof(pf_sum), "%s: %d  %s: %d  %s: %d. %s",
                                          Tr("Warnings"), pf_warn_n, Tr("Passed"), pf_pass_n, Tr("Info"), pf_info_n,
                                          Tr("Soft warnings never block launching."));
                            ImGui::TextColored(Rgba(kColWarn), "%s", pf_sum);
                        } else {
                            std::snprintf(pf_sum, sizeof(pf_sum), "%s: %d  %s: %d. %s",
                                          Tr("Passed"), pf_pass_n, Tr("Info"), pf_info_n,
                                          Tr("Soft warnings never block launching."));
                            ImGui::TextColored(Rgba(kColOk), "%s", pf_sum);
                        }
                    } else {
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Compatibility mode checks. Soft warnings never block launching."));
                    }
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
                    ImGui::Separator();
                    const float pf_inner_w = cw - 44.0f * s;
                    ImGui::PushFont(fonts.small);
                    if (!pf_ready) {
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Running pre-flight probes..."));
                    } else {
                        int pf_shown = 0;
                        for (const auto& it : pf_items) {
                            const bool dismissed = lilith::PreflightIsDismissed(cfg.preflight_dismissed, it.id);
                            if (dismissed && !pf_show_dismissed) continue;
                            if (it.status == lilith::PreflightStatus::kPass && !pf_show_all) continue;
                            ++pf_shown;
                            const std::uint32_t st_col = dismissed ? kColTextMuted
                                : (it.status == lilith::PreflightStatus::kPass ? kColOk
                                   : (it.status == lilith::PreflightStatus::kWarn ? kColWarn
                                      : (it.status == lilith::PreflightStatus::kFail ? kColFail : kColInfo)));
                            ImGui::PushID(it.id.c_str());
                            const float pf_x0 = ImGui::GetCursorPosX();
                            const ImVec2 row0 = ImGui::GetCursorScreenPos();
                            ImDrawList* pdl = ImGui::GetWindowDrawList();
                            pdl->AddCircleFilled(ImVec2(row0.x + 6.0f * s, row0.y + 10.0f * s), 4.0f * s, Col(st_col));
                            ImGui::SetCursorPosX(pf_x0 + 20.0f * s);
                            ImGui::PushFont(fonts.body_bold);
                            ImGui::TextColored(Rgba(dismissed ? kColTextMuted : kColWhite), "%s", Tr(it.title.c_str()));
                            ImGui::PopFont();
                            ImGui::SameLine(0.0f, 10.0f * s);
                            ImGui::TextColored(Rgba(st_col), "%s", lilith::PreflightStatusName(it.status));
                            bool pf_had_btn = false;
                            if (!it.copy_command.empty()) {
                                ImGui::SameLine(0.0f, 14.0f * s);
                                pf_had_btn = true;
                                if (DrawGhostPillButton("pf_copy", Tr("Copy command"), ImVec2(150.0f * s, 26.0f * s), false, s, fonts.small)) {
                                    SDL_SetClipboardText(it.copy_command.c_str());
                                    show_toast(Tr("Command copied"), kColInfo);
                                }
                            }
                            if (it.action == "rebar") {
                                ImGui::SameLine(0.0f, 10.0f * s);
                                pf_had_btn = true;
                                if (DrawGhostPillButton("pf_open_rebar", Tr("Open ReBAR setting"), ImVec2(176.0f * s, 26.0f * s), false, s, fonts.small)) {
                                    active_tab = TopTab::kSettings;
                                    settings_sub = SettingsSubTab::kAdvanced;
                                }
                            }
                            if (it.dismissible) {
                                if (dismissed) {
                                    ImGui::SameLine(0.0f, 10.0f * s);
                                    pf_had_btn = true;
                                    if (DrawGhostPillButton("pf_restore", Tr("Restore"), ImVec2(96.0f * s, 26.0f * s), false, s, fonts.small)) {
                                        // Remove this id from the dismissed list.
                                        std::string out;
                                        std::size_t start = 0;
                                        const std::string& csv = cfg.preflight_dismissed;
                                        while (start <= csv.size()) {
                                            const std::size_t pos = csv.find(',', start);
                                            const std::string piece = csv.substr(start, pos == std::string::npos ? std::string::npos : pos - start);
                                            if (!piece.empty() && piece != it.id) {
                                                if (!out.empty()) out += ",";
                                                out += piece;
                                            }
                                            if (pos == std::string::npos) break;
                                            start = pos + 1;
                                        }
                                        lilith::LauncherConfig cand = cfg;
                                        cand.preflight_dismissed = out;
                                        save_candidate(std::move(cand), "Pre-flight warning restored");
                                    }
                                } else if (it.status == lilith::PreflightStatus::kWarn || it.status == lilith::PreflightStatus::kFail) {
                                    ImGui::SameLine(0.0f, 10.0f * s);
                                    pf_had_btn = true;
                                    if (DrawGhostPillButton("pf_dismiss", Tr("Dismiss"), ImVec2(96.0f * s, 26.0f * s), false, s, fonts.small)) {
                                        lilith::LauncherConfig cand = cfg;
                                        cand.preflight_dismissed = lilith::PreflightDismiss(cfg.preflight_dismissed, it.id);
                                        save_candidate(std::move(cand), "Pre-flight warning dismissed");
                                    }
                                }
                            }
                            // Detail goes on the same line when it fits, else below.
                            const float pf_avail = ImGui::GetContentRegionAvail().x - 8.0f * s;
                            const float pf_one_line_need = ImGui::CalcTextSize(it.detail.c_str()).x + (pf_had_btn ? 14.0f * s : 16.0f * s);
                            if (!pf_had_btn && pf_one_line_need <= pf_avail) {
                                ImGui::SameLine(0.0f, 16.0f * s);
                                ImGui::TextColored(Rgba(dismissed ? kColTextMuted : kColTextSub), "%s", it.detail.c_str());
                            } else {
                                std::string pf_short = it.detail;
                                const float pf_wrap_avail = (ImGui::GetContentRegionMax().x - (pf_x0 + 20.0f * s)) - 8.0f * s;
                                if (pf_had_btn) {
                                    ImGui::SameLine(0.0f, 14.0f * s);
                                    if (ImGui::CalcTextSize(it.detail.c_str()).x <= pf_avail) {
                                        ImGui::TextColored(Rgba(dismissed ? kColTextMuted : kColTextSub), "%s", it.detail.c_str());
                                        pf_short.clear();
                                    } else {
                                        while (pf_short.size() > 3 && ImGui::CalcTextSize((pf_short + "...").c_str()).x > pf_avail) pf_short.pop_back();
                                        pf_short += "...";
                                        ImGui::TextColored(Rgba(dismissed ? kColTextMuted : kColTextSub), "%s", pf_short.c_str());
                                        pf_short.clear();
                                    }
                                }
                                if (!pf_short.empty()) {
                                    ImGui::SetCursorPosX(pf_x0 + 20.0f * s);
                                    ImGui::PushTextWrapPos(pf_x0 + 20.0f * s + pf_wrap_avail);
                                    ImGui::TextColored(Rgba(dismissed ? kColTextMuted : kColTextSub), "%s", pf_short.c_str());
                                    ImGui::PopTextWrapPos();
                                }
                            }
                            ImGui::PopID();
                            ImGui::Dummy(ImVec2(0.0f, 3.0f * s));
                            DrawHairlineDivider(pf_inner_w, s);
                            ImGui::Dummy(ImVec2(0.0f, 1.0f * s));
                        }
                        if (pf_shown == 0) {
                            ImGui::TextColored(Rgba(kColOk), "%s", Tr("No issues need attention."));
                        }
                    }
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                } else if (sys_sub == SystemSubTab::kSelfTest) {
                    bool st_running = false;
                    bool st_has_report = false;
                    lilith::SelfTestReport st_report;
                    std::string st_error;
                    std::string st_saved;
                    {
                        std::lock_guard<std::mutex> st_lock(selftest_mutex);
                        st_running = selftest_running;
                        st_has_report = selftest_has_report;
                        st_report = selftest_report;
                        st_error = selftest_error;
                        st_saved = selftest_saved_path;
                    }
                    ImGui::PushFont(fonts.page);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Check my PC"));
                    ImGui::PopFont();
                    ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                       Tr("Read-only self-test run in a short-lived helper process: adapter, D3D12 features, ReBAR / GPU heap, shader compile, present and memory room."));
                    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));

                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                    ImGui::BeginChild("selftest_card", ImVec2(cw, ch - 120.0f * s), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 16.0f * s));
                    if (DrawGhostPillButton("st_run", st_has_report ? Tr("Re-run Self-Test") : Tr("Run Self-Test"),
                                            ImVec2(220.0f * s, 38.0f * s), true, s, fonts.small)) {
                        bool already_running = false;
                        {
                            std::lock_guard<std::mutex> st_lock(selftest_mutex);
                            already_running = selftest_running;
                            if (!already_running) {
                                selftest_running = true;
                                selftest_error.clear();
                            }
                        }
                        if (!already_running) {
                            if (selftest_thread.joinable()) selftest_thread.join();
                            int gpu_heap_flag = -1;
                            {
                                std::lock_guard<std::mutex> dl(doctor_state.mutex);
                                if (doctor_state.ready && doctor_state.report.valid) {
                                    gpu_heap_flag = doctor_state.report.gpu_upload_heap_supported ? 1 : 0;
                                }
                            }
                            const std::filesystem::path st_out =
                                std::filesystem::path(cfg.data_root) / "diagnostics" /
                                ("selftest-" + lilith::CurrentUtcTimestampCompact() + ".json");
                            const std::filesystem::path st_exe = launcher_exe;
                            selftest_thread = std::thread([&, st_exe, st_out, gpu_heap_flag]() {
                                lilith::SelfTestReport rep;
                                std::string err;
                                const bool ok = lilith::RunSelfTestProcess(st_exe, st_out, gpu_heap_flag, 60000, rep, err);
                                std::lock_guard<std::mutex> st_lock(selftest_mutex);
                                if (ok) {
                                    selftest_report = rep;
                                    selftest_has_report = true;
                                    selftest_saved_path = st_out.string();
                                    selftest_error.clear();
                                } else {
                                    selftest_error = err;
                                }
                                selftest_running = false;
                            });
                        }
                    }
                    ImGui::SameLine(0.0f, 14.0f * s);
                    if (st_running) {
                        ImGui::PushFont(fonts.body);
                        ImGui::TextColored(Rgba(kColInfo), "%s", Tr("Running self-test helper process..."));
                        ImGui::PopFont();
                    } else if (st_has_report) {
                        const int st_pass = st_report.Count(lilith::SelfTestStatus::kPass);
                        const int st_warn = st_report.Count(lilith::SelfTestStatus::kWarn);
                        const int st_fail = st_report.Count(lilith::SelfTestStatus::kFail);
                        ImGui::PushFont(fonts.body);
                        const std::string st_pass_l = std::string(Tr("Pass")) + ": ";
                        const std::string st_warn_l = std::string(Tr("Warn")) + ": ";
                        const std::string st_fail_l = std::string(Tr("Fail")) + ": ";
                        ImGui::TextColored(Rgba(st_fail > 0 ? kColFail : (st_warn > 0 ? kColWarn : kColOk)), "%s%d   %s%d   %s%d",
                                           st_pass_l.c_str(), st_pass, st_warn_l.c_str(), st_warn, st_fail_l.c_str(), st_fail);
                        ImGui::PopFont();
                        ImGui::SameLine(0.0f, 16.0f * s);
                        if (DrawGhostPillButton("st_copy", Tr("Copy Report"), ImVec2(148.0f * s, 34.0f * s), false, s, fonts.small)) {
                            const std::string txt = st_report.ToText();
                            SDL_SetClipboardText(txt.c_str());
                            show_toast(Tr("Self-test report copied"), kColInfo);
                        }
                        ImGui::SameLine(0.0f, 8.0f * s);
                        if (DrawGhostPillButton("st_open", Tr("Open Diagnostics Folder"), ImVec2(220.0f * s, 34.0f * s), false, s, fonts.small)) {
                            std::error_code oec;
                            const std::filesystem::path diag_dir = std::filesystem::path(cfg.data_root) / "diagnostics";
                            std::filesystem::create_directories(diag_dir, oec);
                            OpenDirectoryInExplorer(diag_dir);
                        }
                    } else {
                        ImGui::PushFont(fonts.body);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Not run yet."));
                        ImGui::PopFont();
                    }
                    if (!st_error.empty()) {
                        ImGui::SetCursorPos(ImVec2(20.0f * s, 64.0f * s));
                        ImGui::PushFont(fonts.small);
                        ImGui::TextColored(Rgba(kColFail), "%s: %s", Tr("Self-test failed"), st_error.c_str());
                        ImGui::PopFont();
                    }

                    if (st_has_report) {
                        float sy = 68.0f * s;
                        if (!st_saved.empty()) {
                            ImGui::SetCursorPos(ImVec2(20.0f * s, sy));
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s: %s  |  %s", Tr("Saved"), st_saved.c_str(), st_report.timestamp.c_str());
                            ImGui::PopFont();
                            sy += 26.0f * s;
                        }
                        for (const auto& row : st_report.rows) {
                            ImGui::SetCursorPos(ImVec2(20.0f * s, sy));
                            ImGui::PushFont(fonts.body_bold);
                            const std::uint32_t rc = row.status == lilith::SelfTestStatus::kPass ? kColOk
                                : (row.status == lilith::SelfTestStatus::kWarn ? kColWarn
                                   : (row.status == lilith::SelfTestStatus::kFail ? kColFail : kColInfo));
                            ImGui::TextColored(Rgba(rc), "[%-4s]", lilith::SelfTestStatusName(row.status));
                            ImGui::SameLine(0.0f, 8.0f * s);
                            ImGui::TextColored(Rgba(kColWhite), "%s", row.title.c_str());
                            ImGui::PopFont();
                            ImGui::SameLine(0.0f, 16.0f * s);
                            ImGui::PushFont(fonts.small);
                            ImGui::TextColored(Rgba(kColTextSub), "%s", row.value.c_str());
                            if (!row.setting.empty()) {
                                const SettingsSubTab target_sub =
                                    row.setting == "Graphics" ? SettingsSubTab::kGraphics
                                    : (row.setting == "Display" ? SettingsSubTab::kDisplay : SettingsSubTab::kAdvanced);
                                ImGui::SameLine(0.0f, 14.0f * s);
                                ImGui::PushID(row.id.c_str());
                                if (DrawGhostPillButton("st_fix", Tr("Open setting"), ImVec2(126.0f * s, 28.0f * s), false, s, fonts.small)) {
                                    settings_sub = target_sub;
                                    active_tab = TopTab::kSettings;
                                }
                                ImGui::PopID();
                            }
                            ImGui::SetCursorPos(ImVec2(78.0f * s, sy + 22.0f * s));
                            ImGui::PushTextWrapPos(cw - 40.0f * s);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", row.detail.c_str());
                            ImGui::PopTextWrapPos();
                            ImGui::PopFont();
                            sy += 54.0f * s;
                        }
                    } else if (!st_running) {
                        ImGui::SetCursorPos(ImVec2(20.0f * s, 68.0f * s));
                        ImGui::PushFont(fonts.small);
                        ImGui::PushTextWrapPos(cw - 40.0f * s);
                        ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                           Tr("Checks the selected GPU adapter, D3D12 feature level (SM 6.6, Enhanced Barriers, Mesh Shaders, DXR), Resizable BAR / GPU upload heap state, a small shader compile, a hidden swap-chain present loop, and commit/page-file headroom against 24 GB. Requires no network and changes no settings."));
                        ImGui::PopTextWrapPos();
                        ImGui::PopFont();
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                } else {
                    const char* flt[] = {Tr("All"), Tr("Warnings"), Tr("Errors")};
                    console_filter = static_cast<ConsoleFilter>(DrawSegmentedControl("con_flt", flt, 3, static_cast<int>(console_filter),
                                                                                      340.0f * s, 38.0f * s, s, fonts.small));
                    ImGui::SameLine(cw - 256.0f * s);
                    if (DrawGhostPillButton("con_clr", Tr("Clear"), ImVec2(100.0f * s, 38.0f * s), false, s, fonts.small)) log_buffer.Clear();
                    ImGui::SameLine(0.0f, 10.0f * s);
                    if (DrawGhostPillButton("con_op", Tr("Open Logs"), ImVec2(146.0f * s, 38.0f * s), false, s, fonts.small)) {
                        OpenDirectoryInExplorer(std::filesystem::path(cfg.data_root) / "logs");
                    }
                    ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU, 0.94f));
                    ImGui::BeginChild("LogPane", ImVec2(cw, ch - 166.0f * s), ImGuiChildFlags_Borders);
                    ImGui::PushFont(fonts.mono);
                    const auto entries = log_buffer.Snapshot();
                    for (const auto& e : entries) {
                        if (console_filter == ConsoleFilter::kWarnings &&
                            e.signal != lilith::LogSignal::kWarn && e.signal != lilith::LogSignal::kFail && e.signal != lilith::LogSignal::kStderr) continue;
                        if (console_filter == ConsoleFilter::kErrors &&
                            e.signal != lilith::LogSignal::kFail && e.signal != lilith::LogSignal::kStderr) continue;
                        ImGui::SetCursorPosX(12.0f * s);
                        ImGui::TextColored(SignalVec4(e.signal), "[%-6s]", lilith::LogSignalTag(e.signal));
                        ImGui::SameLine();
                        ImGui::TextWrapped("%s", e.text.c_str());
                    }
                    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                }
            } else if (active_tab == TopTab::kBenchmark) {
                auto bench_fmt1 = [](double bv) -> std::string {
                    char bbuf[32];
                    std::snprintf(bbuf, sizeof(bbuf), "%.1f", bv);
                    return std::string(bbuf);
                };
                const bool bench_running = is_running && progress_label == "Running benchmark...";
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
                ImGui::BeginChild("bench_scroll", ImVec2(cw, ch), ImGuiChildFlags_None);
                const float bw = (std::max)(760.0f * s, ImGui::GetContentRegionAvail().x - 14.0f * s);

                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Benchmark"));
                ImGui::PopFont();
                ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                   Tr("Run pacing benchmarks through Blackwall Compatibility and compare profiles and presets."));
                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));

                if (bench_running) {
                    const auto bl_entries = log_buffer.Snapshot();
                    for (const auto& e : bl_entries) bench_progress.FeedLine(e.text);
                    if (bench_progress.total > 0) {
                        progress_fraction = 0.05f + 0.9f * (static_cast<float>(bench_progress.done) / static_cast<float>(bench_progress.total));
                    }
                }

                if (!is_compat) {
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Benchmark is only available when Blackwall Compatibility is the selected engine."));
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                }

                // --- Setup card -----------------------------------------------------
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                ImGui::BeginChild("bench_setup_card", ImVec2(bw, 252.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Run setup"));
                ImGui::PopFont();

                ImGui::PushFont(fonts.small);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 54.0f * s));
                ImGui::TextColored(Rgba(kColTextSub), "%s", Tr("Warmup (s)"));
                ImGui::SameLine(0.0f, 8.0f * s);
                ImGui::SetNextItemWidth(84.0f * s);
                ImGui::InputInt("##bench_warm", &bench_warmup_s, 0, 0);
                if (bench_warmup_s < 1) bench_warmup_s = 1;
                if (bench_warmup_s > 600) bench_warmup_s = 600;
                ImGui::SameLine(0.0f, 18.0f * s);
                ImGui::TextColored(Rgba(kColTextSub), "%s", Tr("Measure (s)"));
                ImGui::SameLine(0.0f, 8.0f * s);
                ImGui::SetNextItemWidth(84.0f * s);
                ImGui::InputInt("##bench_meas", &bench_measure_s, 0, 0);
                if (bench_measure_s < 1) bench_measure_s = 1;
                if (bench_measure_s > 900) bench_measure_s = 900;
                ImGui::SameLine(0.0f, 18.0f * s);
                ImGui::TextColored(Rgba(kColTextSub), "%s", Tr("Rounds"));
                ImGui::SameLine(0.0f, 8.0f * s);
                ImGui::SetNextItemWidth(70.0f * s);
                ImGui::InputInt("##bench_rounds", &bench_rounds, 0, 0);
                if (bench_rounds < 1) bench_rounds = 1;
                if (bench_rounds > 20) bench_rounds = 20;
                ImGui::SameLine(0.0f, 18.0f * s);
                const char* bench_stress_items[] = {Tr("Stress: none"), Tr("Stress: traffic"), Tr("Stress: crowd"), Tr("Stress: both")};
                ImGui::SetNextItemWidth(176.0f * s);
                ImGui::Combo("##bench_stress", &bench_stress_idx, bench_stress_items, 4);
                ImGui::SameLine(0.0f, 18.0f * s);
                ImGui::Checkbox(Tr("Keep frame limit"), &bench_keep_limit);

                ImGui::SetCursorPos(ImVec2(20.0f * s, 98.0f * s));
                ImGui::Checkbox(Tr("Visual quality score"), &bench_visual_enabled);
                ImGui::SameLine(0.0f, 12.0f * s);
                ImGui::BeginDisabled(!bench_visual_enabled);
                ImGui::SetNextItemWidth(240.0f * s);
                ImGui::SliderFloat("##bench_vq", &bench_visual_quality, 0.0f, 100.0f, "%.0f / 100");
                ImGui::EndDisabled();
                ImGui::SameLine(0.0f, 18.0f * s);
                ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Score = 35% avg FPS, 25% 1% low, 15% pacing smoothness, 25% visual quality (when measured)."));

                auto bench_toggle_list = [](std::vector<std::string>& list, const std::string& value, bool on) {
                    auto it = std::find(list.begin(), list.end(), value);
                    if (on && it == list.end()) list.push_back(value);
                    if (!on && it != list.end()) list.erase(it);
                };

                ImGui::SetCursorPos(ImVec2(20.0f * s, 140.0f * s));
                ImGui::TextColored(Rgba(kColTextSub), "%s", Tr("Preset matrix"));
                const char* bench_presets[] = {"max-fps", "performance", "balanced", "quality", "max-quality"};
                float bcx = 20.0f * s + 132.0f * s;
                for (const char* bp : bench_presets) {
                    const bool on = std::find(bench_matrix_presets.begin(), bench_matrix_presets.end(), bp) != bench_matrix_presets.end();
                    ImGui::SetCursorPos(ImVec2(bcx, 136.0f * s));
                    bool v = on;
                    std::string bl = bp;
                    if (ImGui::Checkbox(bl.c_str(), &v)) bench_toggle_list(bench_matrix_presets, bp, v);
                    bcx += ImGui::CalcTextSize(bp).x + 40.0f * s + 26.0f * s;
                }

                ImGui::SetCursorPos(ImVec2(20.0f * s, 174.0f * s));
                ImGui::TextColored(Rgba(kColTextSub), "%s", Tr("Saved profiles"));
                auto bench_profiles_avail = lilith::ListNamedProfiles(cfg.data_root);
                bench_profiles_avail.erase(
                    std::remove(bench_profiles_avail.begin(), bench_profiles_avail.end(), std::string("Default")),
                    bench_profiles_avail.end());
                if (bench_profiles_avail.empty()) {
                    ImGui::SameLine(0.0f, 12.0f * s);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("None saved yet."));
                } else {
                    float pcx = 20.0f * s + 132.0f * s;
                    int shown = 0;
                    for (const auto& pn : bench_profiles_avail) {
                        if (shown >= 6) break;
                        ++shown;
                        const bool on = std::find(bench_matrix_profiles.begin(), bench_matrix_profiles.end(), pn) != bench_matrix_profiles.end();
                        ImGui::SetCursorPos(ImVec2(pcx, 170.0f * s));
                        bool v = on;
                        std::string lbl = pn;
                        if (ImGui::Checkbox(lbl.c_str(), &v)) bench_toggle_list(bench_matrix_profiles, pn, v);
                        pcx += ImGui::CalcTextSize(pn.c_str()).x + 40.0f * s + 26.0f * s;
                    }
                }

                ImGui::SetCursorPos(ImVec2(20.0f * s, 206.0f * s));
                ImGui::BeginDisabled(!is_compat || is_running || cfg.runner_path.empty() || cfg.package_dir.empty());
                if (DrawGhostPillButton("bench_start", Tr("Start Benchmark"), ImVec2(196.0f * s, 36.0f * s), true, s, fonts.small)) {
                    lilith::BenchmarkOptions bo;
                    bo.warmup_s = bench_warmup_s;
                    bo.measure_s = bench_measure_s;
                    bo.rounds = bench_rounds;
                    static const char* kStress[] = {"none", "traffic", "crowd", "both"};
                    bo.stress = kStress[std::clamp(bench_stress_idx, 0, 3)];
                    bo.keep_frame_limit = bench_keep_limit;
                    bo.visual_quality_enabled = bench_visual_enabled;
                    bo.visual_quality = static_cast<double>(bench_visual_quality);
                    const auto variants = lilith::BuildBenchmarkVariants(cfg, bench_matrix_profiles, bench_matrix_presets, cfg.data_root);
                    std::vector<std::string> specs;
                    for (const auto& v : variants) specs.push_back(v.spec);
                    const std::filesystem::path out = std::filesystem::path(cfg.data_root) / "benchmarks" / "_live";
                    std::error_code oec;
                    std::filesystem::remove_all(out, oec);
                    std::filesystem::create_directories(out, oec);
                    bench_out_dir = out.string();
                    const lilith::StageCommand bcmd = lilith::BuildBenchmarkCommand(cfg, bo, out, specs);
                    const std::filesystem::path blogs = std::filesystem::path(cfg.data_root) / "logs";
                    const lilith::EnvBuildResult benv = lilith::BuildChildEnvironment(cfg, lilith::CaptureProcessEnvironment(), blogs);
                    std::string berr;
                    if (child_runner.Start(bcmd, benv, blogs, log_buffer, false, berr)) {
                        active_run_is_play = false;
                        progress_label = "Running benchmark...";
                        progress_fraction = 0.05f;
                        bench_progress = lilith::BenchProgress{};
                        bench_report = lilith::BenchmarkReport{};
                        bench_frame_ms.clear();
                        bench_saved_dir.clear();
                        bench_error.clear();
                        bench_started_ms = SDL_GetTicks();
                        const Uint64 per_round_ms = static_cast<Uint64>(bench_warmup_s + bench_measure_s + 10) * 1000ULL;
                        bench_estimate_ms = per_round_ms * static_cast<Uint64>((std::max)(std::size_t(1), variants.size())) * static_cast<Uint64>(bench_rounds);
                    } else {
                        bench_error = berr;
                        log_buffer.Push(lilith::LogSignal::kFail, "benchmark", berr);
                    }
                }
                ImGui::EndDisabled();
                ImGui::SameLine(0.0f, 10.0f * s);
                if (bench_running) {
                    if (DrawGhostPillButton("bench_stop", Tr("Stop"), ImVec2(120.0f * s, 36.0f * s), false, s, fonts.small)) {
                        child_runner.RequestStop(2000);
                    }
                }
                ImGui::SameLine(0.0f, 18.0f * s);
                if (bench_running) {
                    const Uint64 elapsed_ms = SDL_GetTicks() - bench_started_ms;
                    const float bf = bench_estimate_ms > 0 ? std::min(0.99f, static_cast<float>(elapsed_ms) / static_cast<float>(bench_estimate_ms)) : 0.1f;
                    ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgba(0x09090DFFU));
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Rgba(kColCrimsonHot));
                    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * s);
                    ImGui::ProgressBar(bench_progress.total > 0 ? static_cast<float>(bench_progress.done) / static_cast<float>(bench_progress.total) : bf,
                                       ImVec2(220.0f * s, 10.0f * s), "");
                    ImGui::PopStyleVar();
                    ImGui::PopStyleColor(2);
                    ImGui::SameLine(0.0f, 12.0f * s);
                    std::string bstat;
                    if (bench_progress.total > 0) {
                        bstat = "[" + std::to_string(bench_progress.done) + "/" + std::to_string(bench_progress.total) + "] " +
                                bench_progress.label + (bench_progress.round > 0 ? " r" + std::to_string(bench_progress.round) : "");
                    } else {
                        bstat = std::string(Tr("Starting...")) + " " + std::to_string(elapsed_ms / 1000ULL) + "s";
                    }
                    ImGui::TextColored(Rgba(kColInfo), "%s", bstat.c_str());
                } else if (!progress_label.empty() && progress_label.rfind("Benchmark", 0) == 0) {
                    ImGui::TextColored(Rgba(progress_label == "Benchmark complete" ? kColOk : (progress_label == "Benchmark failed" ? kColFail : kColTextMuted)),
                                       "%s", progress_label.c_str());
                }
                if (!bench_error.empty()) {
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 228.0f * s));
                    ImGui::TextColored(Rgba(kColFail), "%s", bench_error.c_str());
                } else if (cfg.runner_path.empty() || cfg.package_dir.empty()) {
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 228.0f * s));
                    ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Set the runner path and game folder before benchmarking."));
                }
                ImGui::PopFont();
                ImGui::EndChild();
                ImGui::PopStyleColor();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));

                // --- Results card ---------------------------------------------------
                if (bench_report.parsed && !bench_report.runs.empty()) {
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                    ImGui::BeginChild("bench_results_card", ImVec2(bw, 470.0f * s), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Results"));
                    ImGui::PopFont();
                    ImGui::PushFont(fonts.small);
                    ImGui::SameLine(bw - 600.0f * s);
                    if (DrawGhostPillButton("bench_exp_json", Tr("Export JSON"), ImVec2(132.0f * s, 32.0f * s), false, s, fonts.small)) {
                        static const SDL_DialogFileFilter jf[] = {{"JSON", "json"}, {"All files", "*"}};
                        SDL_ShowSaveFileDialog(OnFolderDialogResult, &bench_export_json_dialog, window, jf, 2,
                                               (std::filesystem::path(bench_out_dir) / "benchmark.json").string().c_str());
                    }
                    ImGui::SameLine(0.0f, 8.0f * s);
                    if (DrawGhostPillButton("bench_exp_csv", Tr("Export CSV"), ImVec2(128.0f * s, 32.0f * s), false, s, fonts.small)) {
                        static const SDL_DialogFileFilter cf[] = {{"CSV", "csv"}, {"All files", "*"}};
                        SDL_ShowSaveFileDialog(OnFolderDialogResult, &bench_export_csv_dialog, window, cf, 2,
                                               (std::filesystem::path(bench_out_dir) / "benchmark.csv").string().c_str());
                    }
                    ImGui::SameLine(0.0f, 8.0f * s);
                    if (DrawGhostPillButton("bench_open_out", Tr("Open Folder"), ImVec2(126.0f * s, 32.0f * s), false, s, fonts.small)) {
                        if (!bench_saved_dir.empty()) OpenDirectoryInExplorer(bench_saved_dir);
                        else if (!bench_out_dir.empty()) OpenDirectoryInExplorer(bench_out_dir);
                    }

                    ImGui::SetCursorPos(ImVec2(20.0f * s, 50.0f * s));
                    std::string prov = bench_report.runtime_version + " (" + bench_report.runtime_commit + ")  |  " +
                                       bench_report.gpu + " / " + bench_report.driver + "  |  " +
                                       (bench_report.resolution.empty() ? std::string(Tr("resolution default")) : bench_report.resolution) + "  |  " +
                                       Tr("upscaler") + ": " + bench_report.upscaler + "  |  " + Tr("frame gen") + ": " +
                                       bench_report.frame_generation + "  |  " + Tr("stress") + ": " + bench_report.stress +
                                       (bench_report.keep_frame_limit ? "  |  frame limit kept" : "  |  frame limit off");
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", prov.c_str());

                    ImGui::SetCursorPos(ImVec2(20.0f * s, 82.0f * s));
                    const float tbl_w = bw - 40.0f * s;
                    if (ImGui::BeginTable("bench_tbl", 13,
                                          ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp,
                                          ImVec2(tbl_w, 200.0f * s))) {
                        const char* cols[] = {"#", "Run", "Score", "Avg FPS", "1% low", "Eff FPS", "Jitter ms", "P95 ms", "Hitches",
                                              "Max ms", "CPU/GPU ms", "VRAM MB", "Status"};
                        for (const char* c : cols) ImGui::TableSetupColumn(c);
                        ImGui::TableHeadersRow();
                        for (std::size_t i = 0; i < bench_report.runs.size(); ++i) {
                            const auto& r = bench_report.runs[i];
                            ImGui::TableNextRow();
                            ImGui::TableNextColumn();
                            const bool selected = static_cast<int>(i) == bench_selected_run;
                            if (ImGui::Selectable(std::to_string(r.rank).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns)) {
                                bench_selected_run = static_cast<int>(i);
                                bench_frame_ms = lilith::ParseBenchFrameIntervalsMs(
                                    std::filesystem::path(bench_out_dir) / (r.FileStem() + ".bench"));
                            }
                            ImGui::TableNextColumn();
                            const bool best_pacing = !bench_report.best_pacing_run.empty() && r.label == bench_report.best_pacing_run;
                            ImGui::TextColored(Rgba(best_pacing ? kColOk : (r.valid ? kColWhite : kColTextMuted)), "%s%s",
                                               r.label.c_str(), best_pacing ? " *" : "");
                            ImGui::TableNextColumn();
                            ImGui::TextColored(Rgba(r.valid ? kColWhite : kColTextMuted), "%.1f", r.score);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.1f", r.effective_fps > 0.0 ? r.effective_fps : r.avg_fps);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.1f", r.effective_low_1pct_fps > 0.0 ? r.effective_low_1pct_fps : r.low_1pct_fps);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.1f", r.avg_fps);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.2f", r.jitter_ms);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.2f", r.p95_delta_ms);
                            ImGui::TableNextColumn();
                            ImGui::Text("%lld", static_cast<long long>(r.hitch_count));
                            ImGui::TableNextColumn();
                            ImGui::Text("%.1f", r.max_frame_ms);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.1f / %.1f", r.cpu_ms_avg, r.gpu_ms_avg);
                            ImGui::TableNextColumn();
                            ImGui::Text("%.0f", r.peak_vram_mb);
                            ImGui::TableNextColumn();
                            if (r.valid) {
                                ImGui::TextColored(Rgba(kColOk), "%s", Tr("valid"));
                            } else {
                                std::string reasons;
                                for (std::size_t k = 0; k < r.invalid_reasons.size(); ++k) {
                                    if (k > 0) reasons += ", ";
                                    reasons += r.invalid_reasons[k];
                                }
                                ImGui::TextColored(Rgba(kColFail), "%s: %s", Tr("invalid"), reasons.c_str());
                            }
                        }
                        ImGui::EndTable();
                    }

                    // Frame-time graph for the selected run.
                    const auto& sel_run = bench_report.runs[static_cast<std::size_t>(std::clamp(bench_selected_run, 0, static_cast<int>(bench_report.runs.size()) - 1))];
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 300.0f * s));
                    ImGui::TextColored(Rgba(kColTextSub), "%s: %s  (%d %s, %s)", Tr("Frame times"), sel_run.label.c_str(),
                                       static_cast<int>(sel_run.frames), Tr("frames"),
                                       sel_run.has_visual_quality ? (std::string("VQ ") + bench_fmt1(sel_run.visual_quality)).c_str() : Tr("VQ n/a"));
                    const ImVec2 g0 = ImGui::GetCursorScreenPos();
                    const float gw = tbl_w;
                    const float gh = 132.0f * s;
                    ImDrawList* gdl = ImGui::GetWindowDrawList();
                    gdl->AddRectFilled(g0, ImVec2(g0.x + gw, g0.y + gh), Col(0x09090DFFU, 0.94f), 8.0f * s);
                    if (bench_frame_ms.empty()) {
                        ImGui::SetCursorScreenPos(ImVec2(g0.x + 14.0f * s, g0.y + gh * 0.5f - 8.0f * s));
                        ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No frame-time record for this run."));
                    } else {
                        std::size_t max_pts = static_cast<std::size_t>(gw / (2.0f * s));
                        if (max_pts < 60) max_pts = 60;
                        std::vector<double> pts;
                        pts.reserve(max_pts);
                        const std::size_t n = bench_frame_ms.size();
                        if (n <= max_pts) {
                            pts = bench_frame_ms;
                        } else {
                            const double bucket = static_cast<double>(n) / static_cast<double>(max_pts);
                            for (std::size_t b = 0; b < max_pts; ++b) {
                                const std::size_t a = static_cast<std::size_t>(b * bucket);
                                std::size_t e = static_cast<std::size_t>((b + 1) * bucket);
                                if (e <= a) e = a + 1;
                                if (e > n) e = n;
                                double peak = 0.0;
                                for (std::size_t k = a; k < e; ++k) peak = (std::max)(peak, bench_frame_ms[k]);
                                pts.push_back(peak);
                            }
                        }
                        double max_ms = 1.0;
                        std::vector<double> sorted_ms = bench_frame_ms;
                        std::sort(sorted_ms.begin(), sorted_ms.end());
                        if (!sorted_ms.empty()) {
                            max_ms = sorted_ms[std::min(sorted_ms.size() - 1, sorted_ms.size() * 995 / 1000)];
                        }
                        if (max_ms < 16.7) max_ms = 16.7;
                        max_ms *= 1.15;
                        auto line_y = [&](double ms) {
                            return g0.y + gh - 8.0f * s - static_cast<float>(ms / max_ms) * (gh - 16.0f * s);
                        };
                        if (max_ms > 16.7) gdl->AddLine(ImVec2(g0.x, line_y(16.7)), ImVec2(g0.x + gw, line_y(16.7)), Col(kColOk, 0.35f), 1.0f);
                        if (max_ms > 33.3) gdl->AddLine(ImVec2(g0.x, line_y(33.3)), ImVec2(g0.x + gw, line_y(33.3)), Col(kColWarn, 0.35f), 1.0f);
                        const float step = gw / static_cast<float>(pts.size());
                        for (std::size_t k = 0; k < pts.size(); ++k) {
                            const float x = g0.x + static_cast<float>(k) * step;
                            const float y = line_y((std::min)(pts[k], max_ms));
                            gdl->AddRectFilled(ImVec2(x, y), ImVec2(x + (std::max)(step, 1.5f * s), g0.y + gh - 4.0f * s), Col(kColCrimsonHot, 0.55f));
                        }
                        gdl->AddText(ImVec2(g0.x + 10.0f * s, g0.y + 6.0f * s), Col(kColTextMuted), ("16.7 ms green / 33.3 ms amber, y max " + bench_fmt1(max_ms) + " ms (p99.5)").c_str());
                    }
                    ImGui::SetCursorScreenPos(ImVec2(g0.x, g0.y + gh + 10.0f * s));

                    // Side-by-side compare of two runs.
                    if (bench_report.runs.size() >= 2) {
                        auto run_name = [&](int idx) -> std::string {
                            const auto& rr = bench_report.runs[static_cast<std::size_t>(std::clamp(idx, 0, static_cast<int>(bench_report.runs.size()) - 1))];
                            return rr.label + " r" + std::to_string(rr.round);
                        };
                        ImGui::TextColored(Rgba(kColTextSub), "%s", Tr("Compare"));
                        ImGui::SameLine(0.0f, 10.0f * s);
                        ImGui::SetNextItemWidth(220.0f * s);
                        if (ImGui::BeginCombo("##bench_cmp_a", run_name(bench_compare_a).c_str())) {
                            for (int i = 0; i < static_cast<int>(bench_report.runs.size()); ++i) {
                                if (ImGui::Selectable(run_name(i).c_str(), bench_compare_a == i)) bench_compare_a = i;
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::SameLine(0.0f, 8.0f * s);
                        ImGui::SetNextItemWidth(220.0f * s);
                        if (ImGui::BeginCombo("##bench_cmp_b", run_name(bench_compare_b).c_str())) {
                            for (int i = 0; i < static_cast<int>(bench_report.runs.size()); ++i) {
                                if (ImGui::Selectable(run_name(i).c_str(), bench_compare_b == i)) bench_compare_b = i;
                            }
                            ImGui::EndCombo();
                        }
                        const auto& ca = bench_report.runs[static_cast<std::size_t>(std::clamp(bench_compare_a, 0, static_cast<int>(bench_report.runs.size()) - 1))];
                        const auto& cb = bench_report.runs[static_cast<std::size_t>(std::clamp(bench_compare_b, 0, static_cast<int>(bench_report.runs.size()) - 1))];
                        ImGui::SameLine(0.0f, 16.0f * s);
                        ImGui::TextColored(Rgba(kColTextMuted), "Score %.1f vs %.1f | Avg %.1f vs %.1f | 1%% low %.1f vs %.1f | Jitter %.2f vs %.2f | P95 %.2f vs %.2f",
                                           ca.score, cb.score, ca.avg_fps, cb.avg_fps, ca.low_1pct_fps, cb.low_1pct_fps,
                                           ca.jitter_ms, cb.jitter_ms, ca.p95_delta_ms, cb.p95_delta_ms);
                    }
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                }

                // --- History card ---------------------------------------------------
                if (!bench_history_loaded) {
                    bench_history = lilith::ListBenchmarkHistory(cfg.data_root);
                    bench_history_loaded = true;
                }
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                ImGui::BeginChild("bench_history_card", ImVec2(bw, bench_history.empty() ? 104.0f * s : 224.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("History"));
                ImGui::PopFont();
                ImGui::PushFont(fonts.small);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 48.0f * s));
                if (bench_history.empty()) {
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No saved benchmark runs yet."));
                } else {
                    for (std::size_t i = 0; i < bench_history.size() && i < 7; ++i) {
                        const auto& he = bench_history[i];
                        ImGui::TextColored(Rgba(kColTextSub), "%s   %s   %s: %.1f   %s: %.1f   (%d/%d %s)", he.folder.c_str(), he.gpu.c_str(),
                                           Tr("best"), he.best_score, Tr("top FPS"), he.best_fps, he.valid_runs, he.runs, Tr("valid"));
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetTooltip("%s", he.best_label.c_str());
                        }
                        if (i + 1 < bench_history.size() && i + 1 < 7) {
                            const float hy = ImGui::GetCursorPosY();
                            ImGui::SetCursorPos(ImVec2(20.0f * s, hy));
                            DrawHairlineDivider(bw - 40.0f * s, s);
                        }
                    }
                }
                ImGui::PopFont();
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            } else {
                // Shaders tab (TopTab::kTools): preparation progress, cache breakdown,
                // decoded-texture cache check, and an inline live log tail.
                const std::filesystem::path sh_cache_dir = is_compat
                    ? (cfg.cache_root.empty() ? (profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility"))
                    : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
                const std::filesystem::path sh_dstorage_dir = sh_cache_dir / "dstorage";
                const std::filesystem::path sh_logs_dir = std::filesystem::path(cfg.data_root) / "logs";

                const Uint64 sh_now_ms = SDL_GetTicks();
                if (last_shader_breakdown_ms == 0 || sh_now_ms - last_shader_breakdown_ms > 4000ULL ||
                    shader_breakdown_dirty || last_shader_scan_ms == 0) {
                    last_shader_breakdown_ms = sh_now_ms;
                    shader_breakdown_dirty = false;
                    last_shader_scan_ms = sh_now_ms;
                    shader_breakdown = lilith::ScanShaderCacheBreakdown(
                        sh_cache_dir, std::filesystem::path(cfg.package_dir),
                        cfg.compat_shader_replace.empty() ? std::filesystem::path()
                                                          : std::filesystem::path(cfg.compat_shader_replace));
                    dstorage_check = lilith::CheckDecodedTextureCache(sh_dstorage_dir);
                    cached_shader_count = shader_breakdown.translated_shaders.files + shader_breakdown.prepared_pipelines.files;
                    cached_shader_bytes = shader_breakdown.translated_shaders.bytes + shader_breakdown.prepared_pipelines.bytes;
                }

                const bool sh_warmup_active = is_running && !active_run_is_play;
                const bool sh_warmup_paused = child_runner.IsPaused();
                const lilith::PrepareProgress pp = child_runner.PrepareProgressCopy();
                const bool sh_run_failed = progress_label.rfind("Warm-up exited", 0) == 0 || progress_label == "Warm-up failed to start";

                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
                ImGui::BeginChild("shaders_scroll", ImVec2(cw, ch), ImGuiChildFlags_None);
                const float sh_w = (std::max)(680.0f * s, ImGui::GetContentRegionAvail().x - 14.0f * s);

                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Shaders"));
                ImGui::PopFont();
                ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                   Tr("Two-step shader preparation, on-disk cache breakdown, and decoded-texture cache check."));
                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));

                // --- Preparation progress card -------------------------------------
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                ImGui::BeginChild("sh_prep_card", ImVec2(sh_w, 242.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Shader preparation"));
                ImGui::PopFont();

                const char* sh_stage_text = Tr("Idle");
                std::uint32_t sh_stage_col = kColTextMuted;
                if (pp.stalled) {
                    sh_stage_text = Tr("Stalled");
                    sh_stage_col = kColWarn;
                } else if (sh_run_failed && !sh_warmup_active) {
                    sh_stage_text = Tr("Failed");
                    sh_stage_col = kColFail;
                } else if (sh_warmup_active) {
                    if (sh_warmup_paused) {
                        sh_stage_text = Tr("Paused");
                        sh_stage_col = kColWarn;
                    } else if (pp.saw_summary) {
                        sh_stage_text = Tr("Finishing");
                        sh_stage_col = kColOk;
                    } else if (pp.saw_progress) {
                        sh_stage_text = Tr("Translating");
                        sh_stage_col = kColInfo;
                    } else if (pp.saw_scanning) {
                        sh_stage_text = Tr("Scanning package");
                        sh_stage_col = kColInfo;
                    } else {
                        sh_stage_text = Tr("Starting");
                        sh_stage_col = kColTextSub;
                    }
                } else if (pp.saw_summary && progress_label == "Shaders prepared") {
                    sh_stage_text = Tr("Prepared");
                    sh_stage_col = kColOk;
                } else if (pp.saw_summary) {
                    sh_stage_text = Tr("Last run finished");
                    sh_stage_col = kColTextSub;
                }
                ImGui::SameLine(sh_w - 210.0f * s);
                DrawChip(ImGui::GetWindowDrawList(), ImVec2(ImGui::GetCursorScreenPos().x + 130.0f * s - ImGui::CalcTextSize(sh_stage_text).x,
                                                           ImGui::GetCursorScreenPos().y + 4.0f * s),
                         sh_stage_text, sh_stage_col, fonts.small, s);

                ImGui::PushFont(fonts.small);
                // Step 1: DXIL translation
                const bool sh_step1_started = pp.saw_progress || pp.saw_summary;
                const bool sh_step1_done = pp.saw_summary;
                ImGui::SetCursorPos(ImVec2(20.0f * s, 54.0f * s));
                ImGui::TextColored(Rgba(sh_step1_done ? kColOk : (sh_step1_started ? kColInfo : kColTextMuted)), "%s",
                                   Tr("1. DXIL translation"));
                std::string sh_s1;
                if (pp.total > 0) {
                    sh_s1 = std::to_string(pp.done) + " / " + std::to_string(pp.total) + " " + Tr("shaders");
                } else if (sh_warmup_active && pp.saw_scanning) {
                    sh_s1 = Tr("Scanning package for shaders...");
                } else if (sh_warmup_active) {
                    sh_s1 = Tr("Waiting for runtime output...");
                } else {
                    sh_s1 = Tr("Not started");
                }
                ImGui::SetCursorPos(ImVec2(sh_w - 300.0f * s, 54.0f * s));
                ImGui::TextColored(Rgba(sh_warmup_paused ? kColTextMuted : kColTextSub), "%s", sh_s1.c_str());
                ImGui::SetCursorPos(ImVec2(20.0f * s, 76.0f * s));
                ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgba(0x09090DFFU));
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Rgba(sh_warmup_paused ? kColTextMuted : kColCrimsonHot));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * s);
                ImGui::ProgressBar(static_cast<float>(pp.Fraction()), ImVec2(sh_w - 40.0f * s, 10.0f * s), "");
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(2);

                // Step 2: Pipeline compilation
                const bool sh_step2_done = pp.saw_summary;
                const bool sh_step2_active = sh_warmup_active && !pp.saw_summary;
                ImGui::SetCursorPos(ImVec2(20.0f * s, 106.0f * s));
                ImGui::TextColored(Rgba(sh_step2_done ? kColOk : (sh_step2_active ? kColInfo : kColTextMuted)), "%s",
                                   Tr("2. Pipeline compilation"));
                std::string sh_s2;
                if (pp.saw_summary) {
                    sh_s2 = std::to_string(pp.pipelines) + " " + Tr("pipelines") + ", " +
                            std::to_string(pp.cached) + " " + Tr("cached") + ", " +
                            std::to_string(pp.translated) + " " + Tr("new");
                } else if (sh_warmup_active) {
                    sh_s2 = Tr("Runs alongside translation");
                } else {
                    sh_s2 = Tr("Not started");
                }
                ImGui::SetCursorPos(ImVec2(sh_w - 300.0f * s, 106.0f * s));
                ImGui::TextColored(Rgba(kColTextSub), "%s", sh_s2.c_str());
                ImGui::SetCursorPos(ImVec2(20.0f * s, 128.0f * s));
                float sh_pipe_frac = 0.0f;
                if (pp.saw_summary) {
                    sh_pipe_frac = 1.0f;
                } else if (sh_step2_active && !sh_warmup_paused) {
                    sh_pipe_frac = 0.15f + 0.25f * (0.5f + 0.5f * std::sin(static_cast<float>(sh_now_ms) * 0.0035f));
                }
                ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgba(0x09090DFFU));
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Rgba(sh_warmup_paused ? kColTextMuted : kColInfo));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * s);
                ImGui::ProgressBar(sh_pipe_frac, ImVec2(sh_w - 40.0f * s, 10.0f * s), "");
                ImGui::PopStyleVar();
                ImGui::PopStyleColor(2);

                if (!pp.cache_dir.empty() || pp.wall_ms > 0) {
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 152.0f * s));
                    std::string sh_timing;
                    if (pp.wall_ms > 0) {
                        sh_timing = std::string(Tr("Last run")) + ": " +
                                    std::to_string(pp.wall_ms / 1000) + "s " + Tr("wall") + ", " +
                                    std::to_string(pp.shader_worker_ms / 1000) + "s " + Tr("translation") + ", " +
                                    std::to_string(pp.pipeline_worker_ms / 1000) + "s " + Tr("pipelines");
                    }
                    if (!pp.cache_dir.empty() && sh_timing.empty()) sh_timing = pp.cache_dir;
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", sh_timing.c_str());
                }
                if (pp.saw_check) {
                    ImGui::SetCursorPos(ImVec2(20.0f * s, 170.0f * s));
                    const char* sh_state_lbl = lilith::DeriveShaderPrepState(pp) == lilith::ShaderPrepState::kReady
                                                   ? Tr("ready")
                                                   : Tr("waiting");
                    ImGui::TextColored(Rgba(kColTextSub), "%s: %s   %s %llu   %s %llu   %s %llu", Tr("Shaders"), sh_state_lbl,
                                       Tr("ready"), static_cast<unsigned long long>(pp.ready_count),
                                       Tr("waiting"), static_cast<unsigned long long>(pp.waiting_count),
                                       Tr("ahead"), static_cast<unsigned long long>(pp.ahead_count));
                }

                // Buttons row.
                ImGui::SetCursorPos(ImVec2(20.0f * s, 190.0f * s));
                if (!sh_warmup_active) {
                    ImGui::BeginDisabled(is_running);
                    if (DrawGhostPillButton("sh_prep_run", Tr("Prepare Shaders"), ImVec2(200.0f * s, 38.0f * s), true, s, fonts.small)) {
                        StartWarmup(cfg, child_runner, log_buffer, active_run_is_play,
                                    progress_fraction, progress_label, inline_error_banner, active_tab, sys_sub);
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine(0.0f, 10.0f * s);
                    if (DrawGhostPillButton("sh_prep_prep_play", Tr("Prepare & Play"), ImVec2(176.0f * s, 38.0f * s), false, s, fonts.small)) {
                        if (!is_running) {
                            play_after_warmup = true;
                            StartWarmup(cfg, child_runner, log_buffer, active_run_is_play,
                                        progress_fraction, progress_label, inline_error_banner, active_tab, sys_sub);
                        }
                    }
                } else {
                    if (DrawGhostPillButton("sh_prep_pause", sh_warmup_paused ? Tr("Resume") : Tr("Pause"),
                                            ImVec2(140.0f * s, 38.0f * s), sh_warmup_paused, s, fonts.small)) {
                        if (sh_warmup_paused) {
                            child_runner.Resume();
                            show_toast(Tr("Preparation resumed"), kColInfo);
                        } else if (!child_runner.Pause()) {
                            show_toast(Tr("Pause is not supported by this runtime"), kColWarn);
                        } else {
                            show_toast(Tr("Preparation paused"), kColWarn);
                        }
                    }
                    ImGui::SameLine(0.0f, 10.0f * s);
                    if (DrawGhostPillButton("sh_prep_stop", Tr("Stop"), ImVec2(120.0f * s, 38.0f * s), false, s, fonts.small)) {
                        play_after_warmup = false;
                        child_runner.RequestStop(2000);
                    }
                }
                ImGui::PopFont();
                ImGui::EndChild();
                ImGui::PopStyleColor();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));

                // --- Cache breakdown card -------------------------------------------
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                ImGui::BeginChild("sh_cache_card", ImVec2(sh_w, 258.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Shader cache breakdown"));
                ImGui::PopFont();
                ImGui::PushFont(fonts.small);

                auto sh_usage_text = [&](const lilith::DirUsage& u) -> std::string {
                    return std::to_string(u.files) + " " + Tr("files") + " (" + FormatBytesShort(u.bytes) + ")";
                };
                auto sh_cache_row = [&](const char* label, const std::string& value, std::uint32_t col) {
                    const float ry = ImGui::GetCursorPosY();
                    ImGui::SetCursorPos(ImVec2(20.0f * s, ry));
                    ImGui::TextColored(Rgba(kColTextSub), "%s", label);
                    ImGui::SameLine(sh_w - 340.0f * s);
                    ImGui::TextColored(Rgba(col), "%s", value.c_str());
                };

                ImGui::SetCursorPos(ImVec2(20.0f * s, 52.0f * s));
                sh_cache_row(Tr("Prepared pipelines"), sh_usage_text(shader_breakdown.prepared_pipelines),
                             shader_breakdown.prepared_pipelines.files > 0 ? kColOk : kColTextMuted);
                sh_cache_row(Tr("Translated shaders"), sh_usage_text(shader_breakdown.translated_shaders),
                             shader_breakdown.translated_shaders.files > 0 ? kColOk : kColTextMuted);
                sh_cache_row(Tr("Package base"),
                             shader_breakdown.package_present ? (sh_usage_text(shader_breakdown.package_base) + " " + Tr("(scanned up to 4000 files)"))
                                                              : std::string(Tr("Package folder not found")),
                             shader_breakdown.package_present ? kColTextSub : kColWarn);
                sh_cache_row(Tr("Shader replacements"),
                             shader_breakdown.shader_replace_configured
                                 ? sh_usage_text(shader_breakdown.shader_replace)
                                 : (cfg.compat_shader_replace.empty() ? std::string(Tr("Not configured")) : std::string(Tr("Folder not found"))),
                             shader_breakdown.shader_replace_configured ? kColInfo
                                                                        : (cfg.compat_shader_replace.empty() ? kColTextMuted : kColWarn));

                std::string ds_text;
                std::uint32_t ds_col = kColTextMuted;
                switch (dstorage_check.state) {
                    case lilith::DstorageState::kNone:
                        ds_text = std::string(Tr("Decoded-texture cache")) + ": " + Tr("none yet");
                        ds_col = kColTextMuted;
                        break;
                    case lilith::DstorageState::kCompatible:
                        ds_text = std::string(Tr("Decoded-texture cache")) + ": " + Tr("compatible") + ", " +
                                  sh_usage_text(shader_breakdown.dstorage);
                        ds_col = kColOk;
                        break;
                    case lilith::DstorageState::kMixed:
                        ds_text = std::string(Tr("Decoded-texture cache")) + ": " + Tr("partly incompatible") + " (" +
                                  std::to_string(dstorage_check.incompatible) + " " + Tr("of") + " " +
                                  std::to_string(dstorage_check.files) + ")";
                        ds_col = kColWarn;
                        break;
                    case lilith::DstorageState::kIncompatible:
                        ds_text = std::string(Tr("Decoded-texture cache")) + ": " + Tr("incompatible") + " (" +
                                  std::to_string(dstorage_check.incompatible) + " " + Tr("files") + ", " +
                                  FormatBytesShort(dstorage_check.bytes) + ")";
                        ds_col = kColFail;
                        break;
                }
                sh_cache_row(Tr("Decoded textures"), ds_text, ds_col);

                ImGui::SetCursorPos(ImVec2(20.0f * s, 204.0f * s));
                if (DrawGhostPillButton("sh_ds_open", Tr("Open DirectStorage Folder"), ImVec2(252.0f * s, 38.0f * s), false, s, fonts.small)) {
                    // Re-check right before opening so stale incompatible caches are caught.
                    dstorage_check = lilith::CheckDecodedTextureCache(sh_dstorage_dir);
                    if (dstorage_check.incompatible > 0) {
                        ds_warn_popup = true;
                    } else {
                        std::error_code oec;
                        std::filesystem::create_directories(sh_dstorage_dir, oec);
                        OpenDirectoryInExplorer(sh_dstorage_dir);
                    }
                }
                if (dstorage_check.incompatible > 0) {
                    ImGui::SameLine(0.0f, 10.0f * s);
                    if (DrawGhostPillButton("sh_ds_clear", Tr("Clear Incompatible Cache"), ImVec2(236.0f * s, 38.0f * s), false, s, fonts.small)) {
                        std::uint64_t ds_freed = 0;
                        std::string ds_err;
                        if (lilith::ClearIncompatibleDstorage(sh_dstorage_dir, ds_freed, ds_err)) {
                            show_toast(std::string(Tr("Incompatible cache cleared")) + " (" + FormatBytesShort(ds_freed) + ")", kColOk);
                            log_buffer.Push(lilith::LogSignal::kPass, "cache", "Cleared incompatible decoded-texture cache: " + FormatBytesShort(ds_freed));
                        } else {
                            show_toast(Tr("Clear failed"), kColFail);
                            log_buffer.Push(lilith::LogSignal::kFail, "cache", ds_err);
                        }
                        shader_breakdown_dirty = true;
                    }
                }
                ImGui::SameLine(0.0f, 10.0f * s);
                if (DrawGhostPillButton("sh_cache_clear", Tr("Clear Shader Cache"), ImVec2(190.0f * s, 38.0f * s), false, s, fonts.small)) {
                    show_clear_cache_confirm = true;
                }
                ImGui::PopFont();
                ImGui::EndChild();
                ImGui::PopStyleColor();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));

                // --- Inline live log tail -------------------------------------------
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU, 0.94f));
                ImGui::BeginChild("sh_log_card", ImVec2(sh_w, 206.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 12.0f * s));
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Live log"));
                ImGui::PopFont();
                ImGui::SameLine(sh_w - 168.0f * s);
                if (DrawGhostPillButton("sh_open_logs", Tr("Open Logs"), ImVec2(148.0f * s, 34.0f * s), false, s, fonts.small)) {
                    OpenDirectoryInExplorer(sh_logs_dir);
                }
                const auto sh_entries = log_buffer.Snapshot();
                const std::size_t sh_tail_count = 8;
                const std::size_t sh_first = sh_entries.size() > sh_tail_count ? sh_entries.size() - sh_tail_count : 0;
                ImGui::SetCursorPos(ImVec2(20.0f * s, 52.0f * s));
                ImGui::PushFont(fonts.mono);
                if (sh_entries.empty()) {
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No log lines yet."));
                } else {
                    for (std::size_t i = sh_first; i < sh_entries.size(); ++i) {
                        std::string tail = sh_entries[i].text;
                        if (tail.size() > 170) tail = tail.substr(0, 167) + "...";
                        ImGui::TextColored(SignalVec4(sh_entries[i].signal), "[%-6s] %s",
                                           lilith::LogSignalTag(sh_entries[i].signal), tail.c_str());
                    }
                }
                ImGui::PopFont();
                ImGui::EndChild();
                ImGui::PopStyleColor();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));

                // --- Folders / import / resolved command ----------------------------
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                ImGui::BeginChild("t_import", ImVec2(sh_w, 132.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Import Profiles & Configuration"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
                ImGui::PushFont(fonts.small);
                if (!import_status_text.empty()) {
                    ImGui::TextColored(Rgba(import_status_col), "%s", import_status_text.c_str());
                } else {
                    ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                       Tr("Import settings.ini, menu_style.ini, JSON configs, named profiles, and save files from another launcher folder (read-only copy)."));
                }
                ImGui::PopFont();
                ImGui::SetCursorPos(ImVec2(20.0f * s, 74.0f * s));
                if (DrawGhostPillButton("t_imp_btn", Tr("Choose Source Folder..."), ImVec2(236.0f * s, 38.0f * s), false, s, fonts.small)) {
                    SDL_ShowOpenFolderDialog(OnFolderDialogResult, &import_dialog, window, nullptr, false);
                }
                ImGui::SameLine(0.0f, 12.0f * s);
                if (DrawGhostPillButton("t_prof", Tr("Open Profile Folder"), ImVec2(206.0f * s, 38.0f * s), false, s, fonts.small)) {
                    OpenDirectoryInExplorer(profile_dir);
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));

                const lilith::StageCommand prev = lilith::BuildStageCommand(lilith::LaunchStage::kPlay, cfg, {}, false, sh_logs_dir);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU, 0.94f));
                ImGui::BeginChild("t_cmd", ImVec2(sh_w, 148.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(20.0f * s, 14.0f * s));
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("RESOLVED PLAY COMMAND"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 2.0f * s));
                ImGui::PushFont(fonts.mono);
                ImGui::PushTextWrapPos(sh_w - 24.0f * s);
                ImGui::TextColored(Rgba(kColWhite), "%s", prev.command_line.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopFont();
                ImGui::SetCursorPos(ImVec2(20.0f * s, 92.0f * s));
                if (DrawGhostPillButton("t_copy", Tr("Copy Command"), ImVec2(178.0f * s, 38.0f * s), false, s, fonts.small)) {
                    SDL_SetClipboardText(prev.command_line.c_str());
                    show_toast(Tr("Command copied"), kColInfo);
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            }

            if (ds_warn_popup) {
                ImGui::OpenPopup("dstorage_warn");
                ds_warn_popup = false;
            }
            if (ImGui::BeginPopupModal("dstorage_warn", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::PushFont(fonts.body);
                ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Decoded-texture cache is incompatible"));
                ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                   Tr("The runtime clears incompatible decoded-texture caches when it opens this folder."));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                ImGui::PushFont(fonts.small);
                for (std::size_t i = 0; i < dstorage_check.problems.size() && i < 5; ++i) {
                    ImGui::TextColored(Rgba(kColFail), "- %s", dstorage_check.problems[i].c_str());
                }
                if (dstorage_check.problems.size() > 5) {
                    ImGui::TextColored(Rgba(kColTextMuted), "... +%d", static_cast<int>(dstorage_check.problems.size() - 5));
                }
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                const std::filesystem::path ds_warn_dir = is_compat
                    ? ((cfg.cache_root.empty() ? (profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility")) / "dstorage")
                    : (std::filesystem::path(cfg.cache_root) / "pipeline-book" / "dstorage");
                if (ImGui::Button(Tr("Clear Incompatible Cache"), ImVec2(210.0f * s, 36.0f * s))) {
                    std::uint64_t ds_freed2 = 0;
                    std::string ds_err2;
                    if (lilith::ClearIncompatibleDstorage(ds_warn_dir, ds_freed2, ds_err2)) {
                        show_toast(std::string(Tr("Incompatible cache cleared")) + " (" + FormatBytesShort(ds_freed2) + ")", kColOk);
                        log_buffer.Push(lilith::LogSignal::kPass, "cache", "Cleared incompatible decoded-texture cache: " + FormatBytesShort(ds_freed2));
                        shader_breakdown_dirty = true;
                        OpenDirectoryInExplorer(ds_warn_dir);
                    } else {
                        show_toast(Tr("Clear failed"), kColFail);
                        log_buffer.Push(lilith::LogSignal::kFail, "cache", ds_err2);
                    }
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(Tr("Cancel"), ImVec2(100.0f * s, 36.0f * s))) {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            // Shared clear-cache confirm modal (triggered from System > Health or Tools).
            if (show_clear_cache_confirm) {
                ImGui::OpenPopup("clear_cache_confirm");
                show_clear_cache_confirm = false;
            }
            if (ImGui::BeginPopupModal("clear_cache_confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                const std::filesystem::path sc_dir_clr = is_compat
                    ? (cfg.cache_root.empty() ? (profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility"))
                    : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
                ImGui::PushFont(fonts.body);
                ImGui::Text("%s?", Tr("Clear Shader Cache"));
                ImGui::TextColored(Rgba(kColTextMuted), "%s", sc_dir_clr.string().c_str());
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                if (ImGui::Button(Tr("Clear"), ImVec2(120.0f * s, 34.0f * s))) {
                    std::uint64_t freed = 0;
                    std::string cerr;
                    if (lilith::ClearDirectoryContents(sc_dir_clr, freed, cerr)) {
                        cached_shader_count = 0;
                        cached_shader_bytes = 0;
                        last_shader_scan_ms = 0;
                        show_toast(std::string(Tr("Cache cleared")) + " (" + FormatBytesShort(freed) + ")", kColOk);
                        log_buffer.Push(lilith::LogSignal::kPass, "cache", "Cleared shader cache: " + FormatBytesShort(freed));
                    } else {
                        show_toast(Tr("Clear failed"), kColFail);
                        log_buffer.Push(lilith::LogSignal::kFail, "cache", cerr);
                    }
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(Tr("Cancel"), ImVec2(100.0f * s, 34.0f * s))) {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            // Docked bottom Play bar across all secondary pages (matches Image #3).
            const float bar_y = w1.y - bottom_bar_h;
            bg->AddRectFilled(ImVec2(w0.x, bar_y), w1, Col(0x08080CFFU, 0.96f));
            bg->AddLine(ImVec2(w0.x, bar_y), ImVec2(w1.x, bar_y), Col(kColWhite, 0.10f), 1.0f);
            ImGui::PushFont(fonts.small);
            const std::string dv = "v" + std::string(lilith::kVersionString);
            bg->AddText(ImVec2(w0.x + edge_x, bar_y + 20.0f * s), Col(kColWhite), dv.c_str());
            ImGui::SetCursorScreenPos(ImVec2(w0.x + edge_x - 4.0f * s, bar_y + 42.0f * s));
            ImGui::PushStyleColor(ImGuiCol_Text, Rgba(kColTextMuted));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.06f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.12f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * s, 2.0f * s));
            if (ImGui::Button(update_checking ? Tr("Checking...") : Tr("Check for updates"))) {
                start_update_check();
            }
            if (update_res.ok && update_res.update_available) {
                ImGui::SameLine(0.0f, 10.0f * s);
                ImGui::PushStyleColor(ImGuiCol_Text, Rgba(kColInfo));
                const std::string upd_lbl = std::string(Tr("Update available")) + ": " + update_res.latest_version;
                if (ImGui::Button(upd_lbl.c_str())) {
                    SDL_OpenURL(update_res.release_url.empty()
                                    ? "https://github.com/Blackwall-xs/blackwall-lilith/releases"
                                    : update_res.release_url.c_str());
                }
                ImGui::PopStyleColor();
            }
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
            bg->AddText(ImVec2(w0.x + edge_x + 195.0f * s, bar_y + 20.0f * s), Col(kColWhite), Tr(ready_to_play ? "Ready to play" : "Choose game folder"));
            const std::string sum_str = (is_compat
                                            ? (std::string(tr_preset_label(lilith::DetectCompatibilityPreset(cfg))) + ", " +
                                               (cfg.compat_console == "series-s" ? "Series S" : "Series X") + ", " +
                                               tr_upscaler_label(cfg.compat_upscaler) + ", " +
                                               (cfg.compat_resolution == "auto" ? std::string(Tr("Auto")) : cfg.compat_resolution))
                                            : (std::string("Core, ") + (cfg.gpu_backend == "vulkan" ? "Vulkan" : "D3D12")));
            bg->AddText(ImVec2(w0.x + edge_x + 195.0f * s, bar_y + 44.0f * s), Col(kColTextSub), sum_str.c_str());
            ImGui::PopFont();

            const float dc_w = 216.0f * s;
            const float dc_ch = 46.0f * s;
            const float dc_h = 48.0f * s;
            const ImVec2 dc0(w1.x - edge_x - dc_w, bar_y + 18.0f * s);
            if (!is_running) {
                ImGui::SetCursorScreenPos(dc0);
                const bool dplay = ImGui::InvisibleButton("dock_play_main", ImVec2(dc_w - dc_ch, dc_h));
                const bool dhov = ImGui::IsItemHovered();
                ImGui::SetCursorScreenPos(ImVec2(dc0.x + dc_w - dc_ch, dc0.y));
                const bool dch = ImGui::InvisibleButton("dock_play_chev", ImVec2(dc_ch, dc_h));
                bg->AddRectFilled(dc0, ImVec2(dc0.x + dc_w, dc0.y + dc_h), Col(dhov ? kColCrimsonHot : kColCrimson), dc_h * 0.5f);
                bg->AddLine(ImVec2(dc0.x + dc_w - dc_ch, dc0.y + 10.0f * s), ImVec2(dc0.x + dc_w - dc_ch, dc0.y + dc_h - 10.0f * s),
                            Col(kColWhite, 0.28f), 1.0f);
                ImGui::PushFont(fonts.body_bold);
                const ImVec2 dts = ImGui::CalcTextSize(Tr("Play"));
                const float dsx = dc0.x + ((dc_w - dc_ch) - (dts.x + 16.0f * s)) * 0.5f;
                const float dcy = dc0.y + dc_h * 0.5f;
                bg->AddTriangleFilled(ImVec2(dsx, dcy - 5.5f * s), ImVec2(dsx, dcy + 5.5f * s), ImVec2(dsx + 9.5f * s, dcy), Col(kColWhite));
                bg->AddText(ImVec2(dsx + 16.0f * s, dcy - dts.y * 0.5f), Col(kColWhite), Tr("Play"));
                ImGui::PopFont();
                const ImVec2 dcc(dc0.x + dc_w - dc_ch * 0.5f, dcy);
                bg->AddLine(ImVec2(dcc.x - 4.5f * s, dcc.y + 2.0f * s), ImVec2(dcc.x, dcc.y - 2.5f * s), Col(kColWhite), 1.6f * s);
                bg->AddLine(ImVec2(dcc.x, dcc.y - 2.5f * s), ImVec2(dcc.x + 4.5f * s, dcc.y + 2.0f * s), Col(kColWhite), 1.6f * s);
                if (dplay) { play_after_warmup = false; trigger_play(); }
                if (dch) open_dock_menu_requested = true;
                if (open_dock_menu_requested) {
                    ImGui::SetNextWindowPos(ImVec2(dc0.x + dc_w, dc0.y - 8.0f * s), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
                    ImGui::OpenPopup("dock_quick_menu");
                    open_dock_menu_requested = false;
                }
                draw_play_quick_menu("dock_quick_menu");
            } else {
                ImGui::SetCursorScreenPos(dc0);
                if (DrawBigPlayButton("dock_stop", Tr("Stop"), ImVec2(dc_w, dc_h), true, fonts.body_bold, s, false)) {
                    play_after_warmup = false;
                    child_runner.RequestStop(2000);
                }
            }
        }

        // Shared checklist modal for importing from another launcher folder.
        if (show_import_options) {
            ImGui::OpenPopup("##import_options");
        }
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(560.0f * s, 342.0f * s), ImGuiCond_Always);
        if (ImGui::BeginPopupModal("##import_options", nullptr,
                                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
            const ImVec2 win_p = ImGui::GetWindowPos();
            const ImVec2 win_s = ImGui::GetWindowSize();
            ImDrawList* modal_dl = ImGui::GetWindowDrawList();
            const ImVec2 win_end(win_p.x + win_s.x, win_p.y + win_s.y);
            const float radius = 18.0f * s;
            modal_dl->AddRectFilled(win_p, win_end, Col(kColSurfaceGlass, 0.99f), radius);
            modal_dl->AddRect(win_p, win_end, Col(kColWhite, 0.16f), radius, 0, 1.0f * s);
            modal_dl->AddRectFilled(ImVec2(win_p.x + 28.0f * s, win_p.y),
                                    ImVec2(win_end.x - 28.0f * s, win_p.y + 2.0f * s), Col(kColCrimson));

            ImGui::SetCursorPos(ImVec2(28.0f * s, 24.0f * s));
            ImGui::PushFont(fonts.body_bold);
            ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Import options"));
            ImGui::PopFont();
            ImGui::SetCursorPos(ImVec2(28.0f * s, 56.0f * s));
            ImGui::PushFont(fonts.small);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 500.0f * s);
            ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Choose what to import from this folder:"));
            ImGui::PopTextWrapPos();
            ImGui::PopFont();

            ImGui::SetCursorPos(ImVec2(28.0f * s, 84.0f * s));
            DrawHairlineDivider(504.0f * s, s);

            ImGui::PushStyleColor(ImGuiCol_CheckMark, Rgba(kColCrimsonHot));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgba(kColInputBg));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Rgba(kColRowHover));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Rgba(kColCrimsonDeep));
            ImGui::PushStyleColor(ImGuiCol_Text, Rgba(kColTextSub));
            const float first_row_y = 112.0f * s;
            const float row_step = 38.0f * s;
            ImGui::SetCursorPos(ImVec2(28.0f * s, first_row_y));
            ImGui::Checkbox(Tr("Settings & graphics"), &import_options.settings);
            ImGui::SetCursorPos(ImVec2(292.0f * s, first_row_y));
            ImGui::Checkbox(Tr("Profiles"), &import_options.profiles);
            ImGui::SetCursorPos(ImVec2(28.0f * s, first_row_y + row_step));
            ImGui::Checkbox(Tr("Saves & storage"), &import_options.saves);
            ImGui::SetCursorPos(ImVec2(292.0f * s, first_row_y + row_step));
            ImGui::Checkbox(Tr("Mods (.dll and .asi)"), &import_options.mods);
            ImGui::SetCursorPos(ImVec2(28.0f * s, first_row_y + 2.0f * row_step));
            ImGui::Checkbox(Tr("Shader replacements"), &import_options.shader_replacements);
            ImGui::PopStyleColor(5);

            const bool any_import_option = import_options.settings || import_options.profiles ||
                                           import_options.saves || import_options.mods ||
                                           import_options.shader_replacements;
            if (!any_import_option) {
                ImGui::SetCursorPos(ImVec2(28.0f * s, 234.0f * s));
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(kColWarn), "%s", Tr("Select at least one thing to import."));
                ImGui::PopFont();
            }

            ImGui::SetCursorPos(ImVec2(28.0f * s, 258.0f * s));
            DrawHairlineDivider(504.0f * s, s);
            ImGui::SetCursorPos(ImVec2(win_s.x - 258.0f * s, 286.0f * s));
            if (DrawGhostPillButton("imp_cancel", Tr("Cancel"), ImVec2(110.0f * s, 38.0f * s), false, s, fonts.small)) {
                show_import_options = false;
                pending_import_path.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0.0f, 10.0f * s);
            if (DrawGhostPillButton("imp_go", Tr("Import"), ImVec2(130.0f * s, 38.0f * s), true, s, fonts.small)) {
                if (any_import_option) {
                    const std::string source_path = pending_import_path;
                    show_import_options = false;
                    pending_import_path.clear();
                    ImGui::CloseCurrentPopup();
                    apply_import_from_path(source_path);
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor();

        // Toast pill top-right under nav.
        if (!toast_text.empty() && SDL_GetTicks() < toast_until_ms) {
            ImDrawList* fdl = ImGui::GetForegroundDrawList();
            ImGui::PushFont(fonts.small);
            const ImVec2 ts = ImGui::CalcTextSize(toast_text.c_str());
            const float tw = ts.x + 32.0f * s;
            const float th = ts.y + 16.0f * s;
            const ImVec2 t0(w1.x - edge_x - tw, w0.y + 80.0f * s);
            fdl->AddRectFilled(t0, ImVec2(t0.x + tw, t0.y + th), Col(0x16161EFFU, 0.96f), th * 0.5f);
            fdl->AddRect(t0, ImVec2(t0.x + tw, t0.y + th), Col(toast_col, 0.72f), th * 0.5f, 0, 1.0f);
            fdl->AddText(ImVec2(t0.x + 16.0f * s, t0.y + 8.0f * s), Col(toast_col), toast_text.c_str());
            ImGui::PopFont();
        }

        // Shader warm-up controls apply live while the helper is running (#7).
        if (is_running && !active_run_is_play) {
            if (edit_shader_cap != cfg.shader_thread_cap || edit_shader_quiet != cfg.shader_quiet_background) {
                lilith::LauncherConfig cand = cfg;
                cand.shader_thread_cap = std::clamp(edit_shader_cap, 0, 64);
                cand.shader_quiet_background = edit_shader_quiet;
                std::vector<std::string> errs;
                if (lilith::SaveConfigToFile(config_path, cand, val_opts, errs)) {
                    cfg.shader_thread_cap = cand.shader_thread_cap;
                    cfg.shader_quiet_background = cand.shader_quiet_background;
                    child_runner.SendStdinLine(lilith::FormatShaderThreadsCommand(cfg.shader_thread_cap));
                    child_runner.SendStdinLine(lilith::FormatShaderQuietCommand(cfg.shader_quiet_background));
                }
            }
        }

        // Settings auto-save: build the candidate config from the editors and
        // save once edits settle briefly. The Save button is gone.
        if (!is_running && !show_setup_screen) {
            static bool settings_save_pending = false;
            static double settings_save_due = 0.0;
            lilith::LauncherConfig pending_cand = build_settings_candidate();
            if (lilith::SerializeConfig(pending_cand) != lilith::SerializeConfig(cfg)) {
                if (!settings_save_pending) {
                    settings_save_pending = true;
                    settings_save_due = ImGui::GetTime() + 0.35;
                } else if (ImGui::GetTime() >= settings_save_due) {
                    save_candidate(std::move(pending_cand), "Settings saved");
                    settings_save_pending = false;
                }
            } else {
                settings_save_pending = false;
            }
        }
        ImGui::End();
        ImGui::Render();

        SDL_SetRenderDrawColorFloat(renderer, clear_rgba[0], clear_rgba[1], clear_rgba[2], clear_rgba[3]);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }

    if (selftest_thread.joinable()) selftest_thread.join();
    if (doctor_thread.joinable()) doctor_thread.join();
    if (preflight_thread.joinable()) preflight_thread.join();
    if (win_events_thread.joinable()) win_events_thread.join();
    if (update_thread.joinable()) update_thread.join();
    if (mp_servers_thread.joinable()) mp_servers_thread.join();
    if (mp_install_thread.joinable()) mp_install_thread.join();
    if (market_thread.joinable()) market_thread.join();

    if (logo_tex != nullptr) SDL_DestroyTexture(logo_tex);
    if (icon_tex != nullptr) SDL_DestroyTexture(icon_tex);
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
