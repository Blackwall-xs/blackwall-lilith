# Lilith

Lilith is the cross-platform desktop launcher for the Blackwall project, built with C++20, SDL3, and Dear ImGui.

It drives **Blackwall Compatibility** (`bwcompat.exe`) from a single frameless interface with isolated profile directories, pre-flight diagnostics, shader warmup, and launch-plan inspection. Blackwall Core is still work in progress and unplayable, so it is not selectable in the launcher yet.

## Repositories

- [Blackwall-xs/blackwall-core](https://github.com/Blackwall-xs/blackwall-core): Core title runner, HLE shims, and tests.
- [Blackwall-xs/blackwall-compatibility](https://github.com/Blackwall-xs/blackwall-compatibility): Blackwall Compatibility runtime (`bwcompat.exe`).
- [Blackwall-xs/blackwall-lilith](https://github.com/Blackwall-xs/blackwall-lilith): This desktop launcher (`lilith-launcher.exe`).

## Features

- Opens maximized by default with a frameless header and floating minimize, maximize/restore, and close controls.
- Opens straight to the Blackwall Compatibility view; no engine chooser while Blackwall Core is unfinished.
- Views (`Play`, `Settings`, `Saves`, `Mods`, `Multiplayer`, `Shaders`, `Benchmark`, `System`) with a docked launch bar on secondary tabs.
- Compatibility Settings tabs: Graphics, Display, Controls, Game, Launcher, and Advanced.
- Compatibility engine selection (`--engine compatibility`) that automatically discovers the sibling `bwcompat.exe` binary.
- Renderer selector for Compatibility (`--compat-renderer auto|translated|native`) and explicit binary override (`--compat-exe`).
- Environment mapping and isolated config/profile folders for each engine.
- Dry-run inspection (`--print-plan`, `--dry-run`) and diagnostic bundle export with secret redaction.

## Versioning

The current version in `VERSION` is `0.0.2`. Releases are published from this repository (`Blackwall-xs/blackwall-lilith`), separate from `Blackwall-xs/blackwall-core`. Patch releases follow `0.0.2` through `0.0.9`, then `0.1.0`.

## Build

Requirements: CMake 3.20+, a C++20 compiler (MSVC on Windows or GCC/Clang on Linux), and Git (or preinstalled SDL3 3.2+ and Dear ImGui).

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target lilith test_lilith_scaffold
ctest --test-dir build --output-on-failure
```

To build only the library and unit tests without fetching SDL3 or Dear ImGui, pass `-DLILITH_BUILD_GUI=OFF`.

## Bundled Windows runtime

The Windows release archive ships everything needed beside `lilith-launcher.exe`: the Blackwall Compatibility runtime (`bwcompat.exe`) with the native renderer binaries embedded, the compiled shader replacements in `shader-replace/`, the native renderer builder in `native/` (`bwcompat-native.exe`, `bwcompat_native.dll` and `D3D12/D3D12Core.dll`), `scripts/get-runtimes.ps1` to fetch and verify the official runtimes, third-party licences in `licenses/`, `ATTRIBUTION.md`, `CREDITS.md`, and AMD's FidelityFX SDK v2.4.0 runtime DLLs in `fsr/`. The launcher discovers the sibling `bwcompat.exe` automatically when `runner_path` is empty. The game package itself is not included.

## Bundled Windows FSR runtime

The Windows release archive ships AMD's FidelityFX SDK v2.4.0 runtime DLLs (`amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll`, `amd_fidelityfx_framegeneration_dx12.dll`) in `fsr/` beside `lilith-launcher.exe`, together with AMD's license at `fsr/amd-fidelityfx-license.md`. When the FSR runtime folder setting is empty the launcher finds this `fsr/` folder automatically, so FSR upscaling and frame generation work without a manual path.

For a source build or local play folder, fetch the same signed files from AMD's official FidelityFX SDK repository (each verified against its pinned SHA-256):

```powershell
pwsh scripts/fetch-amd-fidelityfx.ps1 -Destination "<launcher-folder>/fsr"
```

## Usage

```powershell
lilith-launcher.exe --version
lilith-launcher.exe --help
lilith-launcher.exe --print-plan --engine blackwall --stage play
lilith-launcher.exe --print-plan --engine compatibility --stage warmup
```

## License

GPL-3.0-or-later. See [LICENSE](LICENSE). The bundled AMD FidelityFX runtime files are distributed under AMD's FidelityFX license, kept with them in `fsr/amd-fidelityfx-license.md`.
