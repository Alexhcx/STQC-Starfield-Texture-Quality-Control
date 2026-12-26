# STQC — Changelog

## v3.3.7

### Full `nvSTFix v0.5.4+` Harmony, Interop C-ABI v2 & Unified Streamline Build

- **Unified Build (no separate Streamline Edition required):**
  - Automatically detects active `nvSTFix.dll` (via C-ABI v1/v2) or updated Streamline DLLs (`> 2.2.0`) at runtime.
  - When `nvSTFix` or Streamline `> 2.2.0` is active: suppresses `bAutoPurgeOnLockup` automatically and forces manual `F10` Emergency Purge into `Safe Nudge` (`iPurgeDlssStrategy = 2`) for DLSS/DLSS-G so live upscaler/FG teardown can never leak VRAM/RAM or CTD. Standalone Streamline 2.2 and AMD/Intel (FSR/XeSS/OptiScaler) users keep 100% existing behavior unchanged.
- **`nvSTFix` C-ABI v2 Interop & Live Physical Telemetry (`nvSTFix v0.5.4+`, backward-compatible with v1):**
  - Queries `shimActive`, `streamline214Active`, `dlssgActive`, `dlssgRetainActive`, `uiRecompositionActive`, and fresh NVML `physUsed`/`physTotal`/`physFree`/`demoted` telemetry lock-free every 100 ms.
  - Reports live `nvSTFix(v2) phys=... free=... demoted=... uiRecomp=...` metrics directly in `STQC.log`.
  - Automatically stays in standalone mode if `nvSTFix.dll` is present on a non-NVIDIA GPU (`shimActive = false`).
- **Zero-Conflict Handoffs when `nvSTFix` is Active:**
  - **`iKeepUpscalerInMenus = 2 (Auto)`:** Delegates DLSS/DLSS-G menu retention cleanly to `nvSTFix` (`bTempMenusCanDisableUpscalers = 1`, logged as `auto:nvSTFix`), while keeping `auto:ON` active for FSR2/FSR3/XeSS/OptiScaler and standalone setups.
  - **`FG Damper` (`PollFgDamper`):** Disabled for DLSS-G when `nvSTFix` is active (since `nvSTFix` retains DLSS-G resources across menus); in all modes (including FSR3-FG and standalone), **never throttles texture eviction (`uiMinimumDecreasePerIterationScreenSize`)**, only softens uploads (`+34 MB/iter`), and immediately bypasses under `engState=3`, Watchdog relief, or high VRAM pressure.
  - **Redundant Hook Pass-Through:** Passes `Hook_ReleaseStreamlineViewport` (`0x142A6EE90`) directly through without synchronous `FlushQueues(0x7)` when `nvSTFix` is active, and skips `BoostHotSlabsResidencySEH()` (eliminating periodic `slMapLock` spinlock contention on the render thread) when `nvSTFix` manages D3D12 residency.
- **Anti-Fragmentation Watchdog & Preventive Pressure Calibration under `nvSTFix`:**
  - Replaces aggressive `+2 -> +3` panic jumps under `nvSTFix` physical clamp with a gentle **`+1 -> +2` cap** (with API v2 `demotedMiB` awareness) so `GlobalGpuMemoryManager` (`gm`) slabs never shatter/fragment under transient spikes.
  - Lowers preventive `highPressure` (`>= 92%` / `budget - 192 MB` / `demoted >= 128 MiB`), 3rd-person reach clamp (`>= 90%`, relax `<= 84%`), and `MenuDecayFix` yield thresholds (`88%` 3D preview / `94%` PauseMenu / `engState=3`) so Hero 2K promotion, `smoothHold`, 3P `1.25x` reach, and menu preservation step back smoothly *before* hitting the physical VRAM cliff.
  - Prevents `MenuLagSink` from re-arming `g_menuDecayCooldownFlag` while `MenuDecayFix` is already yielding.
  - Tightens `Instant DXGI Budget Sync` `realUsage` freshness under `nvSTFix` (`100 ms` poll, `<= 150 ms` injection window, refreshed on menu close) so stale post-menu usage spikes never linger.

## v3.3.6

### VRAM Conservation, Close-Up-Safe Mesh Guard, Smooth Distance Reach & nvSTFix Interop

- **Safe Close-Up-Protected Mesh VRAM Guard (`iMeshVramGuard = 1`):**
  - Dynamically tightens Starfield's distant/mid-far mesh streaming thresholds (`M[1..3]` at `0x145E76548..0x145E76554`) in lockstep with GPU cross-fade rings (`fMeshLODScreenSize0..3:LOD`, preserving the native `0.75x` pre-stream ratio) so distant geometry frees **~800–1,000 MB of `gm` VRAM** while close-up stairs, walls, trees, and NPCs stay 100% vanilla (`LOD 0`) with smooth native dithered cross-fading and `bNoMeshesUpgradeLimits = true` intact.
  - Configurable via `iMeshVramGuard` in `STQC.ini` (`0 = Off`, `1 = Auto` active on `<= 8 GB` GPUs or Conservative/Safe/Low-Med presets [Default], `2 = Always On`), plus live `meshDeg=[L0,L1,L2,L3]` telemetry in `STQC.log`.
- **Asymmetric PBR Auxiliary SmartCap (`bSmartCapPbrAuxMaps = 1`):**
  - Classifies low-frequency PBR lighting/mask maps (`_rough`, `_metal`, `_ao`, `_gloss`, `_spec`, `_cavity`, `_translucency`, `_subsurface`/`_sss`, `_coat`) into a free bit of `g_texCapTable` (zero extra RAM) and caps non-Hero/non-Signage auxiliary maps by `+1` extra mip, saving texture VRAM while keeping albedo, normal maps, signage, and Hero assets razor-sharp.
- **Smooth Distance Reach Transitions (`bSmoothDistanceTransitions = 1`):**
  - Uses a non-linear progressive ring curve on Near presets (`0.35x`, `0.50x`, `0.65x`) so Ring 0 (`Mip 0`, ~75% of texture VRAM) stays tight while Rings 1–3 stage cleanly 1 mip at a time (`0.35x`: `4.4 / 11.0 / 27.8 / 69.2 m`; `0.50x`: `6.2 / 14.6 / 33.9 / 78.5 m`; `0.65x`: `8.1 / 17.9 / 39.3 / 86.0 m`).
  - Adds lock-free 1.2 s on-screen downgrade hysteresis & 1-mip step-down (`smoothHold` telemetry) while VRAM is healthy, eliminating boundary shimmer without delaying off-screen eviction, Watchdog relief, or menu preset downgrades.
- **Native `nvSTFix.dll` v0.4.6+ C-ABI Interop & Panic Shielding:**
  - Automatically coordinates physical-clamped streaming margins (`128/192 MiB`, `256/384 MiB` Conservative/Very Low), Watchdog/MenuDecay/Camera thresholds, and WDDM texture residency handoff when `nvSTFix` is installed.
  - Shields protected Signage and Hero textures from Watchdog panic crush (`0` extra mips in Stage 1, max `+1` in Stage 2).

## v3.3.0

### Camera-Aware 1st-Person vs 3rd-Person Texture Control & Distance Reach

- **Texture Distance Reach (`STQC: Texture Distance Reach` / `iDistanceReach = 0`):** Added a 6th localized Gameplay Option (`000806:STQC.esm`, EN + PT-BR + RU + all 10 Starfield locales) and `iDistanceReach` in `[TextureQuality]` of `STQC.ini`:
  - `0 = Auto (Preset Default)`: uses the active preset/VRAM policy curve (`1.0x` standard, `2.0x` on Ultra / High VRAM 16 GB+).
  - `1 = Ultra Near (0.35x — Extreme VRAM Savings)`: degrades mid/far background textures ~65% earlier (`4.4 / 8.8 / 17.5 / 35 m`) while keeping close-up surfaces sharp.
  - `2 = Very Near (0.50x — Strong VRAM Savings)`: halves mid/far texture reach (`6.25 / 12.5 / 25 / 50 m`) for strong VRAM relief with crisp close-up detail.
  - `3 = Near (0.65x — Save VRAM)`: degrades mid/far background textures ~35% earlier (`8.1 / 16.2 / 32.5 / 65 m`) while keeping close-up surfaces crisp.
  - `4 = Balanced (1.0x — Vanilla)`: exact vanilla distance & screen-size curve (`12.5 / 25 / 50 / 100 m`).
  - `5 = Far (1.5x — Extended)`: keeps high-detail textures 50% further away (`18.8 / 37.5 / 75 / 150 m`).
  - `6 = Ultra Far (2.0x — Max Reach)`: doubles full/mid-res reach (`25 / 50 / 100 / 200 m`).
- **Camera-Aware 1st-Person vs 3rd-Person Mode (`bCameraAwareTextures = 1`, `fFirstPersonReachScale = 1.00`, `fThirdPersonReachScale = 1.25`):**
  - Safely polls `RE::PlayerCamera` (`kFirstPerson`/`kIronSights` vs `kThirdPerson`/`kAutoVanity`/`kVehicle`/`kFlight`/`kPhotoMode`) with SEH & layout validation fallback.
  - **Dynamic Hero Protection Split (zero extra memory via free `g_texCapTable` bits):** Keeps NPC/player faces, eyes, heads, and ship cockpits protected in both views; protects **weapons** (`textures/weapons/`) in **1st-person**, and swaps dynamic Hero priority to **spacesuits, helmets, packs, and apparel** (`textures/clothes/`, `spacesuit`, `helmet`, `boostpack`, `backpack`) in **3rd-person** so your character stays razor-sharp in 3rd-person without wasting VRAM on unseen armor in 1st-person.
  - **3rd-Person Distance Compensation:** Automatically applies `fThirdPersonReachScale` (`1.25x` default) when pulling into 3rd-person to compensate for the 2–4 m pulled-back camera, and automatically clamps any `> 1.0x` bonus back to `<= 1.0x` under `>= 88%` VRAM pressure or Watchdog panic so 8 GB GPUs never overflow.
- Upgraded `STQC.pending` (`STQC3`, backward-compatible with `STQC1`/`STQC2`) and added `SyncGameplayOptionsV3` on `STQC_Native` while preserving older 4/5-arg bindings.

## v3.2.1 (Hotfix)

- **Fixed crash on save load with heavily modded loose `.dds` load orders:** Reverted `bDynamicResidency:Textures` back to Starfield's safe vanilla default (`false`) and made it strictly opt-in via `bLooseDdsDynamicResidency = 0` in `STQC.ini`. Reverse-engineering `0x142A09010` and `0x142A09400` in `Starfield.exe` confirmed that Bethesda's disabled loose-DDS dynamic residency path contains unguarded divide-by-zero and premature buffer-zeroing bugs when encountering non-standard or modded `.dds` textures.
- Preserved all other v3.2.0 features (`Instant DXGI Budget Sync`, `CheckBudget::Tick` stale OverBudget fix, Swap-Mode/ProcessTime tuning, Asymmetric WDDM Residency, Hero Priority Tiers, Upscaler-Aware MipBias, `iForceAnisotropic = 16` + Layered AF, `iLooseDdsStagingCache`, and standardized `STQC.esm`).

## v3.2.0

### Standardized Primary Plugin Filename (`STQC.esm`)

- Standardized the primary plugin and archive filenames permanently to `STQC.esm` and `STQC - Main.ba2` across all future updates (replacing `stqc-v-3-1-2.esm` / `stqc-v-3-1-2 - Main.ba2`). Remove the old `stqc-v-3-1-2.esm` and `stqc-v-3-1-2 - Main.ba2` when upgrading to `v3.2.0`.

### Quality Protection, Filtering & Loose DDS Residency (P2)

- **Hero Priority Protection Tiers (`bProtectHeroTextures = 1`):** Extended STQC's zero-overhead lock-free handle bitmask (`kEntryHeroBit`) and BA2/loose-DDS scanner to classify high-visibility focal textures — first-person/character weapons (`textures/weapons/`), NPC & player faces/heads/eyes (`facecustomization`, `facegen`, `actors/.../faces|eyes|head`), and ship cockpits (`cockpit`).
  - Promotes Hero textures to **1K** on Very Low (`512px`) and **2K** on Low (`1K`, while VRAM is healthy `<85%` and `panic == 0`), bumping `uiStreamMaximumSize:Textures` automatically so protected tiers aren't truncated.
  - Shields both Hero and Signage textures from being picked as Swap-Mode donors (`0x142A4916A`) while not in VRAM panic, and gives Hero textures `-1` step tolerance under mild watchdog relief (`purge == 0`) so weapons, faces, and cockpits yield last.
- **Texture Clarity & Filtering (`bUpscalerAwareMipBias = 1`, `iForceAnisotropic = 16`, `bForceLayeredAnisotropic = 1`):**
  - Added upscaler-aware MipBias clamping using `fRenderResolutionScaleFactor:Display`: when DLSS/FSR2/FSR3/XeSS renders below native scale, clamps negative `fMipBiasOffset:Display` so total effective bias (`log2(renderScale) + offset`) stays `>= -1.50`, preventing temporal shimmering on Performance/Ultra Performance modes while keeping Quality/DLAA untouched.
  - Enforces `fMaxAnisotropy:Display` (with live D3D12 global anisotropic sampler rebuild via verified `0x1429D6C80`) and `bLayeredMaterialAllSamplersForceUseAnisotropic:Display = 1`, eliminating blurry oblique layered floors, terrain, and ship hulls at virtually zero GPU/VRAM cost.
- **Loose `.DDS` Dynamic Residency & Staging Buffer Management (`iLooseDdsStagingCache = 0`):**
  - Enforces `bDynamicResidency:Textures = 1` and `uiDynResMinimumSize:Textures = 262144` (512×512) so modded loose `.dds` textures participate in dynamic mip eviction instead of pinning full 4K permanently in VRAM.
  - Scales `uiMinimumTextureGPUSize:Textures` by VRAM policy (`64 KB` Conservative/Safe, `128 KB` Aggressive, `256 KB` High VRAM 16 GB+, `512 KB` Ignore Limit) and manages `bCacheStagingBuffer:Textures` (`Auto`: frees CPU staging buffers after GPU upload on 4–8 GB VRAM policies or `<24 GB` RAM to save gigabytes of Private RAM on heavy loose-DDS modlists, verified in `0x1428FCB00` to reload cleanly from disk on upgrade).

### Core Engine Sync (P1)

- **Instant DXGI Budget Sync (`0x14291D7F2` -> `0x1429D3B40`):** Eliminated two native VRAM budget blind spots in `GPUBudgetManager::Update` — Starfield's 10 MB/frame slew-rate cap on `0x1461FAD08` (50–60 frames of lag after sudden DXGI budget drops) and D3D12MA's 30-allocation refresh delay for external VRAM spikes (DLSS-G, Streamline, DWM). Downward budget drops and external usage spikes (`>= 64 MB`) now sync immediately into the engine's budget state while upward recovery remains smoothly damped.
- **Fixed `CheckBudget::Tick` (`0x142A47D25`) stale OverBudget state:** When `budgetState == 3` and `overflow <= pendingEvictionBytes`, Starfield previously skipped zeroing `texUpgradeBudget`, `totalUpgradeBudget`, `decreaseBudget`, and `isOverBudget`, carrying stale upgrade/eviction budgets from the previous tick. STQC now clamps `overflow = pendingEvict` so the OverBudget branch clears stale budgets cleanly with `decreaseBudget = 0`.
- **Swap Mode Cliff & Upload Cutoff tuning:** Scaled `fTextureLODScreenSizeUpgradeTargetPercent:Textures` per VRAM policy (`0.72` Conservative, `0.78` Safe 8 GB, `0.85` Aggressive 10–12 GB, `0.90` High VRAM 16–24 GB vs vanilla `0.65`) to avoid prematurely falling into 1-texture-per-cycle Swap Mode, and scaled `fTextureProcessTime:Textures` (`2.0–8.0 ms` vs vanilla `2.0 ms`) with streaming speed so fast presets aren't throttled by the hidden QPC upload cutoff.
- **Asymmetric WDDM Residency Priority:** RenderGraph and Streamline slabs remain `D3D12_RESIDENCY_PRIORITY_HIGH`, while cold `GlobalGpuMemoryManager` (`gm`) texture/mesh slabs automatically demote to `D3D12_RESIDENCY_PRIORITY_LOW` under `>= 85%` VRAM pressure (restoring to `NORMAL` at `<= 76%` with zero steady-state syscalls), ensuring Windows VidMm always pages cold textures before render targets or Frame Generation buffers.

### Swap-Mode Rebalancer, WDDM Residency & Memory Posturing fixes

- Made Starfield's Swap-Mode close-up texture rebalancer (`0x142A48FE0`) SmartCap-aware and gated it during Watchdog panic / Emergency Purge. Previously, the rebalancer ignored `DegradeLevel_Calc1/2/3`, letting capped 4K textures steal swap slots and jump back to Mip 0 while degrading close-up 1K/signage textures. STQC now evaluates candidate excess above each texture's SmartCap/preset floor (`0x142A4916A`) and clamps the upgrade target mip (`0x142A49338`) to that floor, so kiosks, consoles, flags, and close-up world textures still upgrade freely in Swap Mode (`engState=2`) without ever overshooting SmartCap or thrashing against `Calc3`.
- Fixed redundant 5-second WDDM `SetResidencyPriority` kernel syscalls on the render thread: Starfield's `BlockAllocator::SetResidencyPriority` (`0x142AE2150`) uses `<=` rather than `<` when comparing `slab->prio` against the target priority, so STQC now pre-checks `slab->prio < D3D12_RESIDENCY_PRIORITY_HIGH` under lock and skips already-promoted RenderGraph and Streamline allocators.
- Disabled `bEnableMemoryPosturing:LOD` when active in INI overrides (and restored it if STQC is disabled via `bEnabled = 0`), preventing `GPUBudgetManager::Update` (`0x14291D6E0`) from overwriting `uiMinimumFreeBudget:Textures` back to 128/64/32 MB every frame.
- Fixed VRAM and RAM bloat triggered by Emergency Purge (`F10` / Auto-Lockup):
  - Stopped flushing all ~8,500 textures to `+6 mip` (`Mip 3`) during Purge, which scattered tiny Mip-3 allocations across every `GlobalGpuMemoryManager` (`gm`) slab and forced `+30..50` permanent extra slabs (`+1.0–1.5 GB` VRAM + WDDM RAM commit) and a massive BA2 re-upload storm when streaming back. Purge now preserves textures when VRAM is below 88% (relying on Render-Thread Deep Purge) and applies gentle `+2 mip` relief only under genuine VRAM saturation (`>=88%`).
  - Fixed Bethesda's Streamline `slFreeResources` leak in `SetDLSSLoaded` (`0x1429883F0`) and `SetDLSSFrameGenerationLoaded` (`0x142A2ED80`), which previously deferred `slFreeResources(0/1000)` for 3 frames while immediately unloading the Streamline feature on the next line, leaking ~384 MB of Streamline slabs on every DLSS/FG toggle or purge.
  - Added Process RAM (`ws` / `priv`) and `slSyncFree` counters to periodic and Emergency Purge logs.

### VCO body tattoos

- Fixed a conflict with Vitruvian Character Overhaul that could prevent tattoo packs such as Syeeb's VCO Body Tattoos from appearing on the body. STQC now leaves the resource ID function intact when it detects `VCOCore.dll`.
- With VCO installed, STQC indexes both BA2 entries and loose DDS filenames in the background. Signs, kiosks, posters and other protected textures retain their 1K target on Very Low, including textures loaded before indexing finishes. No INI change is required.

### 4K+ Texture Override

- Added **STQC: 4K+ Texture Override** to Gameplay Options and `iLargeTextureOverride` to `[TextureQuality]` in `STQC.ini`. Choose **Off** (`0`), **Space Only** (`1`, default) or **Always** (`2`).
- With **Medium** and **Space Only**, Starfield can stream native 4K and 8K textures in space and STQC resumes its 2K target after landing. The override applies to all tracked textures with a native edge of at least 4096 pixels, including rectangular planet maps.
- Exempt textures bypass preset caps and mip offsets. Global sharpness, streaming settings, the VRAM watchdog and Emergency Purge still apply. Space transitions do not rewrite your settings.
- Update the ESM, BA2 and DLL together. Existing INIs and four-option `STQC.pending` files are supported.

### Settings persistence

- If `STQC.ini` is read-only but its folder is writable, STQC saves the Gameplay Options in `STQC.pending` and restores them on restart. Changes to the INI's modification time take precedence. Disabling `bAutoSaveFromMenu` keeps menu changes session-only.
- The log now includes the values saved to the INI and reports when the fallback is used or neither file can be written.
- Added regression coverage for repeated saves with a read-only INI, stale fallback settings, and returning to normal in-place saves.

## v3.1.2 — Hotfixes 1–4

This changelog covers all changes since the original v3.1.2 release (`2f32e8a`).
The hotfixes are cumulative. **Hotfix 4** includes all previous fixes.
If you already use Hotfix 3, the only change in the package is the mod description in the ESM header.

### Hotfix 4 — Mod description

- Shortened the displayed description to **STQC**. The ESM generator now uses the same text.
- Kept the `stqc-v-3-1-2.esm` filename, game records, DLL, BA2, and INI unchanged.

### Hotfix 3 — OptiScaler compatibility

- STQC now detects OptiScaler when loaded under its original name or as `dxgi.dll`, `winmm.dll`, `d3d12.dll`, `dbghelp.dll`, `version.dll`, `wininet.dll`, `winhttp.dll`, or `nvngx.dll`.
- For renamed DLLs, STQC checks the original filename or product name in the file metadata to distinguish OptiScaler from Windows libraries and other mods.
- A leftover `OptiScaler.ini` or an unused DLL in the game folder no longer causes STQC to report OptiScaler as active.
- Detection runs during the existing module scan. The log shows which file STQC identified, for example `optiscaler=true (dxgi.dll)`.
- STQC reads file versions through the system copy of `version.dll`, even when OptiScaler uses that filename.

### Hotfix 2 — Startup fix

- Fixed the **`Invalid ID: 0`** error introduced in Hotfix 1 during game data loading. STQC skips the optional `PauseMenu_QuitToDesktop` event when CommonLibSF provides no valid ID.
- The build now checks that the required save-loading event has a valid ID.

### Hotfix 1 — Stability, textures, and settings

#### GPU, VRAM, and Emergency Purge

- Deep Purge no longer forcibly evicts GPU memory heaps used by the game engine. It still frees empty blocks and adjusts residency priorities, reducing the risk of graphics device failures.
- GPU memory pool sampling now runs on the render thread. Logs use the latest available sample.
- Texture streaming and Deep Purge no longer run conflicting operations at the same time. STQC discards expired render-thread purge requests so they cannot run during the wrong stage.
- Emergency Purge preserves updates the engine makes to the pending eviction counter while a purge is in progress.
- The VRAM watchdog, Emergency Purge, and temporary streaming slowdown now coordinate budget changes. If you switch presets during a purge, STQC restores the most recent preset.
- Fixed unintended Emergency Purge triggers when holding down the hotkey (`F10` by default).
- STQC now checks `bEnabled` before installing hooks or reserving VRAM. Setting `bEnabled=0` skips both steps.

#### SmartCap, menus, and upscalers

- SmartCap checks texture table bounds and confirms that a slot is occupied before accessing it.
- The Ultra preset now respects VRAM policies 1–3 even when texture quality hooks are unavailable.
- DLSS detection stops scanning once it finds the module, including stock DLSS 3. If the module is missing, STQC retries up to three times per configuration. Changing the upscaler or Frame Generation setting triggers a new check.
- When you disable upscaler protection in menus, STQC restores only the setting it changed.
- Added validation and error handling to the BA2 scan that identifies signs and kiosks.

#### INI, Gameplay Options, and saves

- `STQC.ini` sets the initial values. Loading a save no longer overwrites manual edits with older menu settings.
- Papyrus sends only the STQC options you change. For example, changing mip bias preserves the texture quality set in the INI.
- Removed duplicate startup synchronization. STQC processes simultaneous changes in sequence and retries failed updates or saves on the next sync.
- The fallback texture quality is now **2 — Low (1K)**. STQC reports a profile as applied only when all 19 settings are accepted.
- Improved support for Unicode paths, UTF-8 files with a byte order mark (BOM), and concurrent writes that preserve NTFS hardlinks.
- Numeric values default to decimal, accept hexadecimal with a `0x` prefix, and reject invalid suffixes. The log level now follows `bDebugLog`.

#### Diagnostics and native code

- Strengthened checks of game instructions before hook installation. STQC records original function targets before redirecting calls.
- Mip selection hooks preserve additional registers. If installation fails, STQC attempts to roll back the entire set of mip selection patches.
- BA2 scanning and freeze diagnostics now use the Windows thread pool. STQC avoids releasing the DXGI adapter during DLL teardown.
- The optional `bFreezeStackSampler` diagnostic records each sampled thread's instruction address instead of walking its call stack while the thread is suspended. It remains off by default.
- The menu diagnostics counter now updates only when debug logging is enabled.

#### Localization, packaging, and builds

- Corrected the English, Brazilian Portuguese, and Russian descriptions of automatic streaming speed: **Low +64 MB** and **Medium +48 MB** per cycle, with **512 MB** of fast eviction. Only the descriptions changed.
- Updated INI comments and preset documentation, clarified menu VRAM thresholds, and corrected the ESM author credit (`alexhcx`).
- Hotfix ZIPs include `Data/` at the root. The ESM filename stays the same to preserve references in existing saves.
- The build pins public dependency versions, supports local sources, and allows incremental builds. Updated Visual Studio detection and UTF-8 support in the build scripts.
- Building the ESM and BA2 no longer requires private scripts. The generator updates `spriggit/` without deleting user folders and checks the plugin name before overwriting records.
- Packaging uses a temporary folder to keep stale files out of the archive. The build installs files into the game only when you pass `-DeployToData`.
- Separated utilities for engine settings, file paths, module metadata, and hook code generation. Added local exports and offline dependencies to `.gitignore`.
- Added `build-sfse.ps1 -CheckConfig` to test INI parsing, concurrent saves, and hardlink preservation.

### Validation and known limitations

- All 32 signatures matched the Starfield **1.16.244.0** executable on disk. A clean post-merge build of `master` passed the INI tests and produced three compiled Papyrus scripts and 30 localization tables. All 550 localized entries matched Hotfix 3.
- OptiScaler detection was tested with renamed copies of OptiScaler **0.9.5** and with Windows DLLs. This test did not measure in-game stability.
- Older saves may display menu values that differ from the INI until you change them. The available Papyrus API can read these options but cannot update the menu directly.
- The current CommonLibSF version does not expose a valid ID for the optional quit-to-desktop event. Streamline's internal locking and long delays in main-thread display tasks still need in-game testing.

Technical details and test plan: [STQC 3.1.2 review (Portuguese)](docs/revisao-3.1.2.md).
