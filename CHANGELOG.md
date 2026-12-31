# Changelog

## 0.0.2 - 2026-12-31

### Added

- Mod marketplace, recommended mods, mod packs, readme viewer, per-mod updates and selective mod import.
- Signed update manifests, update channels, rollback and lock retries.
- Shader warm-up controls and progress, benchmark profile/preset matrix, System "Check my PC" self-test and pre-flight checklist.
- Compatibility resolution presets now include `3840x1200`, plus custom `WxH` resolutions in 640..7680 x 360..4320.
- Display monitor selector (`compat_display`, auto or 1..16) and in-game display selection via `BWCOMPAT_DISPLAY`.
- HUD placement, F10 style, Neural Rendering style, Neural Rendering preset and 25-100% scale (default 70%), playtime visibility toggle and PS5 Pro ray tracing profile.
- Windows release zip bundles the Blackwall Compatibility runtime (`bwcompat.exe`) beside `lilith-launcher.exe`, so a fresh download can play without a separate runtime download.
- Windows release zip bundles the AMD FidelityFX runtime (`fsr/`) and its license.
- Windows release zip bundles the full Blackwall Compatibility runtime: `bwcompat.exe` with the native renderer embedded, compiled `shader-replace/`, `native/` (`bwcompat-native.exe`, `bwcompat_native.dll`, `D3D12/D3D12Core.dll`), `scripts/get-runtimes.ps1`, `licenses/`, `ATTRIBUTION.md`, `CREDITS.md` and `RUNTIME-CHANGELOG.md`.

### Changed

- Removed the Blackwall Core engine choice until it is playable; the launcher opens on Blackwall Compatibility.
- F10 settings menu is keyboard-only: mouse clicks, hover, wheel and FOV drag were removed to stop mouse conflicts with the game and TrueKeys.
- Compatibility settings sync now writes new keys into an existing `settings.ini` without the Windows file-lock error.
- Compatibility F10 crowd/traffic density and draw scale values round-trip with the launcher (40%, 65%, draw 20-150%).
- A game exit with code 0 no longer writes the false "still held by Windows" note.

### Fixed

- Launcher no longer resets F10 density and draw values to `auto`.
- Ported Blackwall Compatibility 1.0.0 improvements and fixed the `antilag2` setting in the F10 menu.
