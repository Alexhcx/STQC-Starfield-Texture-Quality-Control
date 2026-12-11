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
		// bAutoPurgeOnLockup = 1 automatically triggers Purge if 4 consecutive slow frames (>=420 ms)
		// occur during active gameplay (outside loading & pause menus, strict 20s cooldown).
		// iPurgeDlssStrategy:
		//   0 = Legacy (toggle uiUpscalingTechnique without touching Frame Generation)
		//   1 = Ordered 4-Stage Reset [Default] (FG=0 -> Texture Flush -> DLSS->CAS -> CAS->DLSS ->
		//       FG=1 while textures stay held -> Release textures; used for both Auto-Purge & F10)
		//   2 = Safe Nudge (opt-in: never toggle DLSS/FG; flush textures + RenderGraph + resScale nudge)
		std::int32_t purgeHotkeyVK{ 121 };
		bool         autoPurgeOnLockup{ true };
		std::int32_t purgeDlssStrategy{ 1 };

		// Optional diagnostic Freeze Stack-Sampler (default OFF):
		// When enabled, captures call stacks (Module+RVA) of Main/Streamer/Hot threads + RAM/Commit
		// whenever active gameplay freezes for >= 1.15s so the exact stalling function is logged.
		bool freezeStackSampler{ false };

		// v2.0 Experimental Smart Per-Texture Pixel Cap:
		// Caps only textures larger than the preset's pixel ceiling (512px/1K/2K), leaving
		// smaller textures at native Mip 0.
		bool enableSmartPixelCap{ true };

		// v2.0-exp3 Signage/Kiosk/Billboard protection on Very Low (512px):
		// Keeps readable signage, kiosks, billboards, posters, screens, terminals, decals,
		// magazines, murals, and UI at 1K preset quality when using Very Low (512px).
		// Presets above 1K (Medium 2K, High 4K Safe, Ultra 4K+) continue scaling up normally.
		bool protectSignageOnVeryLow{ true };

		// v3.0.0NV Keep Upscaler Active in Menus (0=Off/Vanilla, 1=Always On, 2=Auto [Default]):
		//   0 = Vanilla bTempMenusCanDisableUpscalers=1 (crisp 100% native 3D menu previews)
		//   1 = Always keep upscaler active in menus (bTempMenusCanDisableUpscalers=0)
		//   2 = Auto [Default]: automatically sets bTempMenusCanDisableUpscalers=0 when NVIDIA
		//       DLSS Override or DLSS 4+ on legacy Streamline 2.2 is detected to prevent
		//       post-menu DLSS context churn & VRAM spikes; preserves vanilla otherwise.
		std::int32_t keepUpscalerInMenus{ 2 };

		// Defaults calibrated for smooth 6-8 GB VRAM gameplay (including New Atlantis):
		// 0=Vanilla, 1=VeryLow(512), 2=Low(1K/6-8GB default), 3=Medium(2K/8GB), 4=High(4KSafe), 5=Ultra(4K+Mid)
		std::int32_t textureQuality{ 2 };

		// 0=Auto (Low 1K / Medium 2K -> +128/-512 MB/iter), 1=34 MB, 2=128/512 MB, 3=256/512 MB, 4=512 MB
		std::int32_t streamingSpeed{ 0 };

		// 0=Auto, 1=Conservative(4-6GB), 2=Safe(8GB), 3=Aggressive(10-12GB), 4=HighVRAM(16GB+ Safe), 5=IgnoreLimit(24GB+/Unsafe)
		std::int32_t vramPolicy{ 0 };

		// 0=Soft(+0.50), 1=Default(0.00), 2=Sharp(-0.25, 8GB default), 3=VerySharp(-0.50), 4=Max(-0.75)
		std::int32_t mipBias{ 2 };
	};

	class Config
	{
	public:
		[[nodiscard]] static Config& GetSingleton() noexcept;

		void                   Load();
		bool                   Save() const;
		[[nodiscard]] Settings GetSnapshot() const;

		// Updates in-memory settings from Gameplay Options (clamped). Returns true if values changed.
		bool UpdateFromGameplayOptions(
			std::int32_t a_textureQuality,
			std::int32_t a_streamingSpeed,
			std::int32_t a_vramPolicy,
			std::int32_t a_mipBias);

	private:
		Config() = default;
		[[nodiscard]] static std::filesystem::path GetIniPath();

		mutable std::mutex _ioMutex;
		mutable std::mutex _mutex;
		Settings           _settings{};
	};
}
