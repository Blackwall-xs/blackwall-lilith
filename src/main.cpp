// Blackwall - experimental Xbox Series X|S (Scarlett / Gen9) title runner.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "blackwall_logo_data.hpp"
#include "lilith_config.hpp"
#include "lilith_i18n.hpp"
#include "lilith_import.hpp"
#include "lilith_diag.hpp"
#include "lilith_env.hpp"
#include "lilith_runner.hpp"
#include "lilith_scaffold.hpp"

#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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

// Blackwall Obsidian & Crimson glass palette.
constexpr std::uint32_t kColBg = 0x060608FFU;
constexpr std::uint32_t kColSurfaceGlass = 0x101015FFU;
constexpr std::uint32_t kColTrack = 0x0C0C10FFU;
constexpr std::uint32_t kColRowHover = 0x1C1C23FFU;
constexpr std::uint32_t kColInputBg = 0x16161DFFU;
constexpr std::uint32_t kColBorderSoft = 0x262630FFU;
constexpr std::uint32_t kColWhite = 0xF2F2F7FFU;
constexpr std::uint32_t kColInkDark = 0x0A0A0DFFU;
constexpr std::uint32_t kColTextMuted = 0x90909BFFU;
constexpr std::uint32_t kColTextSub = 0xC6C6D0FFU;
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
    kEngines = 6,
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
    kTools = 2,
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

ImFont* LoadFont(ImGuiIO& io, const char* const* list, std::size_t n, float px) {
    std::error_code ec;
    for (std::size_t i = 0; i < n; ++i) {
        if (std::filesystem::exists(list[i], ec) && !ec) {
            ImFontConfig fc;
            fc.SizePixels = px;
            fc.OversampleH = 2;
            fc.OversampleV = 2;
            if (ImFont* f = io.Fonts->AddFontFromFileTTF(list[i], px, &fc)) {
                return f;
            }
        }
    }
    return nullptr;
}

FontSet RebuildFonts(ImGuiIO& io, SDL_Renderer* renderer, float layout_scale, float density, bool recreate) {
    io.Fonts->Clear();
    const float rs = lilith::ClampDpiScale(layout_scale * density);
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
    f.body = LoadFont(io, reg, std::size(reg), std::round(20.0f * rs));
    if (f.body == nullptr) {
        ImFontConfig fc;
        fc.SizePixels = std::round(20.0f * rs);
        f.body = io.Fonts->AddFontDefault(&fc);
    }
    f.body_bold = LoadFont(io, semi, std::size(semi), std::round(20.0f * rs));
    if (f.body_bold == nullptr) f.body_bold = f.body;
    f.small = LoadFont(io, reg, std::size(reg), std::round(16.5f * rs));
    if (f.small == nullptr) f.small = f.body;
    f.title = LoadFont(io, bold, std::size(bold), std::round(24.0f * rs));
    if (f.title == nullptr) f.title = f.body_bold;
    f.page = LoadFont(io, bold, std::size(bold), std::round(40.0f * rs));
    if (f.page == nullptr) f.page = f.title;
    f.hero = LoadFont(io, bold, std::size(bold), std::round(52.0f * rs));
    if (f.hero == nullptr) f.hero = f.page;
    f.mono = LoadFont(io, mono, std::size(mono), std::round(16.5f * rs));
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

void DrawSettingRowHeader(const char* title, const char* desc, float wrap_w, FontSet& fonts, float s) {
    ImGui::PushFont(fonts.body_bold);
    ImGui::TextColored(Rgba(kColWhite), "%s", title);
    ImGui::PopFont();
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

std::filesystem::path DiscoverSiblingRunner(const char* argv0, std::string_view engine = "blackwall") {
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

struct DirEntrySummary {
    std::string name;
    bool is_dir = false;
    std::uint64_t bytes = 0;
};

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

std::vector<DirEntrySummary> ListDirectoryEntriesSummary(const std::filesystem::path& dir, std::size_t max_entries = 40) {
    std::vector<DirEntrySummary> out;
    std::error_code ec;
    if (dir.empty() || !std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        return out;
    }
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec || out.size() >= max_entries) break;
        DirEntrySummary item;
        item.name = entry.path().filename().string();
        item.is_dir = entry.is_directory(ec);
        if (!item.is_dir && entry.is_regular_file(ec)) {
            item.bytes = entry.file_size(ec);
        }
        out.push_back(std::move(item));
    }
    std::sort(out.begin(), out.end(), [](const DirEntrySummary& a, const DirEntrySummary& b) {
        if (a.is_dir != b.is_dir) return a.is_dir;
        return a.name < b.name;
    });
    return out;
}

std::size_t CountPreparedShaderFiles(const std::filesystem::path& cache_dir, std::size_t limit = 500) {
    std::error_code ec;
    if (cache_dir.empty() || !std::filesystem::exists(cache_dir, ec) || !std::filesystem::is_directory(cache_dir, ec)) {
        return 0;
    }
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             cache_dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        std::string ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".pso" || ext == ".bin" || ext == ".dxil" || ext == ".dxbc" ||
            ext == ".spv" || ext == ".pipelines" || ext == ".cache") {
            ++count;
            if (count >= limit) break;
        }
    }
    return count;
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
    const lilith::EnvBuildResult env_res =
        lilith::BuildChildEnvironment(cfg, lilith::CaptureProcessEnvironment(), logs_dir);
    const lilith::StageCommand cmd =
        lilith::BuildStageCommand(lilith::LaunchStage::kWarmup, cfg, book_dir, false, logs_dir);
    std::string spawn_err;
    if (child_runner.Start(cmd, env_res, logs_dir, log_buffer, false, spawn_err)) {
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

}  // namespace

int main(int argc, char** argv) {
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
    if (!cli_opts.engine.empty()) cfg.engine = cli_opts.engine;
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

    float display_scale = lilith::ClampDpiScale(SDL_GetWindowDisplayScale(window));
    float pixel_density = lilith::ClampDpiScale(SDL_GetWindowPixelDensity(window));
    float layout_scale = lilith::ClampDpiScale(display_scale / pixel_density);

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
    SDL_MaximizeWindow(window);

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
        const std::filesystem::path bw_sibling = DiscoverSiblingRunner(argc > 0 ? argv[0] : nullptr, "blackwall");
        const bool have_bw = !bw_sibling.empty();
        if (have_bw || !cfg.runner_path.empty()) {
            doctor_state.queried = true;
            lilith::LauncherConfig doc_cfg = cfg;
            if (have_bw && doc_cfg.engine == "compatibility") {
                doc_cfg.engine = "blackwall";
                doc_cfg.runner_path = bw_sibling.string();
            }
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

    FolderDialogState folder_dialog;
    FolderDialogState profile_dialog;
    FolderDialogState import_dialog;
    FolderDialogState mods_dialog;
    std::string import_status_text;
    std::uint32_t import_status_col = kColOk;
    std::string saves_status_text;
    std::uint32_t saves_status_col = kColOk;
    std::size_t cached_shader_count = 0;
    Uint64 last_shader_scan_ms = 0;
    bool open_play_menu_requested = false;
    bool open_dock_menu_requested = false;
    bool play_after_warmup = false;
    bool show_changes_popup = false;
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
    // Startup engine chooser: shown after first-time setup and on normal launches, so the
    // user picks Blackwall Core or Blackwall Compatibility before the main page opens.
    bool show_engine_picker = !show_setup_screen && !explicit_config && cli_opts.engine.empty();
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
        if (!setup_from_settings && !explicit_config && cli_opts.engine.empty()) {
            show_engine_picker = true;
        }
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
    static const char* const kResVals[] = {"auto", "1280x720", "1280x800", "1920x1080", "2560x1440", "3440x1440", "3840x2160"};
    static const char* const kResLabels[] = {"Auto (default)", "1280 x 720", "1280 x 800", "1920 x 1080", "2560 x 1440", "3440 x 1440 (UW)", "3840 x 2160 (4K)"};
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
    static const char* const kDrawVals[] = {"auto", "50%", "75%", "100%", "125%", "150%"};
    static const char* const kDrawLabels[] = {"Auto", "50%", "75%", "100%", "125%", "150%"};
    static const char* const kDensVals[] = {"auto", "0%", "25%", "50%", "75%", "100%", "125%", "150%"};
    static const char* const kDensLabels[] = {"Auto", "0%", "25%", "50%", "75%", "100%", "125%", "150%"};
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
    char edit_save_root[512] = {};
    std::snprintf(edit_save_root, sizeof(edit_save_root), "%s", cfg.save_root.c_str());

    int edit_res_idx = index_of(kResVals, 7, cfg.compat_resolution);
    int edit_disp_idx = index_of(kDispVals, 3, cfg.compat_display_mode);
    int edit_vsync_idx = index_of(kVsyncVals, 3, cfg.compat_vsync);
    int edit_tearing_idx = index_of(kTriVals, 3, cfg.compat_allow_tearing);
    int edit_hdr_idx = index_of(kHdrVals, 3, cfg.compat_hdr);
    int edit_hdr_pw = cfg.compat_hdr_paper_white;
    int edit_hdr_peak = cfg.compat_hdr_peak_nits;
    bool edit_ultrawide = cfg.compat_ultrawide;
    int edit_skip_intro_idx = index_of(kTriVals, 3, cfg.compat_skip_intro);
    int edit_fast_startup_idx = index_of(kTriVals, 3, cfg.compat_fast_startup);
    bool edit_hide_banner = cfg.compat_hide_pipeline_banner;
    bool edit_perf_ov = cfg.compat_perf_overlay;
    int edit_lang_idx = index_of(kLangVals, 14, cfg.compat_game_language);

    int edit_up_idx = index_of(kUpVals, 4, cfg.compat_upscaler);
    int edit_up_mode_idx = index_of(kUpModeVals, 7, cfg.compat_upscaler_mode);
    int edit_dlss_preset_idx = index_of(kPresetVals, 10, cfg.compat_dlss_preset);
    int edit_rr_preset_idx = index_of(kPresetVals, 10, cfg.compat_rr_preset);
    int edit_int8_idx = index_of(kInt8Vals, 7, cfg.compat_dlss_int8);
    int edit_int8_fg_idx = index_of(kInt8FgVals, 2, cfg.compat_dlss_int8_fg_engine);
    int edit_sharp_idx = index_of(kSharpVals, 12, cfg.compat_sharpening);
    int edit_sharpener_idx = index_of(kSharpenerVals, 2, cfg.compat_sharpener);
    int edit_fg_idx = index_of(kFgVals, 4, cfg.compat_frame_generation);
    int edit_fg_impl_idx = index_of(kFgImplVals, 4, cfg.compat_frame_generator);
    int edit_reflex_idx = index_of(kReflexVals, 4, cfg.compat_reflex);
    int edit_rr_idx = index_of(kRrVals, 3, cfg.compat_ray_reconstruction);
    bool edit_max_rt = cfg.compat_max_rt;

    int edit_tex_idx = index_of(kTexVals, 3, cfg.compat_texture_detail);
    bool edit_aniso = cfg.compat_aniso_16;
    bool edit_full_refl = cfg.compat_full_reflections;
    int edit_draw_idx = index_of(kDrawVals, 6, cfg.compat_draw_scale);
    int edit_crowd_idx = index_of(kDensVals, 8, cfg.compat_crowd_density);
    int edit_traffic_idx = index_of(kDensVals, 8, cfg.compat_traffic_density);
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
    int edit_rdna2_shadow_idx = index_of(kTriVals, 3, cfg.compat_rdna2_shadow_fix);
    int edit_fog_idx = index_of(kTriVals, 3, cfg.compat_fog_filter);
    bool edit_steady_light = cfg.compat_steady_light;
    bool edit_rt_far = cfg.compat_rt_far_objects;
    bool edit_fp = cfg.compat_first_person;

    int edit_async_idx = index_of(kTriVals, 3, cfg.compat_async_compute);
    bool edit_large_pages = cfg.compat_large_pages;
    int edit_cache_gb = cfg.compat_cache_max_gb;
    int edit_stream_mb = cfg.compat_stream_budget_mb;
    int edit_card_mb = cfg.compat_card_budget_mb;
    int edit_kept_mips = cfg.compat_kept_mips_mb;
    int edit_dstorage_gb = cfg.compat_dstorage_cache_gb;
    int edit_hp_idx = index_of(kHpVals, 3, cfg.compat_audio_headphones);
    int edit_mnk_idx = index_of(kTriVals, 3, cfg.compat_mnk);
    int edit_haptics_idx = index_of(kTriVals, 3, cfg.compat_ds_haptics);
    int edit_triggers_idx = index_of(kTriVals, 3, cfg.compat_ds_triggers);
    int edit_touchpad_idx = index_of(kTriVals, 3, cfg.compat_ds_touchpad);
    int edit_ds_speaker_idx = index_of(kSpeakerVals, 4, cfg.compat_ds_speaker);
    int edit_ds_lightbar_idx = index_of(kLedVals, 3, cfg.compat_ds_lightbar);
    int edit_ds_feel_idx = index_of(kTriVals, 3, cfg.compat_ds_ps5_feel);
    int edit_xbox_led_idx = index_of(kLedVals, 3, cfg.compat_xbox_led);
    int edit_xbox_trig_idx = index_of(kTriVals, 3, cfg.compat_xbox_triggers);
    int edit_ach_idx = index_of(kTriVals, 3, cfg.compat_achievements);
    int edit_ach_toast_idx = index_of(kTriVals, 3, cfg.compat_achievement_toasts);

    auto sync_editors_from_cfg = [&]() {
        edit_compat_renderer_idx =
            (cfg.compat_renderer == "translated") ? 1 : (cfg.compat_renderer == "native") ? 2 : 0;
        edit_console_idx = index_of(kConsoleVals, 2, cfg.compat_console);
        std::snprintf(edit_compat_exe, sizeof(edit_compat_exe), "%s", cfg.compat_exe_path.c_str());
        std::snprintf(edit_mods_dir, sizeof(edit_mods_dir), "%s", cfg.compat_mods_dir.c_str());
        edit_gpu_idx = (cfg.gpu_backend == "vulkan") ? 1 : 0;
        edit_frame_cap = cfg.frame_cap;
        edit_pipeline_workers = cfg.pipeline_workers;
        std::snprintf(edit_save_root, sizeof(edit_save_root), "%s", cfg.save_root.c_str());
        edit_res_idx = index_of(kResVals, 7, cfg.compat_resolution);
        edit_disp_idx = index_of(kDispVals, 3, cfg.compat_display_mode);
        edit_vsync_idx = index_of(kVsyncVals, 3, cfg.compat_vsync);
        edit_tearing_idx = index_of(kTriVals, 3, cfg.compat_allow_tearing);
        edit_hdr_idx = index_of(kHdrVals, 3, cfg.compat_hdr);
        edit_hdr_pw = cfg.compat_hdr_paper_white;
        edit_hdr_peak = cfg.compat_hdr_peak_nits;
        edit_ultrawide = cfg.compat_ultrawide;
        edit_skip_intro_idx = index_of(kTriVals, 3, cfg.compat_skip_intro);
        edit_fast_startup_idx = index_of(kTriVals, 3, cfg.compat_fast_startup);
        edit_hide_banner = cfg.compat_hide_pipeline_banner;
        edit_perf_ov = cfg.compat_perf_overlay;
        edit_lang_idx = index_of(kLangVals, 14, cfg.compat_game_language);
        edit_up_idx = index_of(kUpVals, 4, cfg.compat_upscaler);
        edit_up_mode_idx = index_of(kUpModeVals, 7, cfg.compat_upscaler_mode);
        edit_dlss_preset_idx = index_of(kPresetVals, 10, cfg.compat_dlss_preset);
        edit_rr_preset_idx = index_of(kPresetVals, 10, cfg.compat_rr_preset);
        edit_int8_idx = index_of(kInt8Vals, 7, cfg.compat_dlss_int8);
        edit_int8_fg_idx = index_of(kInt8FgVals, 2, cfg.compat_dlss_int8_fg_engine);
        edit_sharp_idx = index_of(kSharpVals, 12, cfg.compat_sharpening);
        edit_sharpener_idx = index_of(kSharpenerVals, 2, cfg.compat_sharpener);
        edit_fg_idx = index_of(kFgVals, 4, cfg.compat_frame_generation);
        edit_fg_impl_idx = index_of(kFgImplVals, 4, cfg.compat_frame_generator);
        edit_reflex_idx = index_of(kReflexVals, 4, cfg.compat_reflex);
        edit_rr_idx = index_of(kRrVals, 3, cfg.compat_ray_reconstruction);
        edit_max_rt = cfg.compat_max_rt;
        edit_tex_idx = index_of(kTexVals, 3, cfg.compat_texture_detail);
        edit_aniso = cfg.compat_aniso_16;
        edit_full_refl = cfg.compat_full_reflections;
        edit_draw_idx = index_of(kDrawVals, 6, cfg.compat_draw_scale);
        edit_crowd_idx = index_of(kDensVals, 8, cfg.compat_crowd_density);
        edit_traffic_idx = index_of(kDensVals, 8, cfg.compat_traffic_density);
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
        edit_rdna2_shadow_idx = index_of(kTriVals, 3, cfg.compat_rdna2_shadow_fix);
        edit_fog_idx = index_of(kTriVals, 3, cfg.compat_fog_filter);
        edit_steady_light = cfg.compat_steady_light;
        edit_rt_far = cfg.compat_rt_far_objects;
        edit_fp = cfg.compat_first_person;
        edit_async_idx = index_of(kTriVals, 3, cfg.compat_async_compute);
        edit_large_pages = cfg.compat_large_pages;
        edit_cache_gb = cfg.compat_cache_max_gb;
        edit_stream_mb = cfg.compat_stream_budget_mb;
        edit_card_mb = cfg.compat_card_budget_mb;
        edit_kept_mips = cfg.compat_kept_mips_mb;
        edit_dstorage_gb = cfg.compat_dstorage_cache_gb;
        edit_hp_idx = index_of(kHpVals, 3, cfg.compat_audio_headphones);
        edit_mnk_idx = index_of(kTriVals, 3, cfg.compat_mnk);
        edit_haptics_idx = index_of(kTriVals, 3, cfg.compat_ds_haptics);
        edit_triggers_idx = index_of(kTriVals, 3, cfg.compat_ds_triggers);
        edit_touchpad_idx = index_of(kTriVals, 3, cfg.compat_ds_touchpad);
        edit_ds_speaker_idx = index_of(kSpeakerVals, 4, cfg.compat_ds_speaker);
        edit_ds_lightbar_idx = index_of(kLedVals, 3, cfg.compat_ds_lightbar);
        edit_ds_feel_idx = index_of(kTriVals, 3, cfg.compat_ds_ps5_feel);
        edit_xbox_led_idx = index_of(kLedVals, 3, cfg.compat_xbox_led);
        edit_xbox_trig_idx = index_of(kTriVals, 3, cfg.compat_xbox_triggers);
        edit_ach_idx = index_of(kTriVals, 3, cfg.compat_achievements);
        edit_ach_toast_idx = index_of(kTriVals, 3, cfg.compat_achievement_toasts);
    };

    auto save_candidate = [&](lilith::LauncherConfig cand, const char* msg) {
        std::vector<std::string> errs;
        if (lilith::SaveConfigToFile(config_path, cand, val_opts, errs)) {
            cfg = std::move(cand);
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

    auto apply_engine = [&](int idx) {
        if (child_runner.IsRunning()) return;
        const char* eng_id = (idx == 1) ? "compatibility" : "blackwall";
        if (cfg.engine == eng_id) return;
        lilith::LauncherConfig cand = cfg;
        cand.engine = eng_id;
        const std::filesystem::path sib = DiscoverSiblingRunner(argc > 0 ? argv[0] : nullptr, cand.engine);
        if (!sib.empty()) cand.runner_path = sib.string();
        save_candidate(std::move(cand),
                       idx == 1 ? "Engine: Blackwall Compatibility" : "Engine: Blackwall Core");
    };

    auto pick_engine = [&](int idx) {
        apply_engine(idx);
        show_engine_picker = false;
        setup_from_settings = false;
        active_tab = TopTab::kPlay;
        settings_sub = SettingsSubTab::kGraphics;
        log_buffer.Push(lilith::LogSignal::kPass, "engine",
                        idx == 1 ? "Starting with Blackwall Compatibility" : "Starting with Blackwall Core");
    };

    auto trigger_play = [&]() {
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
        const lilith::EnvBuildResult env_res =
            lilith::BuildChildEnvironment(cfg, lilith::CaptureProcessEnvironment(), logs_dir);
        const lilith::StageCommand cmd =
            lilith::BuildStageCommand(lilith::LaunchStage::kPlay, cfg, {}, false, logs_dir);
        std::string spawn_err;
        if (child_runner.Start(cmd, env_res, logs_dir, log_buffer, false, spawn_err)) {
            active_run_is_play = true;
            progress_fraction = 0.25f;
            progress_label = cfg.safe_mode ? "Running (Safe Mode)..." : "Running...";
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
                const float next_l = lilith::ClampDpiScale(next_d / next_p);
                if (std::fabs(next_l - layout_scale) > 0.01f || std::fabs(next_p - pixel_density) > 0.01f) {
                    const float ratio = next_l / layout_scale;
                    layout_scale = next_l;
                    display_scale = next_d;
                    pixel_density = next_p;
                    int cw = 0, ch = 0;
                    SDL_GetWindowSize(window, &cw, &ch);
                    SDL_SetWindowMinimumSize(
                        window,
                        static_cast<int>(std::lround(static_cast<float>(kMinBaseWidth) * layout_scale)),
                        static_cast<int>(std::lround(static_cast<float>(kMinBaseHeight) * layout_scale)));
                    if (cw > 0 && ch > 0) {
                        SDL_SetWindowSize(
                            window,
                            static_cast<int>(std::lround(static_cast<float>(cw) * ratio)),
                            static_cast<int>(std::lround(static_cast<float>(ch) * ratio)));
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
                    lilith::LauncherConfig cand = cfg;
                    const auto res = lilith::ImportFromLauncherDirectory(
                        import_dialog.selected_path, cand,
                        cand.data_root.empty() ? portable_data_dir : std::filesystem::path(cand.data_root));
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
                        log_buffer.Push(lilith::LogSignal::kPass, "import", res.message);
                        show_toast(res.message, kColOk);
                    } else {
                        import_status_text = res.error;
                        import_status_col = kColFail;
                        log_buffer.Push(lilith::LogSignal::kWarn, "import", res.error);
                        show_toast("Import found no profiles", kColWarn);
                    }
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
                 progress_label == "Preparing shaders...")) {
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
        const bool runner_ok = FileExistsSafe(cfg.runner_path);
        const std::filesystem::path profile_dir = lilith::EngineProfileDir(cfg.data_root, cfg.engine);
        std::string pkg_err_live;
        const bool pkg_ok = !cfg.package_dir.empty() && lilith::ValidatePackageDirectory(cfg.package_dir, pkg_err_live);
        const float time_s = static_cast<float>(SDL_GetTicks()) * 0.001f;

        std::string gpu_label = is_compat ? lilith::i18n::Tr("Compatibility Runtime") : lilith::i18n::Tr("Detecting GPU...");
        std::string gpu_vram = "";
        bool doc_pass = false;
        bool doc_ready = false;
        {
            std::lock_guard<std::mutex> lock(doctor_state.mutex);
            if (doctor_state.ready && doctor_state.report.valid) {
                doc_ready = true;
                doc_pass = doctor_state.report.overall_pass;
                gpu_label = doctor_state.report.adapter_description.empty()
                                ? "Direct3D 12 GPU"
                                : doctor_state.report.adapter_description;
                const double gib = static_cast<double>(doctor_state.report.dedicated_vram_bytes) / (1024.0 * 1024.0 * 1024.0);
                char vb[48];
                std::snprintf(vb, sizeof(vb), "%.0f GiB VRAM", gib);
                gpu_vram = vb;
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

        const bool show_chrome = !show_setup_screen && !show_engine_picker;
        DrawAmbientBackdrop(bg, w0, w1, s, show_engine_picker || active_tab == TopTab::kPlay, time_s, logo_tex);

        // -----------------------------------------------------------------
        // TOP FLOATING HEADER BAR (brand | capsule nav | engine pill | window controls)
        // -----------------------------------------------------------------
        const bool is_maximized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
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
        auto tr_preset_label = [&](const std::string& p) -> const char* {
            if (p == "max-fps") return Tr("Max FPS");
            if (p == "performance") return Tr("Performance");
            if (p == "balanced") return Tr("Balanced");
            if (p == "quality") return Tr("Quality");
            if (p == "max-quality") return Tr("Max Quality");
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
                if (ImGui::MenuItem(Tr("Engines"))) {
                    active_tab = TopTab::kEngines;
                }
                ImGui::PopFont();
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
        };

        // Centered capsule navigation bar (hidden during first-time setup and engine picker).
        const char* nav_labels[] = {Tr("Play"), Tr("Settings"), Tr("Saves"), Tr("Mods"), Tr("System")};
        const float pill_h = 46.0f * s;
        float max_nav_w = 96.0f * s;
        ImGui::PushFont(fonts.body_bold);
        for (int i = 0; i < 5; ++i) {
            max_nav_w = (std::max)(max_nav_w, ImGui::CalcTextSize(nav_labels[i]).x + 36.0f * s);
        }
        ImGui::PopFont();
        const float pill_w = std::clamp(max_nav_w * 5.0f + 8.0f * s, 576.0f * s, 860.0f * s);
        const float pill_x = w0.x + (W - pill_w) * 0.5f;
        const float pill_y = w0.y + 15.0f * s;
        if (show_chrome) {
            const int cur_nav = (active_tab == TopTab::kEngines || active_tab == TopTab::kTools)
                                    ? -1
                                    : static_cast<int>(active_tab);
            ImGui::SetCursorScreenPos(ImVec2(pill_x, pill_y));
            const int picked_tab = DrawSegmentedControl("top_nav", nav_labels, 5, cur_nav,
                                                        pill_w, pill_h, s, fonts.body_bold);
            if (picked_tab >= 0 && picked_tab != cur_nav) {
                active_tab = static_cast<TopTab>(picked_tab);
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
            if (is_maximized) SDL_RestoreWindow(window);
            else SDL_MaximizeWindow(window);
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

        // Right-side active engine quick pill tucked cleanly left of window buttons.
        const char* eng_pill_txt = is_compat ? Tr("Compatibility") : Tr("Core Engine");
        const float ep_w = 192.0f * s;
        const float ep_h = 42.0f * s;
        const ImVec2 ep0(wb_x0 - 16.0f * s - ep_w, w0.y + 17.0f * s);
        if (show_chrome) {
            ImGui::SetCursorScreenPos(ep0);
            if (DrawGhostPillButton("top_eng", eng_pill_txt, ImVec2(ep_w, ep_h), false, s, fonts.body)) {
                active_tab = TopTab::kEngines;
            }
            bg->AddCircleFilled(ImVec2(ep0.x + 16.0f * s, ep0.y + ep_h * 0.5f), 4.0f * s,
                                Col(is_compat ? kColCrimsonHot : kColOk));
        }

        // Refresh native frameless drag/resize hit-test rectangles.
        hit_state.drag_bar_h = top_h;
        hit_state.resize_margin = 6.0f * s;
        hit_state.maximized = is_maximized;
        hit_state.nav_rect = show_chrome ? HitRect{pill_x - w0.x, pill_y - w0.y, pill_x - w0.x + pill_w, pill_y - w0.y + pill_h} : HitRect{};
        hit_state.eng_rect = show_chrome ? HitRect{ep0.x - w0.x, ep0.y - w0.y, ep0.x - w0.x + ep_w, ep0.y - w0.y + ep_h} : HitRect{};
        hit_state.win_btns_rect = {wb_x0 - w0.x, wb_y - w0.y, wb_x0 - w0.x + wb_w * 3.0f, wb_y - w0.y + wb_h};

        // -----------------------------------------------------------------
        // BODY AREA
        // -----------------------------------------------------------------
        const float bottom_bar_h = show_engine_picker ? 28.0f * s
                                                      : ((active_tab == TopTab::kPlay) ? 104.0f * s : 84.0f * s);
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

            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        } else if (show_engine_picker) {
            const float pw = (std::min)(W - 96.0f * s, 1120.0f * s);
            const float px = w0.x + (W - pw) * 0.5f;
            const float heading_y = body_y + (std::max)(8.0f * s, (body_h - 540.0f * s) * 0.30f);

            ImGui::PushFont(fonts.page);
            const char* heading = Tr("Choose Your Engine");
            const ImVec2 hsz = ImGui::CalcTextSize(heading);
            bg->AddText(ImVec2(w0.x + (W - hsz.x) * 0.5f, heading_y), Col(kColWhite), heading);
            ImGui::PopFont();

            ImGui::PushFont(fonts.body);
            const char* sub = Tr("Select which Blackwall engine Lilith should open. You can switch anytime from the Engines tab.");
            const ImVec2 ssz = ImGui::CalcTextSize(sub);
            bg->AddText(ImVec2(w0.x + (W - ssz.x) * 0.5f, heading_y + hsz.y + 12.0f * s), Col(kColTextSub), sub);
            ImGui::PopFont();

            const float gap = 28.0f * s;
            const float card_w = (pw - gap) * 0.5f;
            const float cards_y = heading_y + hsz.y + 12.0f * s + ssz.y + 38.0f * s;
            const float footer_h = 52.0f * s;
            const float card_h = std::clamp(w1.y - bottom_bar_h - cards_y - footer_h, 320.0f * s, 420.0f * s);
            const float pad = 28.0f * s;
            int pick_choice = -1;

            auto picker_card = [&](int idx, const char* id, const char* title, const char* tag,
                                   const char* desc, const char* exe_name) {
                const bool active = (cfg.engine == (idx == 1 ? "compatibility" : "blackwall"));
                const bool installed = !DiscoverSiblingRunner(argc > 0 ? argv[0] : nullptr,
                                                              idx == 1 ? "compatibility" : "blackwall").empty();
                const ImVec2 p0(px + (card_w + gap) * static_cast<float>(idx), cards_y);
                const ImVec2 p1(p0.x + card_w, p0.y + card_h);
                const float cr = 22.0f * s;

                ImGui::SetCursorScreenPos(p0);
                ImGui::PushID(id);
                const bool top_clicked = ImGui::InvisibleButton("pick_area", ImVec2(card_w, card_h - pad - 60.0f * s));
                ImGui::PopID();
                const bool hov = ImGui::IsMouseHoveringRect(p0, p1);

                bg->AddRectFilled(ImVec2(p0.x - 4.0f * s, p0.y + 8.0f * s),
                                  ImVec2(p1.x + 4.0f * s, p1.y + 12.0f * s),
                                  Col(0x000000FFU, 0.45f), cr + 4.0f * s);
                bg->AddRectFilled(p0, p1, Col(active ? 0x1D1014FFU : (hov ? 0x171720FFU : 0x121219FFU), 0.93f), cr);
                bg->AddRect(p0, p1, Col(active ? kColCrimson : (hov ? kColCrimsonHot : kColWhite),
                                        active ? 0.85f : (hov ? 0.50f : 0.15f)), cr, 0, active || hov ? 1.8f : 1.1f);
                bg->AddLine(ImVec2(p0.x + cr, p0.y + 1.0f), ImVec2(p1.x - cr, p0.y + 1.0f),
                            Col(kColWhite, 0.30f), 1.0f);

                DrawChip(bg, ImVec2(p0.x + pad, p0.y + 24.0f * s), active ? Tr("CURRENT") : tag,
                         active ? kColCrimsonHot : kColInfo, fonts.small, s);
                const char* inst_txt = installed ? Tr("INSTALLED") : Tr("MISSING");
                ImGui::PushFont(fonts.small);
                const float inst_w = ImGui::CalcTextSize(inst_txt).x + 20.0f * s;
                ImGui::PopFont();
                DrawChip(bg, ImVec2(p1.x - pad - inst_w, p0.y + 24.0f * s),
                         inst_txt, installed ? kColOk : kColWarn, fonts.small, s);

                ImGui::PushFont(fonts.title);
                bg->AddText(ImVec2(p0.x + pad, p0.y + 70.0f * s), Col(kColWhite), title);
                ImGui::PopFont();

                ImGui::PushFont(fonts.body);
                ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p0.y + 116.0f * s));
                ImGui::PushTextWrapPos(p1.x - pad);
                ImGui::TextColored(Rgba(kColTextSub), "%s", desc);
                ImGui::PopTextWrapPos();
                ImGui::PopFont();

                ImGui::PushFont(fonts.mono);
                bg->AddText(ImVec2(p0.x + pad, p1.y - pad - 52.0f * s - 28.0f * s),
                            Col(kColTextMuted), exe_name);
                ImGui::PopFont();

                ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p1.y - pad - 52.0f * s));
                const bool cta_clicked = DrawBigPlayButton(
                    idx == 0 ? "pick_core" : "pick_compat",
                    idx == 0 ? Tr("Open Blackwall Core") : Tr("Open Blackwall Compatibility"),
                    ImVec2(card_w - pad * 2.0f, 52.0f * s), false, fonts.body_bold, s, active, true);
                if (top_clicked || cta_clicked) pick_choice = idx;
            };

            picker_card(0, "pick_0", "Blackwall Core", Tr("PRIMARY"),
                        Tr("Original C++20 title runner with D3D12 and Vulkan backends, doctor diagnostics, and pipeline warm-up."),
                        "blackwall.exe");
            picker_card(1, "pick_1", "Blackwall Compatibility", Tr("SECOND ENGINE"),
                        Tr("Windows D3D12 compatibility runtime with Translated and Native paths, F1 overlay, and isolated shader cache."),
                        "bwcompat.exe");

            ImGui::PushFont(fonts.small);
            const std::string foot = std::string(Tr("Profile folder")) + ": " + cfg.data_root +
                                     "   -   " + Tr("Profile, save, and shader caches stay isolated per engine.");
            const ImVec2 fsz = ImGui::CalcTextSize(foot.c_str());
            bg->AddText(ImVec2(w0.x + (W - fsz.x) * 0.5f, cards_y + card_h + 20.0f * s),
                        Col(kColTextMuted), foot.c_str());
            ImGui::PopFont();

            if (pick_choice >= 0) pick_engine(pick_choice);
        } else if (active_tab == TopTab::kPlay) {
            // Refresh shader cache status periodically (every 5 seconds while on Play).
            const Uint64 now_ms = SDL_GetTicks();
            if (last_shader_scan_ms == 0 || now_ms - last_shader_scan_ms > 5000ULL) {
                last_shader_scan_ms = now_ms;
                const std::filesystem::path sc_dir = is_compat
                    ? (cfg.cache_root.empty() ? (profile_dir / "cache") : (std::filesystem::path(cfg.cache_root) / "compatibility"))
                    : (std::filesystem::path(cfg.cache_root) / "pipeline-book");
                cached_shader_count = CountPreparedShaderFiles(sc_dir);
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
            const std::string shader_summary = (cached_shader_count > 0)
                ? (std::string(Tr("Prepared")) + " (" + std::to_string(cached_shader_count) + (cached_shader_count >= 500 ? "+" : "") + ")")
                : std::string(Tr("Not checked"));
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
            if (ImGui::Button(Tr("Check for updates"))) {
                SDL_OpenURL("https://github.com/Blackwall-xs/blackwall-lilith/releases");
            }
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
            const char* right_hint = is_compat ? Tr("F1 opens the in-game overlay") : Tr("Isolated profile under profiles/blackwall");
            const ImVec2 hsz = ImGui::CalcTextSize(right_hint);
            bg->AddText(ImVec2(w1.x - edge_x - hsz.x, w1.y - 28.0f * s), Col(kColTextMuted), right_hint);
            ImGui::PopFont();
        } else {
            // Secondary Pages inside one sleek frosted dark-glass container.
            const float pw = (std::min)(W - 76.0f * s, 1480.0f * s);
            const float px = (W - pw) * 0.5f;
            const float ph = (std::min)(body_h - 24.0f * s, 800.0f * s);
            const float py = body_y + (body_h - ph) * 0.5f;
            const ImVec2 p0(w0.x + px, py);
            const ImVec2 p1(p0.x + pw, p0.y + ph);

            bg->AddRectFilled(p0, p1, Col(0x0D0D12FFU, 0.88f), 22.0f * s);
            bg->AddRect(p0, p1, Col(kColWhite, 0.13f), 22.0f * s, 0, 1.0f);

            const float pad = 32.0f * s;
            const float cw = pw - pad * 2.0f;
            const float ch = ph - pad * 2.0f;
            ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p0.y + pad));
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

                // Right-side search bar + profile pill.
                const float prof_w = 138.0f * s;
                const float srch_w = 248.0f * s;
                ImGui::SetCursorScreenPos(ImVec2(bar_start_x + cw - prof_w - srch_w - 10.0f * s, bar_start_y));
                ImGui::PushFont(fonts.small);
                ImGui::SetNextItemWidth(srch_w);
                ImGui::InputTextWithHint("##set_search", Tr("Find a setting..."), settings_search, sizeof(settings_search));
                ImGui::PopFont();
                ImGui::SetCursorScreenPos(ImVec2(bar_start_x + cw - prof_w, bar_start_y));
                DrawGhostPillButton("prof_badge", tr_profile_label(cfg.active_profile), ImVec2(prof_w, 34.0f * s), false, s, fonts.small);

                ImGui::SetCursorScreenPos(ImVec2(bar_start_x, bar_start_y + 38.0f * s));
                ImGui::GetWindowDrawList()->AddLine(ImVec2(bar_start_x, bar_start_y + 38.0f * s),
                                                    ImVec2(bar_start_x + cw, bar_start_y + 38.0f * s),
                                                    Col(kColWhite, 0.10f), 1.0f);
                ImGui::Dummy(ImVec2(0.0f, 16.0f * s));

                // Fit headline + estimated VRAM.
                const double est_vram = lilith::EstimateCompatVramGib(cfg);
                double total_vram = 0.0;
                {
                    std::lock_guard<std::mutex> lock(doctor_state.mutex);
                    if (doctor_state.ready && doctor_state.report.valid) {
                        total_vram = static_cast<double>(doctor_state.report.dedicated_vram_bytes) / (1024.0 * 1024.0 * 1024.0);
                    }
                }
                const bool over_vram = (total_vram > 1.0 && est_vram > total_vram * 0.96);
                if (is_compat) {
                    const std::string fit_msg = (over_vram ? std::string(Tr("Likely too much VRAM for")) : std::string(Tr("Your setup fits on"))) +
                                                " " + (gpu_label.empty() ? std::string(Tr("your GPU")) : gpu_label);
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(over_vram ? kColWarn : kColWhite), "%s", fit_msg.c_str());
                    ImGui::PopFont();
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

                // 6-card horizontal Quality Preset bar (on Graphics tab, Compatibility mode).
                if (is_compat && settings_sub == SettingsSubTab::kGraphics && search_low.empty()) {
                    const std::string cur_pre = lilith::DetectCompatibilityPreset(cfg);
                    const char* pre_ids[] = {"max-fps", "performance", "balanced", "quality", "max-quality", "custom"};
                    const char* pre_lbls[] = {Tr("Max FPS"), Tr("Performance"), Tr("Balanced"), Tr("Quality"), Tr("Max Quality"), Tr("Custom")};
                    const float pgap = 10.0f * s;
                    const float card_w = (cw - pgap * 5.0f) / 6.0f;
                    const float card_h = 56.0f * s;
                    for (int i = 0; i < 6; ++i) {
                        const bool active_p = (cur_pre == pre_ids[i]);
                        const ImVec2 pp0 = ImGui::GetCursorScreenPos();
                        ImGui::PushID(i + 700);
                        const bool clicked = ImGui::InvisibleButton("qpre", ImVec2(card_w, card_h));
                        const bool hov = ImGui::IsItemHovered();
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
                        if (clicked && i < 5) {
                            lilith::LauncherConfig cand = cfg;
                            lilith::ApplyCompatibilityPreset(cand, pre_ids[i]);
                            if (save_candidate(std::move(cand), (std::string("Preset: ") + pre_lbls[i]).c_str())) {
                                sync_editors_from_cfg();
                            }
                        }
                        if (i < 5) ImGui::SameLine(0.0f, pgap);
                    }
                    ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                }

                // Main split: left scrollable rows, right live Inspector card.
                const float right_w = 340.0f * s;
                const float left_w = cw - right_w - 28.0f * s;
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
                auto begin_row = [&](const char* title, const char* desc, float ctrl_w, float ctrl_h, float& out_ctrl_x, float& out_ctrl_y, float& out_next_y) {
                    const ImVec2 r0 = ImGui::GetCursorPos();
                    DrawSettingRowHeader(Tr(title), Tr(desc), row_w - ctrl_w - 24.0f * s, fonts, s);
                    const float hdr_end_y = ImGui::GetCursorPosY();
                    out_ctrl_x = r0.x + row_w - ctrl_w;
                    out_ctrl_y = r0.y + 4.0f * s;
                    out_next_y = (std::max)(hdr_end_y, out_ctrl_y + ctrl_h) + 12.0f * s;
                };
                auto combo_row = [&](const char* id, const char* title, const char* desc,
                                     const char* const* labels, int count, int& idx, float ctrl_w = 240.0f,
                                     const char* fps_i = "Low", const char* vram_i = "Low") {
                    if (!matches_search(title, desc)) return false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(title, desc, ctrl_w * s, 38.0f * s, cx, cy, ny);
                    std::vector<const char*> tr_labels;
                    tr_labels.reserve(static_cast<std::size_t>(count));
                    for (int i = 0; i < count; ++i) tr_labels.push_back(Tr(labels[i]));
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(ctrl_w * s);
                    const bool chg = ImGui::Combo(id, &idx, tr_labels.data(), count);
                    ImGui::PopFont();
                    track_hover(title, desc, fps_i, vram_i);
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return chg;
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
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(title, desc, eff_w, 40.0f * s, cx, cy, ny);
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    const int prev = idx;
                    idx = DrawSegmentedControl(id, tr_labels.data(), count, idx, eff_w, 40.0f * s, s, fonts.small);
                    track_hover(title, desc, fps_i, vram_i);
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return idx != prev;
                };
                auto toggle_row = [&](const char* id, const char* title, const char* desc, bool& val,
                                      const char* fps_i = "Low", const char* vram_i = "Low") {
                    if (!matches_search(title, desc)) return false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(title, desc, 54.0f * s, 28.0f * s, cx, cy, ny);
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    const bool chg = DrawCapsuleToggle(id, &val, s);
                    track_hover(title, desc, fps_i, vram_i);
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return chg;
                };
                auto int_row = [&](const char* id, const char* title, const char* desc, int& val, int lo, int hi) {
                    if (!matches_search(title, desc)) return false;
                    float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                    begin_row(title, desc, 168.0f * s, 38.0f * s, cx, cy, ny);
                    ImGui::SetCursorPos(ImVec2(cx, cy));
                    ImGui::PushFont(fonts.body);
                    ImGui::SetNextItemWidth(168.0f * s);
                    const bool chg = ImGui::InputInt(id, &val);
                    if (chg) val = std::clamp(val, lo, hi);
                    ImGui::PopFont();
                    track_hover(title, desc, "Varies", "Varies");
                    ImGui::SetCursorPos(ImVec2(0.0f, ny));
                    DrawHairlineDivider(row_w, s);
                    return chg;
                };

                const bool show_all_search = !search_low.empty();

                if (is_compat && (show_all_search || settings_sub == SettingsSubTab::kGraphics)) {
                    int con_profile_idx = (cfg.compat_console == "series-s") ? 0
                                        : ((cfg.compat_max_rt && cfg.compat_ray_reconstruction != "off") ? 2 : 1);
                    const char* cp_lbls[] = {"Series S", "Series X", "PS5 Pro"};
                    if (seg_row("s_cprof", "Console profile",
                                "Series S saves VRAM. Series X adds detail. PS5 Pro applies the high-end RT preset on Series X runtime.",
                                cp_lbls, 3, con_profile_idx, 330.0f, "Moderate", "6.2 - 8.9 GB")) {
                        lilith::LauncherConfig cand = cfg;
                        if (con_profile_idx == 0) cand.compat_console = "series-s";
                        else if (con_profile_idx == 1) {
                            cand.compat_console = "series-x";
                            cand.compat_max_rt = false;
                            cand.compat_full_reflections = false;
                        } else {
                            lilith::ApplyCompatibilityPreset(cand, "ps5-pro");
                        }
                        if (save_candidate(std::move(cand), con_profile_idx == 2 ? "Applied PS5 Pro preset" : "Console profile updated")) {
                            sync_editors_from_cfg();
                        }
                    }
                    seg_row("s_up", "Upscaling", "Game Default (TAAU), DLSS, FSR, or XeSS (BWCOMPAT_UPSCALER).", kUpLabels, 4, edit_up_idx, 400.0f, "High", "Moderate");
                    combo_row("##s_upm", "Upscaling mode", "Internal render scale preset (BWCOMPAT_UPSCALER_SCALE).", kUpModeLabels, 7, edit_up_mode_idx, 250.0f, "High", "Moderate");
                    combo_row("##s_dlssp", "DLSS model preset", "DLSS Super Resolution model preset A..M (BWCOMPAT_DLSS_PRESET).", kPresetLabels, 10, edit_dlss_preset_idx, 180.0f, "Moderate", "Low");
                    combo_row("##s_rrp", "RR preset", "DLSS Ray Reconstruction model preset A..M (BWCOMPAT_RR_PRESET).", kPresetLabels, 10, edit_rr_preset_idx, 180.0f, "Moderate", "Moderate");
                    combo_row("##s_i8", "DLSS INT8 mode", "Optional INT8 runtime package mode (BWCOMPAT_DLSS_INT8).", kInt8Labels, 7, edit_int8_idx, 220.0f, "Moderate", "Low");
                    seg_row("s_i8fg", "INT8 FG engine", "Frame generator used with DLSS INT8 (BWCOMPAT_DLSS_INT8_FG_ENGINE).", kInt8FgLabels, 2, edit_int8_fg_idx, 220.0f, "Low", "Low");
                    combo_row("##s_sh", "Sharpness", "Post-upscale sharpening amount (BWCOMPAT_SHARPENING).", kSharpLabels, 12, edit_sharp_idx, 180.0f, "None", "None");
                    seg_row("s_shp", "Sharpener", "AMD RCAS (anti-ringing) or CAS (contrast adaptive).", kSharpenerLabels, 2, edit_sharpener_idx, 220.0f, "None", "None");
                    seg_row("s_fg", "Frame generation", "Generated frames multiplier: Off, 2x, 3x, or 4x (BWCOMPAT_FRAME_GENERATION).", kFgLabels, 4, edit_fg_idx, 280.0f, "High", "+0.5 - 0.8 GB");
                    seg_row("s_fgi", "Frame generation type", "Select DLSS, FSR, or XeSS frame generation (BWCOMPAT_FRAME_GENERATOR).", kFgImplLabels, 4, edit_fg_impl_idx, 360.0f, "Moderate", "Low");
                    seg_row("s_rr", "Ray Reconstruction", "DLSS RT denoiser: Off, On, or Force On (BWCOMPAT_RR).", kRrLabels, 3, edit_rr_idx, 290.0f, "Moderate", "+0.4 GB");
                    toggle_row("s_mrt", "Max Ray Tracing", "Raw reflection rays for Ray Reconstruction (BWCOMPAT_RR_RAW_TITLE).", edit_max_rt, "High", "+0.7 GB");
                    seg_row("s_tex", "Texture detail", "Lower levels save VRAM on streamed textures (BWCOMPAT_TEXTURE_DETAIL).", kTexLabels, 3, edit_tex_idx, 360.0f, "Low", "-0.9 to -1.6 GB");
                    toggle_row("s_aniso", "16x Anisotropic Filtering", "Force crisp 16x anisotropic texture filtering (BWCOMPAT_ANISO_16).", edit_aniso, "Negligible", "Minimal");
                    toggle_row("s_frefl", "Full-Detail Reflections", "Trace RT reflections at full grid detail (BWCOMPAT_FULL_REFLECTIONS).", edit_full_refl, "Moderate", "+0.4 GB");
                    toggle_row("s_rtfar", "Far RT Reflections", "Include distant cars and pedestrians in RT reflections (BWCOMPAT_RT_FAR_OBJECTS).", edit_rt_far, "Moderate", "+0.3 GB");
                    toggle_row("s_slight", "Steady Indirect Light", "Keep more GI history across frames in Native mode (BWCOMPAT_STEADY_INDIRECT_LIGHT).", edit_steady_light, "Low", "Minimal");
                    combo_row("##s_draw", "Draw distance", "Scale object, grass, and LOD distances (BWCOMPAT_DRAW_SCALE).", kDrawLabels, 6, edit_draw_idx, 180.0f, "High", "Moderate");
                    combo_row("##s_crowd", "Pedestrian density", "Ambient pedestrian spawn density (BWCOMPAT_CROWD_DENSITY).", kDensLabels, 8, edit_crowd_idx, 180.0f, "Moderate", "Low");
                    combo_row("##s_traf", "Traffic density", "Road and parked vehicle spawn density (BWCOMPAT_TRAFFIC_DENSITY).", kDensLabels, 8, edit_traffic_idx, 180.0f, "Moderate", "Low");
                    seg_row("s_dof", "Depth of field", "Off disables depth-of-field blur (BWCOMPAT_DEPTH_OF_FIELD).", kTriLabels, 3, edit_dof_idx, 240.0f, "Low", "None");
                    seg_row("s_vig", "Vignette", "Off removes darkened screen corners (BWCOMPAT_VIGNETTE).", kTriLabels, 3, edit_vig_idx, 240.0f, "None", "None");
                    seg_row("s_avig", "Aim vignette", "Off removes vignette while aiming or driving fast (BWCOMPAT_AIM_VIGNETTE).", kTriLabels, 3, edit_aim_vig_idx, 240.0f, "None", "None");
                    seg_row("s_dedg", "Dark edges", "Off removes composite dark edge gradient (BWCOMPAT_DARK_EDGES).", kTriLabels, 3, edit_dark_edges_idx, 240.0f, "None", "None");
                    seg_row("s_haze", "Heat haze", "Off skips heat shimmer distortion (BWCOMPAT_HEAT_HAZE).", kTriLabels, 3, edit_haze_idx, 240.0f, "Low", "None");
                    combo_row("##s_yel", "Yellow filter", "Strength of the warm tint (BWCOMPAT_YELLOW_FILTER).", kYelLabels, 6, edit_yel_idx, 180.0f, "None", "None");
                    seg_row("s_fog", "Fog filter", "Native fog and smoke filter override (BWCOMPAT_FOG_FILTER).", kTriLabels, 3, edit_fog_idx, 240.0f, "Low", "None");
                    toggle_row("s_sfix", "Sharp shadows", "High-resolution sun and nighttime local shadows (BWCOMPAT_SHADOW_FIX).", edit_shadow_fix, "Moderate", "Low");
                    toggle_row("s_afol", "AMD foliage fix", "RDNA 2 foliage outline fix (BWCOMPAT_KILLS_GO_ON=all).", edit_amd_foliage, "Low", "None");
                    seg_row("s_r2sh", "RDNA2 shadow fix", "Bent cones and night shadows fix for RX 6000 GPUs.", kTriLabels, 3, edit_rdna2_shadow_idx, 240.0f, "Low", "None");
                }
                if (show_all_search || settings_sub == SettingsSubTab::kDisplay) {
                    if (is_compat) {
                        combo_row("##s_res", "Resolution", "Output window and backbuffer resolution (BWCOMPAT_RESOLUTION).", kResLabels, 7, edit_res_idx, 250.0f, "High", "+0.6 - 1.5 GB");
                        seg_row("s_disp", "Display mode", "Borderless fullscreen or movable window (BWCOMPAT_DISPLAY_MODE).", kDispLabels, 3, edit_disp_idx, 320.0f, "None", "None");
                        seg_row("s_vsync", "VSync", "Explicit presentation vertical sync (BWCOMPAT_VSYNC).", kVsyncLabels, 3, edit_vsync_idx, 240.0f, "Low", "None");
                        seg_row("s_tear", "Allow tearing", "Variable refresh / low-latency tearing (BWCOMPAT_NO_TEARING).", kTriLabels, 3, edit_tearing_idx, 240.0f, "None", "None");
                        int_row("##s_fcap", "Frame rate limit", "-1 leaves frame rate uncapped (BWCOMPAT_FRAME_RATE).", edit_frame_cap, -1, 1000);
                        seg_row("s_hdr", "HDR", "SDR, HDR10, or RenoDX HDR grading (BWCOMPAT_HDR).", kHdrLabels, 3, edit_hdr_idx, 340.0f, "Low", "Low");
                        int_row("##s_hdrpw", "HUD brightness", "0 uses default 150 nits (BWCOMPAT_HDR_PAPER_WHITE).", edit_hdr_pw, 0, 500);
                        int_row("##s_hdrpk", "Peak brightness", "0 uses auto; display peak nits (BWCOMPAT_HDR_PEAK_NITS).", edit_hdr_peak, 0, 4000);
                        toggle_row("s_uw", "Ultrawide", "Enable built-in ultrawide aspect ratio patch (BWCOMPAT_ULTRAWIDE).", edit_ultrawide, "Low", "Low");
                        seg_row("s_ref", "NVIDIA Reflex", "Low-latency mode: Auto, Off, On, or Boost (BWCOMPAT_REFLEX).", kReflexLabels, 4, edit_reflex_idx, 310.0f, "Low", "None");
                        toggle_row("s_pov", "Performance overlay", "Show in-game performance overlay at boot (BWCOMPAT_PERF_OVERLAY).", edit_perf_ov, "Negligible", "None");
                        toggle_row("s_hban", "Shader progress bar", "Hide compiling pipelines banner (BWCOMPAT_HIDE_PIPELINE_BANNER).", edit_hide_banner, "None", "None");
                    } else {
                        const char* bs[] = {"D3D12", "Vulkan"};
                        seg_row("s_gpu", "Core GPU Backend", "Select D3D12 or Vulkan for Blackwall Core.", bs, 2, edit_gpu_idx, 230.0f);
                        int_row("##s_fcap", "Frame rate limit", "-1 leaves frame rate uncapped (BLACKWALL_FCAP).", edit_frame_cap, -1, 1000);
                    }
                }
                if (is_compat && (show_all_search || settings_sub == SettingsSubTab::kControls)) {
                    seg_row("s_mnk", "Mouse & keyboard", "Off leaves input to controllers alone (BWCOMPAT_MNK).", kTriLabels, 3, edit_mnk_idx, 240.0f, "None", "None");
                    seg_row("s_hp", "Audio output", "Auto, Headphones, or Speakers spatial mode (BWCOMPAT_AUDIO_HEADPHONES).", kHpLabels, 3, edit_hp_idx, 330.0f, "None", "None");
                    seg_row("s_hap", "DualSense haptics", "Toggle DualSense haptic feedback (BWCOMPAT_DS_HAPTICS).", kTriLabels, 3, edit_haptics_idx, 240.0f, "None", "None");
                    seg_row("s_trg", "Adaptive triggers", "Toggle DualSense adaptive triggers (BWCOMPAT_DS_TRIGGERS).", kTriLabels, 3, edit_triggers_idx, 240.0f, "None", "None");
                    seg_row("s_tp", "DualSense touchpad", "Toggle DualSense touchpad input (BWCOMPAT_DS_TOUCHPAD).", kTriLabels, 3, edit_touchpad_idx, 240.0f, "None", "None");
                    combo_row("##s_dspk", "DualSense speaker", "What plays on the controller speaker (BWCOMPAT_DS_SPEAKER).", kSpeakerLabels, 4, edit_ds_speaker_idx, 220.0f, "None", "None");
                    seg_row("s_dsl", "DualSense lightbar", "Controller lightbar mode (BWCOMPAT_DS_LIGHTBAR).", kLedLabels, 3, edit_ds_lightbar_idx, 270.0f, "None", "None");
                    seg_row("s_dsf", "DualSense PS5 feel", "PS5-style rumble curve and R2 feel (BWCOMPAT_DS_PS5_FEEL).", kTriLabels, 3, edit_ds_feel_idx, 240.0f, "None", "None");
                    seg_row("s_xled", "Xbox controller LED", "Xbox controller LED mode (BWCOMPAT_XBOX_LED).", kLedLabels, 3, edit_xbox_led_idx, 270.0f, "None", "None");
                    seg_row("s_xtrg", "Xbox impulse triggers", "Off disables trigger motors only (BWCOMPAT_IMPULSE_TRIGGERS).", kTriLabels, 3, edit_xbox_trig_idx, 240.0f, "None", "None");
                }
                if (is_compat && (show_all_search || settings_sub == SettingsSubTab::kGame)) {
                    const char* rs[] = {"Auto", "Translated", "Native"};
                    seg_row("s_cr", "Compatibility Mode", "Auto, Translated (classic), or Native PC runtime (BWCOMPAT_ENGINE).", rs, 3, edit_compat_renderer_idx, 330.0f, "High", "Moderate");
                    combo_row("##s_lang", "Game language", "Override the game locale (BWCOMPAT_GAME_LANGUAGE).", kLangLabels, 14, edit_lang_idx, 230.0f, "None", "None");
                    seg_row("s_skipi", "Skip intro", "Skip startup logo videos (BWCOMPAT_SKIP_INTRO).", kTriLabels, 3, edit_skip_intro_idx, 240.0f, "None", "None");
                    seg_row("s_fasts", "Fast startup", "Enable faster title startup path (BWCOMPAT_FAST_STARTUP).", kTriLabels, 3, edit_fast_startup_idx, 240.0f, "None", "None");
                    toggle_row("s_fp", "First-person camera", "Start in first-person camera mode (BWCOMPAT_FIRST_PERSON).", edit_fp, "None", "None");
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
                            lilith::LauncherConfig cand = cfg;
                            cand.launcher_language = code;
                            save_candidate(std::move(cand), "Language updated");
                        }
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
                            show_engine_picker = false;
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
                        begin_row("Game folder", cfg.package_dir.empty() ? "No package selected yet." : cfg.package_dir.c_str(), 154.0f * s, 40.0f * s, cx, cy, ny);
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
                    if (matches_search("Engines", "Switch between Blackwall Core and Compatibility.")) {
                        float cx = 0.0f, cy = 0.0f, ny = 0.0f;
                        begin_row("Engines", is_compat ? "Active: Blackwall Compatibility" : "Active: Blackwall Core", 170.0f * s, 40.0f * s, cx, cy, ny);
                        ImGui::SetCursorPos(ImVec2(cx, cy));
                        if (DrawGhostPillButton("s_eng_jump", Tr("Switch Engine"), ImVec2(170.0f * s, 40.0f * s), false, s, fonts.small)) {
                            active_tab = TopTab::kEngines;
                        }
                        ImGui::SetCursorPos(ImVec2(0.0f, ny));
                        DrawHairlineDivider(row_w, s);
                    }
                }
                if (show_all_search || settings_sub == SettingsSubTab::kAdvanced) {
                    int_row("##s_pw", "Pipeline workers", "0 chooses an automatic thread count.", edit_pipeline_workers, 0, 128);
                    if (is_compat) {
                        seg_row("s_async", "Async compute", "Run compute work asynchronously where supported (BWCOMPAT_ASYNC_COMPUTE).", kTriLabels, 3, edit_async_idx, 240.0f, "Moderate", "None");
                        toggle_row("s_lp", "Large pages", "Request OS large pages for guest memory (BWCOMPAT_LARGE_PAGES).", edit_large_pages, "Low", "None");
                        int_row("##s_cachegb", "Shader cache limit (GB)", "0 disables limit (BWCOMPAT_CACHE_MAX_GB).", edit_cache_gb, 0, 200);
                        int_row("##s_strb", "Stream budget (MB)", "0 uses console default (--stream-budget).", edit_stream_mb, 0, 65536);
                        int_row("##s_cardb", "Card budget (MB)", "0 uses system VRAM (--card-budget).", edit_card_mb, 0, 65536);
                        int_row("##s_kmips", "Kept mips (MB)", "0 uses runtime default (BWCOMPAT_KEPT_MIPS_MB).", edit_kept_mips, 0, 16384);
                        int_row("##s_dsgb", "DirectStorage cache (GB)", "0 uses default (BWCOMPAT_DSTORAGE_CACHE_GB).", edit_dstorage_gb, 0, 200);
                    } else {
                        toggle_row("s_sm", "Safe Mode", "Launch with conservative runtime settings.", cfg.safe_mode);
                        toggle_row("s_asr", "Auto-Retry Safe Mode", "Automatically retry once in Safe Mode after a crash exit.", cfg.auto_safe_mode_retry);
                    }
                }

                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();

                // Right live Inspector panel (VRAM meter + hovered option details + View changes + Reset + Save).
                ImGui::SetCursorScreenPos(ImVec2(cols_start.x + left_w + 28.0f * s, cols_start.y));
                ImGui::BeginGroup();

                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141DFFU, 0.92f));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
                ImGui::BeginChild("VramCard", ImVec2(right_w, 72.0f * s), ImGuiChildFlags_Borders);
                {
                    const ImVec2 vc0 = ImGui::GetWindowPos();
                    ImDrawList* vdl = ImGui::GetWindowDrawList();
                    ImGui::PushFont(fonts.small);
                    vdl->AddText(ImVec2(vc0.x + 18.0f * s, vc0.y + 14.0f * s), Col(kColWhite), Tr("VRAM"));
                    char vtxt[64];
                    const double cap_gb = total_vram > 1.0 ? total_vram : 12.0;
                    std::snprintf(vtxt, sizeof(vtxt), "%.1f / %.1f GB", est_vram, cap_gb);
                    const ImVec2 vsz = ImGui::CalcTextSize(vtxt);
                    vdl->AddText(ImVec2(vc0.x + right_w - 18.0f * s - vsz.x, vc0.y + 14.0f * s),
                                 Col(over_vram ? kColWarn : kColTextSub), vtxt);
                    ImGui::PopFont();
                    const float bar_x = vc0.x + 18.0f * s;
                    const float bar_w = right_w - 36.0f * s;
                    const float bar_y = vc0.y + 44.0f * s;
                    vdl->AddRectFilled(ImVec2(bar_x, bar_y), ImVec2(bar_x + bar_w, bar_y + 8.0f * s), Col(0xFFFFFF18U), 4.0f * s);
                    const float fill_frac = std::clamp(static_cast<float>(est_vram / cap_gb), 0.05f, 1.0f);
                    vdl->AddRectFilled(ImVec2(bar_x, bar_y), ImVec2(bar_x + bar_w * fill_frac, bar_y + 8.0f * s),
                                       Col(over_vram ? kColWarn : kColCrimsonHot), 4.0f * s);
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
                    lilith::LauncherConfig cand = cfg;
                    lilith::ApplyCompatibilityPreset(cand, "default");
                    if (save_candidate(std::move(cand), "Reset to default")) sync_editors_from_cfg();
                }
                if (show_changes_popup) {
                    ImGui::OpenPopup("changes_modal");
                    show_changes_popup = false;
                }
                if (ImGui::BeginPopup("changes_modal")) {
                    ImGui::PushFont(fonts.body_bold);
                    ImGui::TextColored(Rgba(kColWhite), "%s (%d)", Tr("View changes"), changed_n);
                    ImGui::PopFont();
                    ImGui::Separator();
                    ImGui::PushFont(fonts.small);
                    ImGui::Text("%s: %s  |  %s: %s  |  %s: %s",
                                Tr("Console"), cfg.compat_console.c_str(),
                                Tr("Mode"), tr_renderer_label(cfg.compat_renderer),
                                Tr("Resolution"), cfg.compat_resolution == "auto" ? Tr("Auto") : cfg.compat_resolution.c_str());
                    ImGui::Text("%s: %s (%s)  |  DLSS: %s",
                                Tr("Upscaling"), tr_upscaler_label(cfg.compat_upscaler).c_str(),
                                tr_upscaler_mode_label(cfg.compat_upscaler_mode).c_str(),
                                cfg.compat_dlss_preset.c_str());
                    ImGui::Text("FG: %s  |  RR: %s  |  Max RT: %s",
                                cfg.compat_frame_generation == "off" ? Tr("Off") : cfg.compat_frame_generation.c_str(),
                                cfg.compat_ray_reconstruction == "off" ? Tr("Off") : (cfg.compat_ray_reconstruction == "force on" ? Tr("Force On") : Tr("On")),
                                cfg.compat_max_rt ? Tr("On") : Tr("Off"));
                    ImGui::Text("HDR: %s  |  %s: %d",
                                cfg.compat_hdr == "off" ? Tr("Off") : cfg.compat_hdr.c_str(),
                                Tr("Frame rate limit"), cfg.frame_cap);
                    ImGui::PopFont();
                    ImGui::EndPopup();
                }

                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                ImGui::BeginDisabled(is_running);
                if (DrawBigPlayButton("s_apply", Tr("Save"), ImVec2(right_w, 46.0f * s), false, fonts.body_bold, s, true, false)) {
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
                    cand.save_root = edit_save_root;

                    cand.compat_resolution = kResVals[std::clamp(edit_res_idx, 0, 6)];
                    cand.compat_display_mode = kDispVals[std::clamp(edit_disp_idx, 0, 2)];
                    cand.compat_vsync = kVsyncVals[std::clamp(edit_vsync_idx, 0, 2)];
                    cand.compat_allow_tearing = kTriVals[std::clamp(edit_tearing_idx, 0, 2)];
                    cand.compat_hdr = kHdrVals[std::clamp(edit_hdr_idx, 0, 2)];
                    cand.compat_hdr_paper_white = std::clamp(edit_hdr_pw, 0, 500);
                    cand.compat_hdr_peak_nits = std::clamp(edit_hdr_peak, 0, 4000);
                    cand.compat_ultrawide = edit_ultrawide;
                    cand.compat_skip_intro = kTriVals[std::clamp(edit_skip_intro_idx, 0, 2)];
                    cand.compat_fast_startup = kTriVals[std::clamp(edit_fast_startup_idx, 0, 2)];
                    cand.compat_hide_pipeline_banner = edit_hide_banner;
                    cand.compat_perf_overlay = edit_perf_ov;
                    cand.compat_game_language = kLangVals[std::clamp(edit_lang_idx, 0, 13)];

                    cand.compat_upscaler = kUpVals[std::clamp(edit_up_idx, 0, 3)];
                    cand.compat_upscaler_mode = kUpModeVals[std::clamp(edit_up_mode_idx, 0, 6)];
                    cand.compat_dlss_preset = kPresetVals[std::clamp(edit_dlss_preset_idx, 0, 9)];
                    cand.compat_rr_preset = kPresetVals[std::clamp(edit_rr_preset_idx, 0, 9)];
                    cand.compat_dlss_int8 = kInt8Vals[std::clamp(edit_int8_idx, 0, 6)];
                    cand.compat_dlss_int8_fg_engine = kInt8FgVals[std::clamp(edit_int8_fg_idx, 0, 1)];
                    cand.compat_sharpening = kSharpVals[std::clamp(edit_sharp_idx, 0, 11)];
                    cand.compat_sharpener = kSharpenerVals[std::clamp(edit_sharpener_idx, 0, 1)];
                    cand.compat_frame_generation = kFgVals[std::clamp(edit_fg_idx, 0, 3)];
                    cand.compat_frame_generator = kFgImplVals[std::clamp(edit_fg_impl_idx, 0, 3)];
                    cand.compat_reflex = kReflexVals[std::clamp(edit_reflex_idx, 0, 3)];
                    cand.compat_ray_reconstruction = kRrVals[std::clamp(edit_rr_idx, 0, 2)];
                    cand.compat_max_rt = edit_max_rt;

                    cand.compat_texture_detail = kTexVals[std::clamp(edit_tex_idx, 0, 2)];
                    cand.compat_aniso_16 = edit_aniso;
                    cand.compat_full_reflections = edit_full_refl;
                    cand.compat_draw_scale = kDrawVals[std::clamp(edit_draw_idx, 0, 5)];
                    cand.compat_crowd_density = kDensVals[std::clamp(edit_crowd_idx, 0, 7)];
                    cand.compat_traffic_density = kDensVals[std::clamp(edit_traffic_idx, 0, 7)];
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
                    cand.compat_rdna2_shadow_fix = kTriVals[std::clamp(edit_rdna2_shadow_idx, 0, 2)];
                    cand.compat_fog_filter = kTriVals[std::clamp(edit_fog_idx, 0, 2)];
                    cand.compat_steady_light = edit_steady_light;
                    cand.compat_rt_far_objects = edit_rt_far;
                    cand.compat_first_person = edit_fp;

                    cand.compat_async_compute = kTriVals[std::clamp(edit_async_idx, 0, 2)];
                    cand.compat_large_pages = edit_large_pages;
                    cand.compat_cache_max_gb = std::clamp(edit_cache_gb, 0, 200);
                    cand.compat_stream_budget_mb = std::clamp(edit_stream_mb, 0, 65536);
                    cand.compat_card_budget_mb = std::clamp(edit_card_mb, 0, 65536);
                    cand.compat_kept_mips_mb = std::clamp(edit_kept_mips, 0, 16384);
                    cand.compat_dstorage_cache_gb = std::clamp(edit_dstorage_gb, 0, 200);
                    cand.compat_audio_headphones = kHpVals[std::clamp(edit_hp_idx, 0, 2)];
                    cand.compat_mnk = kTriVals[std::clamp(edit_mnk_idx, 0, 2)];
                    cand.compat_ds_haptics = kTriVals[std::clamp(edit_haptics_idx, 0, 2)];
                    cand.compat_ds_triggers = kTriVals[std::clamp(edit_triggers_idx, 0, 2)];
                    cand.compat_ds_touchpad = kTriVals[std::clamp(edit_touchpad_idx, 0, 2)];
                    cand.compat_ds_speaker = kSpeakerVals[std::clamp(edit_ds_speaker_idx, 0, 3)];
                    cand.compat_ds_lightbar = kLedVals[std::clamp(edit_ds_lightbar_idx, 0, 2)];
                    cand.compat_ds_ps5_feel = kTriVals[std::clamp(edit_ds_feel_idx, 0, 2)];
                    cand.compat_xbox_led = kLedVals[std::clamp(edit_xbox_led_idx, 0, 2)];
                    cand.compat_xbox_triggers = kTriVals[std::clamp(edit_xbox_trig_idx, 0, 2)];
                    cand.compat_achievements = kTriVals[std::clamp(edit_ach_idx, 0, 2)];
                    cand.compat_achievement_toasts = kTriVals[std::clamp(edit_ach_toast_idx, 0, 2)];

                    save_candidate(std::move(cand), "Settings saved");
                }
                ImGui::EndDisabled();
                ImGui::EndGroup();
            } else if (active_tab == TopTab::kSaves) {
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Saves"));
                ImGui::PopFont();
                const std::filesystem::path saves_dir = is_compat
                    ? (profile_dir / "data")
                    : (cfg.save_root.empty() ? (profile_dir / "saves") : std::filesystem::path(cfg.save_root));
                const std::filesystem::path backups_dir = profile_dir / "save-backups";
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(kColTextMuted), "%s (%s): %s",
                                   Tr("Isolated save folder"),
                                   is_compat ? "Blackwall Compatibility" : "Blackwall Core",
                                   saves_dir.string().c_str());
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                if (DrawGhostPillButton("sv_open", Tr("Open Saves Folder"), ImVec2(224.0f * s, 40.0f * s), false, s, fonts.small)) {
                    OpenDirectoryInExplorer(saves_dir);
                }
                ImGui::SameLine(0.0f, 10.0f * s);
                if (DrawGhostPillButton("sv_bkp", Tr("Backup Saves Now"), ImVec2(224.0f * s, 40.0f * s), true, s, fonts.small)) {
                    std::filesystem::path out_bkp;
                    std::string berr;
                    if (BackupSavesFolder(saves_dir, backups_dir, out_bkp, berr)) {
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
                ImGui::SameLine(0.0f, 10.0f * s);
                if (DrawGhostPillButton("sv_imp", Tr("Import Saves & Profiles..."), ImVec2(264.0f * s, 40.0f * s), false, s, fonts.small)) {
                    SDL_ShowOpenFolderDialog(OnFolderDialogResult, &import_dialog, window, nullptr, false);
                }
                if (!saves_status_text.empty()) {
                    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
                    ImGui::PushFont(fonts.small);
                    ImGui::TextColored(Rgba(saves_status_col), "%s", saves_status_text.c_str());
                    ImGui::PopFont();
                }
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU, 0.94f));
                ImGui::BeginChild("SavesList", ImVec2(cw, ch - 196.0f * s), ImGuiChildFlags_Borders);
                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                const auto items = ListDirectoryEntriesSummary(saves_dir, 60);
                if (items.empty()) {
                    ImGui::SetCursorPos(ImVec2(22.0f * s, 22.0f * s));
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("No save files found in this profile folder yet."));
                    ImGui::PopFont();
                } else {
                    ImGui::PushFont(fonts.mono);
                    for (const auto& it : items) {
                        ImGui::SetCursorPosX(18.0f * s);
                        ImGui::TextColored(Rgba(it.is_dir ? kColInfo : kColWhite), "%s %s",
                                           it.is_dir ? "[DIR]" : "[FILE]", it.name.c_str());
                        if (!it.is_dir) {
                            ImGui::SameLine(cw - 140.0f * s);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", FormatBytesShort(it.bytes).c_str());
                        }
                    }
                    ImGui::PopFont();
                }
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
                ImGui::Dummy(ImVec2(0.0f, 14.0f * s));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU, 0.94f));
                ImGui::BeginChild("ModsList", ImVec2(cw, ch - 196.0f * s), ImGuiChildFlags_Borders);
                ImGui::Dummy(ImVec2(0.0f, 12.0f * s));
                const auto mods = ListDirectoryEntriesSummary(active_mods_dir, 60);
                if (mods.empty()) {
                    ImGui::SetCursorPos(ImVec2(22.0f * s, 22.0f * s));
                    ImGui::PushFont(fonts.body);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s: %s", Tr("No mods found in"), active_mods_dir.string().c_str());
                    ImGui::PopFont();
                } else {
                    ImGui::PushFont(fonts.mono);
                    for (const auto& m : mods) {
                        ImGui::SetCursorPosX(18.0f * s);
                        ImGui::TextColored(Rgba(m.is_dir ? kColOk : kColWhite), "%s %s",
                                           m.is_dir ? "[MOD]" : "[FILE]", m.name.c_str());
                        if (!m.is_dir) {
                            ImGui::SameLine(cw - 140.0f * s);
                            ImGui::TextColored(Rgba(kColTextMuted), "%s", FormatBytesShort(m.bytes).c_str());
                        }
                    }
                    ImGui::PopFont();
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();
            } else if (active_tab == TopTab::kEngines) {
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Engines"));
                ImGui::PopFont();
                ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                   Tr("Switch between Blackwall Core and Blackwall Compatibility. Saves, shader cache, and logs stay isolated per engine."));
                ImGui::Dummy(ImVec2(0.0f, 20.0f * s));

                const float gap = 22.0f * s;
                const float ecw = (cw - gap) * 0.5f;
                const float ech = 286.0f * s;
                auto ecard = [&](int idx, const char* title, const char* sub, const char* desc, const char* exe_name) {
                    const bool active = (cfg.engine == (idx == 1 ? "compatibility" : "blackwall"));
                    const bool installed = !DiscoverSiblingRunner(argc > 0 ? argv[0] : nullptr,
                                                                  idx == 1 ? "compatibility" : "blackwall").empty();
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(active ? 0x1D1014FFU : 0x14141BFFU, 0.94f));
                    ImGui::PushStyleColor(ImGuiCol_Border, Rgba(active ? kColCrimson : 0xFFFFFF18U, active ? 0.80f : 1.0f));
                    ImGui::BeginChild(idx == 0 ? "ec_bw" : "ec_cp", ImVec2(ecw, ech), ImGuiChildFlags_Borders);
                    ImDrawList* cdl = ImGui::GetWindowDrawList();
                    const ImVec2 cp = ImGui::GetWindowPos();
                    DrawChip(cdl, ImVec2(cp.x + 24.0f * s, cp.y + 22.0f * s),
                             active ? Tr("ACTIVE") : sub, active ? kColCrimsonHot : kColInfo, fonts.small, s);
                    const char* inst_txt = installed ? Tr("INSTALLED") : Tr("MISSING");
                    ImGui::PushFont(fonts.small);
                    const float inst_w = ImGui::CalcTextSize(inst_txt).x + 20.0f * s;
                    ImGui::PopFont();
                    DrawChip(cdl, ImVec2(cp.x + ecw - 24.0f * s - inst_w, cp.y + 22.0f * s),
                             inst_txt, installed ? kColOk : kColWarn, fonts.small, s);

                    ImGui::SetCursorPos(ImVec2(24.0f * s, 68.0f * s));
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(kColWhite), "%s", title);
                    ImGui::PopFont();
                    ImGui::SetCursorPos(ImVec2(24.0f * s, 106.0f * s));
                    ImGui::PushTextWrapPos(ecw - 24.0f * s);
                    ImGui::TextColored(Rgba(kColTextSub), "%s", desc);
                    ImGui::PopTextWrapPos();
                    ImGui::SetCursorPos(ImVec2(24.0f * s, ech - 62.0f * s));
                    ImGui::BeginDisabled(is_running);
                    if (active) {
                        DrawGhostPillButton(idx == 0 ? "ec_act0" : "ec_act1", Tr("Selected"),
                                            ImVec2(152.0f * s, 42.0f * s), true, s, fonts.small);
                    } else if (DrawBigPlayButton(idx == 0 ? "ec_use0" : "ec_use1", Tr("Use Engine"),
                                                 ImVec2(176.0f * s, 42.0f * s), false, fonts.small, s, false, false)) {
                        apply_engine(idx);
                    }
                    ImGui::EndDisabled();
                    ImGui::PushFont(fonts.mono);
                    const float ex_w = ImGui::CalcTextSize(exe_name).x;
                    cdl->AddText(ImVec2(cp.x + ecw - 24.0f * s - ex_w, cp.y + ech - 49.0f * s), Col(kColTextMuted), exe_name);
                    ImGui::PopFont();
                    ImGui::EndChild();
                    ImGui::PopStyleColor(2);
                };

                ecard(0, "Blackwall Core", Tr("PRIMARY"),
                      Tr("Original C++20 title runner with D3D12 / Vulkan backends, doctor diagnostics, and pipeline warm-up."),
                      "blackwall.exe");
                ImGui::SameLine(0.0f, gap);
                ecard(1, "Blackwall Compatibility", Tr("SECOND ENGINE"),
                      Tr("Windows D3D12 compatibility runtime with translated and native paths, F1 overlay, and isolated shader cache."),
                      "bwcompat.exe");

                ImGui::Dummy(ImVec2(0.0f, 22.0f * s));
                DrawHairlineDivider(cw, s);
                ImGui::PushFont(fonts.mono);
                ImGui::TextColored(Rgba(kColTextMuted), "%s: %s", Tr("Active profile folder"), profile_dir.string().c_str());
                ImGui::TextColored(Rgba(kColTextMuted), "%s: %s", Tr("Active runner binary"),
                                   cfg.runner_path.empty() ? Tr("(not found)") : cfg.runner_path.c_str());
                ImGui::PopFont();
            } else if (active_tab == TopTab::kSystem) {
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("System"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
                const char* ssubs[] = {Tr("Health"), Tr("Console")};
                sys_sub = static_cast<SystemSubTab>(DrawSegmentedControl("sys_sub", ssubs, 2, static_cast<int>(sys_sub),
                                                                         280.0f * s, 42.0f * s, s, fonts.body_bold));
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
                    hrow(Tr("GPU Adapter"), gpu_label + (gpu_vram.empty() ? "" : ("  (" + gpu_vram + ")")), kColTextSub);
                    hrow(Tr("Host Check"), doc_ready ? (doc_pass ? Tr("PASS") : Tr("WARN")) : Tr("Running..."), doc_pass ? kColOk : kColWarn);
                    hrow(Tr("Game folder"), pkg_ok ? cfg.package_dir : Tr("Not selected"), pkg_ok ? kColOk : kColWarn);
                    hrow(Tr("Runner Binary"), runner_ok ? cfg.runner_path : Tr("MISSING"), runner_ok ? kColOk : kColFail);
                    hrow(Tr("Profile Isolation"), profile_dir.filename().string(), kColInfo);

                    ImGui::SetCursorPos(ImVec2(hw + 30.0f * s, 124.0f * s));
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                    ImGui::BeginChild("HelpBox", ImVec2(336.0f * s, 304.0f * s), ImGuiChildFlags_Borders);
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
                    ImGui::EndGroup();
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
            } else {
                // Tools tab
                ImGui::PushFont(fonts.page);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Tools"));
                ImGui::PopFont();
                ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("Shader preparation, folders, and resolved command preview."));
                ImGui::Dummy(ImVec2(0.0f, 18.0f * s));

                const float gap = 20.0f * s;
                const float tw = (cw - gap) * 0.5f;
                const float th = 172.0f * s;
                auto tcard = [&](const char* cid, const char* title, const char* desc, const char* btn, auto fn) {
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                    ImGui::BeginChild(cid, ImVec2(tw, th), ImGuiChildFlags_Borders);
                    ImGui::SetCursorPos(ImVec2(22.0f * s, 18.0f * s));
                    ImGui::BeginGroup();
                    ImGui::PushFont(fonts.title);
                    ImGui::TextColored(Rgba(kColWhite), "%s", title);
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                    ImGui::PushTextWrapPos(tw - 24.0f * s);
                    ImGui::TextColored(Rgba(kColTextMuted), "%s", desc);
                    ImGui::PopTextWrapPos();
                    ImGui::SetCursorPos(ImVec2(22.0f * s, th - 58.0f * s));
                    if (DrawGhostPillButton(cid, btn, ImVec2(210.0f * s, 40.0f * s), false, s, fonts.small)) fn();
                    ImGui::EndGroup();
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                };

                ImGui::BeginDisabled(is_running);
                tcard("t_warm", Tr("Prepare Shaders"), Tr("Pre-compile shaders and pipelines for the active engine."), Tr("Run Warm-up"), [&]() {
                    StartWarmup(cfg, child_runner, log_buffer, active_run_is_play,
                                progress_fraction, progress_label, inline_error_banner, active_tab, sys_sub);
                });
                ImGui::EndDisabled();
                ImGui::SameLine(0.0f, gap);
                tcard("t_prof", Tr("Profile folder"), Tr("Open isolated saves, shader cache, and data for this engine."), Tr("Open Profile"), [&]() {
                    OpenDirectoryInExplorer(profile_dir);
                });

                ImGui::Dummy(ImVec2(0.0f, gap));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x14141CFFU, 0.90f));
                ImGui::BeginChild("t_import", ImVec2(cw, 152.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(22.0f * s, 18.0f * s));
                ImGui::BeginGroup();
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Rgba(kColWhite), "%s", Tr("Import Profiles & Configuration"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
                ImGui::PushFont(fonts.small);
                if (!import_status_text.empty()) {
                    ImGui::TextColored(Rgba(import_status_col), "%s", import_status_text.c_str());
                } else {
                    ImGui::TextColored(Rgba(kColTextMuted), "%s",
                                       Tr("Import settings.ini, menu_style.ini, JSON configs, named profiles, and save files from another launcher folder (read-only copy)."));
                }
                ImGui::PopFont();
                ImGui::SetCursorPos(ImVec2(22.0f * s, 92.0f * s));
                if (DrawGhostPillButton("t_imp_btn", Tr("Choose Source Folder..."), ImVec2(276.0f * s, 40.0f * s), false, s, fonts.small)) {
                    SDL_ShowOpenFolderDialog(OnFolderDialogResult, &import_dialog, window, nullptr, false);
                }
                ImGui::EndGroup();
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::Dummy(ImVec2(0.0f, gap));
                const std::filesystem::path logs_dir = std::filesystem::path(cfg.data_root) / "logs";
                const lilith::StageCommand prev = lilith::BuildStageCommand(lilith::LaunchStage::kPlay, cfg, {}, false, logs_dir);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Rgba(0x09090DFFU, 0.94f));
                ImGui::BeginChild("t_cmd", ImVec2(cw, 152.0f * s), ImGuiChildFlags_Borders);
                ImGui::SetCursorPos(ImVec2(22.0f * s, 18.0f * s));
                ImGui::BeginGroup();
                ImGui::PushFont(fonts.small);
                ImGui::TextColored(Rgba(kColTextMuted), "%s", Tr("RESOLVED PLAY COMMAND"));
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
                ImGui::PushFont(fonts.mono);
                ImGui::PushTextWrapPos(cw - 24.0f * s);
                ImGui::TextColored(Rgba(kColWhite), "%s", prev.command_line.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopFont();
                ImGui::SetCursorPos(ImVec2(22.0f * s, 94.0f * s));
                if (DrawGhostPillButton("t_copy", Tr("Copy Command"), ImVec2(198.0f * s, 40.0f * s), false, s, fonts.small)) {
                    SDL_SetClipboardText(prev.command_line.c_str());
                    show_toast(Tr("Command copied"), kColInfo);
                }
                ImGui::EndGroup();
                ImGui::EndChild();
                ImGui::PopStyleColor();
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
            if (ImGui::Button(Tr("Check for updates"))) {
                SDL_OpenURL("https://github.com/Blackwall-xs/blackwall-lilith/releases");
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

        ImGui::End();
        ImGui::Render();

        SDL_SetRenderDrawColorFloat(renderer, clear_rgba[0], clear_rgba[1], clear_rgba[2], clear_rgba[3]);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }

    if (doctor_thread.joinable()) doctor_thread.join();
    if (win_events_thread.joinable()) win_events_thread.join();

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
