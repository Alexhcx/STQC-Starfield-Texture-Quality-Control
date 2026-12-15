# STQC — Starfield Texture Quality Control

![Starfield](https://img.shields.io/badge/Starfield-1.16.244-blue)
![SFSE](https://img.shields.io/badge/SFSE-C%2B%2B23-orange)
![Plugin](https://img.shields.io/badge/Plugin-ESL%20Flagged-brightgreen)
![License](https://img.shields.io/badge/License-GPLv3-blue.svg)

## Table of Contents

- [What is STQC?](#what-is-stqc)
- [Key Features](#key-features)
- [Gameplay Options Explained](#gameplay-options-explained)
- [Advanced STQC.ini Settings](#advanced-stqcini-settings)
- [Compatibility](#compatibility)
- [Requirements](#requirements)
- [Installation](#installation)
- [Building from source](#building-from-source)
- [Feedback & Testing Across GPUs](#feedback--testing-across-gpus)
- [Credits](#credits)
- [License & Source Code](#license--source-code)

---

## What is STQC?

Starfield does not include a real **Texture Quality** setting in its Display menu. Instead, the engine relies on a dynamic texture streamer (`ScreenSizeBasedLOD`) that automatically shifts mipmap levels behind the scenes — which often leads to two opposite problems:

- **On 6–8 GB VRAM GPUs:** The game can oversubscribe the DXGI VRAM budget (especially in dense cities like New Atlantis or when opening Pause/Inventory menus), causing Windows DX12/WDDM to silently page active render targets into System RAM over PCIe — resulting in severe stuttering or the infamous **100% GPU / 1 FPS menu lock**.
- **On 10–16 GB+ VRAM GPUs (or players who want sharper visuals):** The vanilla streamer can feel overly conservative (`34 MB/cycle` streaming speed and aggressive mip degradation).

**STQC (Starfield Texture Quality Control)** solves this by giving you live, bidirectional control over Starfield's texture streamer directly inside **Settings → Gameplay Options**, powered by a native SFSE C++23 plugin (`STQC.dll`) with verified engine hooks and an automatic DXGI VRAM Watchdog.

---

## Key Features

- **Live Bidirectional Texture Quality Control:** Scale textures down to save VRAM (`512px`, `1K`, `2K`) or push them up (`4K Safe`, `Ultra 4K+`) live in-game — changes apply immediately and auto-save to `STQC.ini` so they take effect from boot.
- **4K+ Texture Override:** Let Starfield use native detail for large textures in space and automatically return to your usual preset on the ground.
- **Texture resolution control:** Native `DegradeLevel_Calc1/2/3` hooks adjust mip selection while retaining the vanilla LOD distances (`12.5 / 25 / 50 / 100 m`). Ultra and the high-VRAM policy can extend the screen-size curve.
- **Built-in Menu Lag Fix:** Protects world textures from decay during menus while allowing 3D previews to stream. With the watchdog active it yields at 85% VRAM for heavy 3D previews and 93% for other menus, or earlier during emergency relief. If the decay hook is unavailable, the fallback pauses the streamer for the pause menu.
- **Automatic DXGI VRAM Watchdog (Anti-1-FPS):** Polls `IDXGIAdapter3::QueryVideoMemoryInfo` every `250 ms` to monitor real VRAM usage against your GPU's Windows DXGI budget. If VRAM hits the budget cliff, STQC temporarily steps down texture mip levels to prevent WDDM System-RAM paging (1 FPS lock) and automatically restores your preset once VRAM recovers.
- **Zero Vanilla Edits:** `STQC.esm` is a Light Master (ESL-flagged) plugin with zero vanilla record overrides. Localized in English, Brazilian Portuguese, Russian and the other supported locales.

---

## Gameplay Options Explained

Open **Settings → Gameplay Options** and scroll to **STQC - Texture Quality Control**:

`STQC.ini` sets the active preset at startup. Loading a save does not import its menu values. Starfield may still display those saved selections until you change them. Only options you change are applied, and `bAutoSaveFromMenu=0` keeps those changes in memory for this session. Update the ESM, BA2 and DLL together.

### If settings appear to reset after restarting

1. Install the matching ESM, BA2 and DLL. The original 3.1.2 scripts could copy older menu values into the INI when loading a save. Check for older loose `STQC_BridgeQuestScript.pex`, `STQC_BridgePlayerAlias.pex` and `STQC_Native.pex` files overriding the BA2. Keep your existing `STQC.ini` when updating.
2. Check that `[General]` has `bEnabled=1` and `bAutoSaveFromMenu=1` in the active `Data\SFSE\Plugins\STQC.ini`. With a mod manager, check the file your active profile supplies.
3. After loading a save, change one STQC option, close the menu, and save the game. Copy `Documents\My Games\Starfield\SFSE\Logs\STQC.log` before restarting. Compare `Saved settings in-place` with `Loaded config from` and `Boot_kPostDataLoad` in the next log. If the values match, the preset persisted even if the menu shows a different selection.
4. If STQC cannot open the INI for writing but can write to its folder, it saves just the menu options in `STQC.pending` beside the INI. Look for `Restored menu options` on the next launch. STQC ignores the fallback if the INI's modification time changes, and removes it after the next successful INI save. To discard it manually, close the game and delete `STQC.pending`.
5. If the log says `Cannot save menu options`, check write access to the active INI and its folder. If it reports a successful save but the next launch reads defaults, check whether the mod manager replaced the INI or selected another profile.

### 1. STQC: Texture Quality

| Preset | Target Tier / VRAM | Mip Offset | Description |
| :--- | :--- | :---: | :--- |
| **DYNAMIC (VANILLA)** | Vanilla | `0` | Restores Bethesda's exact default dynamic streamer values. |
| **VERY LOW** | 512px / 4 GB | `+3` | Maximum VRAM savings. Ideal for 4 GB GPUs or extreme VRAM relief. |
| **LOW** *(DEFAULT)* | 1K / 6–8 GB | `+2` | Recommended safe default for 6–8 GB VRAM GPUs. Leaves generous VRAM headroom to prevent stuttering and 1 FPS menu spikes even in New Atlantis. |
| **MEDIUM** | 2K / 8 GB | `+1` | Balanced 2K tier for 8 GB GPUs. Sharper than 1K. |
| **HIGH** | 4K Safe / 10–12 GB | `0` | Full close-up resolution while still respecting GPU VRAM limits. Recommended for 10–12 GB+ GPUs. |
| **ULTRA** | 4K+ Mid-Range / 16 GB+ | `-1` | Sharper mid-range with GPU budget checks enabled by default. Recommended for 16 GB+ VRAM. |

> [!WARNING]
> **MEDIUM (2K / 8 GB VRAM)** may cause VRAM pressure or stuttering in large cities like New Atlantis — especially with Frame Generation or High/Ultra Shadows enabled.

### 2. STQC: Texture Streaming Speed

Controls how many megabytes of textures the streamer can load (`+`) or evict (`-`) per cycle (vanilla is `34 MB`):

| Option | Rate | Description |
| :--- | :--- | :--- |
| **AUTO** *(DEFAULT)* | Preset-dependent | Follows your active preset (`+64 / -512 MB` on Low 1K, `+48 / -512 MB` on Medium 2K). |
| **VANILLA** | `34 MB/iter` | Original conservative rate. |
| **FAST** | `+128 / -512 MB/iter` | Nearly 4× faster texture loading with rapid `-512 MB` VRAM eviction to clear spikes in under a second. |
| **VERY FAST** | `+256 / -512 MB/iter` | Great for fast NVMe SSDs and 10–12 GB+ GPUs. |
| **INSTANT** | `512 MB/iter` | Maximum throughput for high-end GPUs. |

### 3. STQC: VRAM Budget Policy

Controls how much free VRAM headroom Starfield reserves below your Windows DXGI budget to absorb menu/city spikes:

| Policy | Reserve / Target | Notes |
| :--- | :--- | :--- |
| **AUTO** *(DEFAULT)* | Preset-dependent | Follows your active preset (`Safe 768 / 1280 MB` on Low 1K & Medium 2K). |
| **CONSERVATIVE (4–6 GB)** | `1024 MB` / `1536 MB` | Maximum headroom for 4–6 GB GPUs. |
| **SAFE (8 GB VRAM)** | `768 MB` / `1280 MB` | Tuned to absorb Pause/Inventory menu spikes without spilling into System RAM. |
| **AGGRESSIVE (10–12 GB)** | `256 MB` / `640 MB` | Tighter headroom for 10–12 GB GPUs. |
| **IGNORE LIMIT (FORCE MAX)** | Disabled | Sets `bIgnoreGPUBudget = 1`. Not recommended for 8 GB GPUs. |

### 4. STQC: Texture Sharpness (Mip Bias)

Adjusts live per-frame `fMipBiasOffset:Display`:

| Setting | Value |
| :--- | :---: |
| **SOFT** | `+0.50` |
| **DEFAULT** | `0.00` |
| **SHARP** *(8 GB DEFAULT)* | `-0.25` |
| **VERY SHARP** | `-0.50` |
| **MAXIMUM** | `-0.75` |

### 5. STQC: 4K+ Texture Override

For detailed planets from orbit and a 2K target on the surface, select **Medium (2K)** and **Space Only**. The equivalent `STQC.ini` settings are:

```ini
[TextureQuality]
iTextureQuality = 3
iLargeTextureOverride = 1
```

| Mode | `iLargeTextureOverride` | Effect |
| :--- | :---: | :--- |
| **Off** | `0` | Apply the preset everywhere. |
| **Space Only** (default) | `1` | Bypass preset caps and mip offsets for 4K+ textures in space. Resume the preset after landing. Older INIs without this key use Space Only. |
| **Always** | `2` | Bypass those limits for 4K+ textures everywhere, including cities and interiors. |

The override covers **all tracked textures** with a native width or height of at least 4096 pixels, including rectangular planet maps and loose DDS replacements. Smaller or unidentified textures follow the preset. Starfield still chooses the detail level based on the view and available memory. An 8K texture can stream at 8K if the asset supports it. Global sharpness and streaming settings, the VRAM watchdog and Emergency Purge still apply.

Space Only checks the player or piloted ship once per second during gameplay. Allow time for streaming after takeoff or landing. Look for `4K+ space override active` and `4K+ space override inactive` in `STQC.log` to confirm the transitions.

---

## Advanced `STQC.ini` Settings

File location: `Data\SFSE\Plugins\STQC.ini`

```ini
bProtectSignageOnVeryLow = 1
bProtectHeroTextures = 1

bUpscalerAwareMipBias = 1
iForceAnisotropic = 16
bForceLayeredAnisotropic = 1
iLooseDdsStagingCache = 0
bLooseDdsDynamicResidency = 0

bEnableMenuLagFix = 1
iMenuLagCooldownMs = 300

bEnableVramWatchdog = 1
iVramWatchdogHoldMs = 3000

bDebugLog = 1
```

- **`bProtectHeroTextures`:** Protects first-person weapons, NPC/player faces & eyes, and ship cockpits against aggressive mip caps (1K on Very Low, 2K on Low while VRAM is healthy) and shields them from Swap-Mode eviction.
- **`bUpscalerAwareMipBias`:** Clamps negative `fMipBiasOffset` automatically on low upscaler render scales so `log2(renderScale) + offset >= -1.50` (prevents DLSS/FSR/XeSS shimmering).
- **`iForceAnisotropic` / `bForceLayeredAnisotropic`:** Enforces `fMaxAnisotropy:Display` (with live D3D12 sampler rebuild) and layered material anisotropic filtering (`0` leaves AF game-controlled).
- **`iLooseDdsStagingCache`:** Controls `bCacheStagingBuffer:Textures` (`0=Auto`, `1=Off/Save RAM`, `2=On/RAM Cache`). `bLooseDdsDynamicResidency` defaults to `0` (vanilla `bDynamicResidency:Textures = false`) because Bethesda's disabled dynamic residency path can crash on modded loose `.dds` files.
- **`bEnableMenuLagFix` / `iMenuLagCooldownMs`:** Toggle or tune the built-in Menu Lag Fix.
- **`bEnableVramWatchdog` / `iVramWatchdogHoldMs`:** Toggle or tune the automatic DXGI VRAM Watchdog.
- **`bDebugLog`:** Writes detailed diagnostics (including your GPU name, DXGI Budget, and Watchdog events) to `Documents\My Games\Starfield\SFSE\Logs\STQC.log`.

---

## Compatibility

- **Vitruvian Character Overhaul (VCO):** When STQC detects `VCOCore.dll`, it leaves the game's resource ID function intact for VCO tattoo materials. A background scan identifies signs in BA2 archives and loose DDS files, including those already loaded when the scan finishes. The same 1K signage protection applies on Very Low, independently of the 4K+ override.
- **OptiScaler:** STQC checks loaded modules for `OptiScaler.dll` or an OptiScaler version resource under `dxgi.dll`, `winmm.dll`, `d3d12.dll`, `dbghelp.dll`, `version.dll`, `wininet.dll`, `winhttp.dll` or `nvngx.dll`. Look for `optiscaler=true (dxgi.dll)` or the corresponding filename in `STQC.log`. An INI alone does not count.
- **Texture Packs / Retextures (1K / 2K / 4K):** 100% compatible. STQC controls the engine's mip-streaming tiering on top of any installed texture replacers.
- **INI Tweaks / Performance Mods:** Compatible, but STQC will take priority over the specific texture streamer INI settings it manages (`bLimitStreamer`, `uiDefaultDegradeLevel`, `fTextureDegradeScreenSize0..3`, `fLODDegradeDistance0..3`, `uiMinimumFreeBudget`, `uiUnderBudgetThresholdV2`, `fMipBiasOffset`, etc.).
- **Starfield version:** Native hooks target Starfield `1.16.244`. Signature mismatches disable the affected features. A new runtime still requires validation of the engine layouts and thread behavior.

### Checking VCO tattoos and signage

Start Starfield through SFSE with the mods enabled in the same profile. Logs are in `Documents\My Games\Starfield\SFSE\Logs`.

1. Check `STQC.log` for `VCOCore detected`. Check that `VCOCore.log` does not report `material: resource id not matched (id 137049)`. Select a tattoo that supports the character's body type and check it in the preview and after leaving the character creator.
2. Check `Signage1K: scanned` in `STQC.log`. `loose DDS matches` counts matching filenames in the game's `Data\Textures` and `Documents\My Games\Starfield\Data\Textures`. Zero is normal if all signs are archived. `early handles` counts textures tagged retroactively.
3. To verify the 1K target, enable SmartCap and `bProtectSignageOnVeryLow`, select **Very Low**, turn off the 4K+ override and approach a high-resolution sign. The periodic `signage1K` hit counter records when STQC relaxes the 512px cap. Restart after adding loose texture files so the startup scan sees them.

---

## Requirements

- **Starfield** `1.16.244`
- **SFSE** (Starfield Script Extender)
- **Address Library for SFSE Plugins**
- **Starfield Freeze fix** *(Soft requirement)*
- **Starfield Engine Fixes** *(Soft requirement)*

---

## Installation

The archive uses the standard `Data\` root layout and works out of the box with all installation methods:

- **Mod Organizer 2 (MO2):** Install normally via archive (MO2 automatically detects the `Data\` folder).
- **Vortex:** Install normally via archive and deploy.
- **Manual:** Extract the contents into your root `Starfield\` folder so the files land inside `Starfield\Data\`:
  ```text
  Starfield\Data\
  ├── STQC.esm
  ├── STQC - Main.ba2
  └── SFSE\
      └── Plugins\
          ├── STQC.dll
          └── STQC.ini
  ```
  Enable `STQC.esm` in your load order / Creations menu. If upgrading from `v3.1.2`, remove the old `stqc-v-3-1-2.esm` and `stqc-v-3-1-2 - Main.ba2`.

> [!IMPORTANT]
> Always launch Starfield via `sfse_loader.exe`.

---

## Building from source

Use Windows PowerShell 5.1 or PowerShell 7, Git, CMake 3.26+, and Visual Studio with the x64 C++ desktop workload and Windows SDK. `.\build-sfse.ps1` builds just the DLL. CMake fetches pinned dependencies; for an offline build set `STQC_EXTERN_DIR` before the first configuration to a directory containing `spdlog` and `CommonLibSF` (including `lib/commonlib-shared`). Use `-Clean` when switching dependency roots.

Use `.\build-sfse.ps1 -CheckConfig` on NTFS to exercise INI parsing, concurrent saves and hardlink preservation without launching the game.

For the full package install the Starfield Creation Kit tools, extract the base Papyrus sources and `Starfield_Papyrus_Flags.flg` together, and install Spriggit CLI with support for `Spriggit.Yaml.Starfield` 0.41.0. Put the .NET SDK on `PATH` (`dotnet --list-sdks` must list an SDK). Example:

```powershell
.\build-all.ps1 -StarfieldDir 'D:\Games\Starfield' `
    -PapyrusBase 'D:\Tools\papyrus-base' -SpriggitCli 'D:\Tools\Spriggit.CLI.exe'
```

Alternatively set `STARFIELD_DIR`, `STQC_PAPYRUS_BASE`, `STQC_SPRIGGIT_CLI`. Output goes to `build\`; only `-DeployToData` installs it. `-SkipCpp` rebuilds only the ESM and BA2. The published plugin filename is a save identifier, independent of the DLL version. Keep it stable for upgrades. `-PluginName` is for separate builds and writes YAML under `build\`.

## Feedback & Testing Across GPUs

This mod was calibrated and tested on an 8 GB VRAM laptop GPU (**RTX 5070 Laptop** — `7123 MB` usable DXGI budget). Feedback from other desktop and laptop configurations (6 GB, 8 GB, 12 GB, 16 GB+, AMD & NVIDIA) is very welcome!

If you report an issue or want to help tune the presets, please include:
1. Your **GPU model**
2. Your **Display settings** (especially Frame Generation and Shadows)
3. Your log file: `Documents\My Games\Starfield\SFSE\Logs\STQC.log`

---

## Credits

This work is based on **CommonLibSSE** created by **Ryan-rsm-McKenzie** under an MIT License. Without him putting that together, much of the joint Bethesda RE scene would be drastically different. The MIT License is kept for historical purposes only and the GPL governs this work. To the extent that you want the MIT licensed code, please reference CommonLibSSE and its forks.

---

## License & Source Code

Copyright (C) 2026 **Alexhcx**

This mod is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public License** as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

This project uses **CommonLibSF**, which is licensed under the GNU GPL v3.

- **Source Code:** https://github.com/Alexhcx/STQC-Starfield-Texture-Quality-Control
