	// Copyright (C) 2026  alexhcx

    //This program is free software: you can redistribute it and/or modify
    //it under the terms of the GNU General Public License as published by
    //the Free Software Foundation, either version 3 of the License, or
    //(at your option) any later version.

    //This program is distributed in the hope that it will be useful,
    //but WITHOUT ANY WARRANTY; without even the implied warranty of
    //MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    //GNU General Public License for more details.

	//You should have received a copy of the GNU General Public License
    //along with this program.  If not, see <https://www.gnu.org/licenses/>.

	//Source code: https://github.com/Alexhcx/STQC-Starfield-Texture-Quality-Control
	//Email me: ale.df.hc@gmail.com

#pragma once

#include "HeapTuner.h"

namespace STQC
{
	struct Settings
	{
		bool enabled{ true };
		bool autoSaveFromMenu{ true };
		bool debugLog{ true };

		// Integrated Menu Lag Fix: pauses ScreenSizeBasedLOD worker while pause/inventory
		// menus are open + short cooldown after closing (auto-bypassed under >=90% VRAM pressure).
		bool         enableMenuLagFix{ true };
		std::int32_t menuLagCooldownMs{ 300 };

		// Automatic DXGI VRAM Watchdog (Anti-1-FPS): polls IDXGIAdapter3::QueryVideoMemoryInfo
		// and temporarily increases degradeOffset if VRAM reaches/exceeds DXGI Budget so WDDM
		// never traps render targets in PCIe System RAM.
		bool         enableVramWatchdog{ true };
		std::int32_t vramWatchdogHoldMs{ 3000 };

		// v3.0.1NV Emergency GPU/VRAM/RenderGraph/Upscaler Purge (Hotkey + Auto-Lockup):
		// Default hotkey 121 (0x79 = F10); set to 0 to disable manual hotkey.
		// Gameplay frames >=280 ms increase a leaky-bucket score (trigger at 4; 20s cooldown).
		// iPurgeDlssStrategy:
		//   0 = Legacy (toggle uiUpscalingTechnique without touching Frame Generation)
		//   1 = Ordered 4-Stage Reset [Default] (FG=0 -> Texture Flush -> DLSS->CAS -> CAS->DLSS ->
		//       FG=1 while textures stay held -> Release textures; used for both Auto-Purge & F10)
		//   2 = Safe Nudge (opt-in: never toggle DLSS/FG; flush textures + RenderGraph + resScale nudge)
		std::int32_t purgeHotkeyVK{ 121 };
		bool         autoPurgeOnLockup{ true };
		std::int32_t purgeDlssStrategy{ 1 };

		// Optional diagnostic Freeze Stack-Sampler (default OFF):
		// Briefly suspends sampled threads to read the instruction pointer (no stack unwind).
		// Diagnostic only: thread suspension can itself interfere with synchronization.
		bool freezeStackSampler{ false };

		// v2.0 Experimental Smart Per-Texture Pixel Cap:
		// Caps only textures larger than the preset's pixel ceiling (512px/1K/2K), leaving
		// smaller textures at native Mip 0.
		bool enableSmartPixelCap{ true };

		// v3.3.3 Asymmetric SmartCap for low-frequency PBR auxiliary maps (_rough, _metal, _ao,
		// _gloss, _spec, _cavity, _translucency, _subsurface/_sss, _coat): drops non-Hero/non-Signage
		// auxiliary lighting masks by +1 extra mip (512px on Low 1K, 1K on Medium 2K, 2K on High/Ultra)
		// to save texture VRAM with virtually zero perceptual sharpness loss.
		bool smartCapPbrAuxMaps{ true };

		// v3.3.4 Safe Close-Up-Protected Mesh VRAM Guard:
		// Dynamically tightens Starfield's distant/mid-far mesh streaming thresholds (M[1..3] at
		// 0x145E76548..0x145E76554) under VRAM pressure while keeping bNoMeshesUpgradeLimits=true
		// and protecting close-up meshes (M[0]) so stairs, doors, walls, and NPCs never collapse.
		//   0 = Off (vanilla mesh LOD streaming thresholds)
		//   1 = Auto [Default]: active on <=8 GB GPUs or Conservative/Safe/Low-Med presets
		//   2 = Always On
		std::int32_t meshVramGuard{ 1 };

		// v2.0-exp3 Signage/Kiosk/Billboard protection on Very Low (512px):
		// Keeps readable signage, kiosks, billboards, posters, screens, terminals, decals,
		// magazines, murals, and UI at 1K preset quality when using Very Low (512px).
		// Presets above 1K (Medium 2K, High 4K Safe, Ultra 4K+) continue scaling up normally.
		bool protectSignageOnVeryLow{ true };

		// v3.2 P2 Hero Priority Protection Tiers:
		// Protects focal assets against aggressive mip caps (promotes to 1K on Very Low,
		// 2K on Low while VRAM is healthy), shields them from Swap-Mode donor eviction,
		// and resists the first +1 watchdog relief step.
		// With cameraAwareTextures=true:
		//   - Both 1st & 3rd person: NPC/player faces, eyes, heads, ship cockpits.
		//   - 1st person: weapons.
		//   - 3rd person: spacesuits, helmets, packs, clothes/apparel.
		bool protectHeroTextures{ true };

		// v3.3 Camera-Aware 1st-Person vs 3rd-Person Texture Control:
		// Automatically detects RE::PlayerCamera state (1st vs 3rd person) to swap Hero
		// protection between weapons (1st person) and player spacesuits/apparel (3rd person),
		// and applies independent distance-reach multipliers (default 1.00x 1P, 1.25x 3P to
		// compensate for the 2-4 m pulled-back 3rd-person camera; auto-clamped <=1.0x under
		// >=88% VRAM pressure).
		bool  cameraAwareTextures{ true };
		float firstPersonReachScale{ 1.00f };
		float thirdPersonReachScale{ 1.25f };

		// v3.3.6 Smooth Distance Reach Transitions:
		// Uses a non-linear progressive ring curve on Near presets (< 1.0x) so Ring 0 (Mip 0,
		// ~75% of texture VRAM) stays tight while Rings 1-3 stage cleanly 1 mip at a time,
		// combined with 1.2s on-screen downgrade hysteresis & 1-mip step-down while VRAM is
		// healthy (bypassed immediately for off-screen textures or high VRAM / Watchdog panic).
		bool smoothDistanceTransitions{ true };

		// v3.2 P2 Texture Clarity & Filtering:
		//  - upscalerAwareMipBias: prevents temporal shimmer when DLSS/FSR/XeSS render scale is low
		//    by clamping total effective bias (log2(renderScale) + fMipBiasOffset) >= -1.50.
		//  - forceAnisotropic: 0 = leave game setting untouched, 1..16 = enforce fMaxAnisotropy:Display
		//    and live-rebuild Starfield's global anisotropic D3D12 samplers.
		//  - forceLayeredAnisotropic: enforces bLayeredMaterialAllSamplersForceUseAnisotropic:Display=1
		//    so oblique layered floors, terrain, and ship hulls stay crisp.
		bool         upscalerAwareMipBias{ true };
		std::int32_t forceAnisotropic{ 16 };
		bool         forceLayeredAnisotropic{ true };

		// v3.2 P2 Loose .DDS Staging Cache policy (bCacheStagingBuffer:Textures):
		//   0 = Auto [Default]: off on <=8 GB VRAM policy or <24 GB system RAM (saves GBs of RAM),
		//       on for Aggressive/High VRAM policies on >=24 GB RAM systems.
		//   1 = Off (always free CPU staging buffer after GPU upload; saves RAM on loose DDS packs)
		//   2 = On  (keep CPU staging buffer cached in RAM for instant loose DDS re-upgrades)
		std::int32_t looseDdsStagingCache{ 0 };

		// v3.2.1 Opt-in only (default OFF / vanilla false):
		// Bethesda ships bDynamicResidency:Textures = false; its loose-DDS codepath
		// (0x142A09010 / 0x142A09400) can crash on save load with modded/non-standard .dds files.
		bool looseDdsDynamicResidency{ false };

		// v3.0.0NV Keep Upscaler Active in Menus (0=Off/Vanilla, 1=Always On, 2=Auto [Default]):
		//   0 = Vanilla bTempMenusCanDisableUpscalers=1 (crisp 100% native 3D menu previews)
		//   1 = Always keep upscaler active in menus (bTempMenusCanDisableUpscalers=0)
		//   2 = Auto [Default]: protect all temporal upscalers and active Frame Generation.
		std::int32_t keepUpscalerInMenus{ 2 };

		// Defaults calibrated for smooth 6-8 GB VRAM gameplay (including New Atlantis):
		// 0=Vanilla, 1=VeryLow(512), 2=Low(1K/6-8GB default), 3=Medium(2K/8GB), 4=High(4KSafe), 5=Ultra(4K+Mid)
		std::int32_t textureQuality{ 2 };

		// INI-only (not in Gameplay Options):
		// 0=Vanilla(34MB/2.0ms, Default), 1=Vanilla(34MB), 2=Fast(128/512MB), 3=VeryFast(256/512MB), 4=Instant(512MB)
		std::int32_t streamingSpeed{ 0 };

		// INI-only (not in Gameplay Options):
		// 0=Vanilla(128/512MB, Default; 128/192MB with nvSTFix), 1=Conservative(4-6GB), 2=Safe(8GB), 3=Aggressive(10-12GB), 4=HighVRAM(16GB+ Safe), 5=IgnoreLimit(24GB+/Unsafe)
		std::int32_t vramPolicy{ 0 };

		// 0=Soft(+0.50), 1=Default(0.00), 2=Sharp(-0.25, 8GB default), 3=VerySharp(-0.50), 4=Max(-0.75)
		std::int32_t mipBias{ 2 };

		// 0=apply preset, 1=exempt native 4K+ in space [default], 2=exempt native 4K+ everywhere.
		std::int32_t largeTextureOverride{ 1 };

		// v3.3 Distance / Reach Multiplier:
		// 0=Auto/Preset, 1=UltraNear(0.35x), 2=VeryNear(0.50x), 3=Near(0.65x), 4=Balanced(1.0x), 5=Far(1.5x), 6=UltraFar(2.0x)
		std::int32_t distanceReach{ 0 };

		// v3.4.0 D3D12 Heap Slab & Reflection Probe VRAM Tuner ([HeapTuner] and [Reflections] in STQC.ini).
		// Self-contained subsystem; every option is independently configurable or disableable via INI.
		HeapTuner::Options heapTuner{};
	};

	class Config
	{
	public:
		[[nodiscard]] static Config& GetSingleton() noexcept;

		void                   Load();
		bool                   Save() const;
		[[nodiscard]] Settings GetSnapshot() const;

		// -1 preserves a field that was not part of the Gameplay Options event.
		bool UpdateFromGameplayOptions(
			std::int32_t a_textureQuality,
			std::int32_t a_streamingSpeed,
			std::int32_t a_vramPolicy,
			std::int32_t a_mipBias,
			std::int32_t a_largeTextureOverride = -1,
			std::int32_t a_distanceReach = -1);

	private:
		Config() = default;
		[[nodiscard]] static std::filesystem::path GetIniPath();

		mutable std::mutex _ioMutex;
		mutable std::mutex _mutex;
		Settings           _settings{};
	};
}
