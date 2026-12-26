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
	struct EngineTextureProfile;
	struct DlssRuntimeInfo
	{
		std::uint32_t upscalingTech{ 0 };      // 1=Off, 2=CAS, 4=DLSS, 8=FSR2, 16=FSR3, 32=XeSS
		std::uint32_t frameGenTech{ 0 };       // 0=Off, 1=DLSS-G, 2=FSR3-FG
		bool          dlssActive{ false };
		bool          dlssFrameGenActive{ false };
		bool          fsr3FrameGenActive{ false };
		bool          anyFrameGenActive{ false };     // true for DLSS-G (1) OR FSR3-FG (2)
		bool          optiScalerDetected{ false };    // Loaded OptiScaler.dll or confirmed renamed module
		bool          dlssModuleLoaded{ false };
		bool          driverOverrideActive{ false };  // Loaded from ProgramData\NVIDIA\NGX\...
		bool          isDlss4Transformer{ false };    // nvngx_dlss major >= 310 (DLSS 4 / 4.5+)
		bool          isLegacyStreamline{ false };    // sl.dlss / sl.interposer <= 2.2.x
		std::uint32_t dlssMajor{ 0 };
		std::uint32_t dlssMinor{ 0 };
		std::uint32_t dlssPatch{ 0 };
		bool          dlssgDriverOverrideActive{ false };
		std::uint32_t dlssgMajor{ 0 };
		std::uint32_t dlssgMinor{ 0 };
		std::uint32_t dlssgPatch{ 0 };
		std::uint32_t slMajor{ 0 };
		std::uint32_t slMinor{ 0 };
		std::uint32_t slPatch{ 0 };
		bool          xessModuleLoaded{ false };
		std::uint32_t xessMajor{ 0 };
		std::uint32_t xessMinor{ 0 };
		std::uint32_t xessPatch{ 0 };

		[[nodiscard]] constexpr const char* UpscalerName() const noexcept
		{
			switch (upscalingTech) {
			case 1u:
				return "Off";
			case 2u:
				return "CAS";
			case 4u:
				return "DLSS";
			case 8u:
				return "FSR2";
			case 16u:
				return "FSR3";
			case 32u:
				return "XeSS";
			default:
				return "Unknown";
			}
		}

		// v3.1.1: Protect ALL temporal upscalers (DLSS/FSR2/FSR3/XeSS/OptiScaler) and active Frame Generation
		// from Starfield's bTempMenusCanDisableUpscalers=1 menu churn (prevents libxess.dll v1.2 async-pipeline
		// VRAM leaks as well as FSR3 and DLSS 4 / Streamline 2.2 post-menu lockups).
		[[nodiscard]] constexpr bool NeedsOverrideProtection() const noexcept
		{
			return (upscalingTech > 2u) || anyFrameGenActive;
		}
	};

	struct NvSTFixRuntimeInfo
	{
		bool          detected{ false };
		bool          interopAvailable{ false };
		std::uint32_t apiVersion{ 0 };
		bool          physicalClampActive{ false };
		bool          residencyPrioActive{ false };
		bool          demoteTexturesActive{ false };
		std::uint32_t physicalReserveMiB{ 0 };

		// API v2 fields (populated by nvSTFix v0.5.4+; synthesized conservatively on v1)
		bool          shimActive{ false };
		bool          streamline214Active{ false };
		bool          dlssgActive{ false };
		bool          dlssgRetainActive{ false };
		bool          uiRecompositionActive{ false };
		bool          nvmlTelemetryValid{ false };
		std::uint32_t physUsedMiB{ 0 };
		std::uint32_t physTotalMiB{ 0 };
		std::uint32_t physFreeMiB{ 0 };
		std::uint32_t demotedMiB{ 0 };
		std::uint32_t effectiveBudgetMiB{ 0 };
		std::uint32_t effectiveOtherMiB{ 0 };
	};

	class EngineHooks
	{
	public:
		// Installs native Starfield.exe hooks (with runtime byte-signature verification):
		//  1. BA2 texture metadata capture (0x1424C2318 -> 0x1428FAF60) + BindTextureDescriptor
		//     (0x1428F9353 / 0x1428F9608 -> 0x142A087B0) for v2.0 Smart Per-Texture Pixel Cap.
		//  2. DegradeLevel_Calc1/2/3 hooks enforcing uniform distance curves + Smart Pixel Cap.
		//  3. Surgical SortLODs texture-decay guard (0x142A481AD) fixing Bethesda's missing
		//     bMenuOpen (LODState+0x38C3) check for textures so menus never decay world textures
		//     to 0.0f while 3D preview textures (spacesuits, planets, weapons) still stream to 4K.
		//  4. ScreenSizeBasedLOD::Tick hook (DXGI VRAM Watchdog + Hidden VRAM compensation +
		//     DLSS Override runtime guard + cooldown refresh + fallback pause).
		// Call in SFSE_PLUGIN_LOAD so 100% of textures loaded from boot are tracked.
		static void Install();

		// Initializes DXGI IDXGIAdapter3 VRAM monitoring & passive DLSS detector (call in kPostDataLoad).
		static void InitWatchdog();
		static void StopBackgroundWork() noexcept;

		// Passively inspects loaded DLSS/Streamline modules (nvngx_dlss.dll / ProgramData\NVIDIA\NGX)
		// and engine upscaler settings. Safe to call at kPostDataLoad, Apply(), and gameplay.
		static DlssRuntimeInfo RefreshDlssRuntimeInfo(bool a_logDetails = false) noexcept;

		// Returns the most recently cached passive DLSS runtime snapshot.
		[[nodiscard]] static DlssRuntimeInfo GetCachedDlssRuntimeInfo() noexcept;

		// Queries nvSTFix.dll (v0.4.6+) native C-ABI interop state (NVML physical budget clamp
		// and D3D12 texture heap residency priority) so STQC avoids double-subtracting VRAM
		// margins or fighting WDDM residency priorities when both mods are installed together.
		static NvSTFixRuntimeInfo RefreshNvSTFixInterop(bool a_logDetails = false) noexcept;

		// Returns the most recently cached nvSTFix interop snapshot.
		[[nodiscard]] static NvSTFixRuntimeInfo GetCachedNvSTFixInterop() noexcept;

		// Registers the RE::UI MenuOpenCloseEvent sink used by Menu Decay Fix / fallback Menu Lag Fix.
		// Safe to call multiple times (registers once when RE::UI singleton becomes available).
		static void RegisterMenuSink();

		// Clears tracked open-menu state (e.g. on TESLoadGameEvent).
		static void ResetMenuState();

		// Returns true while Papyrus should keep sampling the player's space state.
		static bool UpdateSpaceState(bool a_inSpace) noexcept;

		// Updates the live degrade mode applied by DegradeLevel_Calc1/2/3 hooks:
		//  - a_capTier: -1 = uniform offset mode (Vanilla/High/Ultra),
		//                0 = 512px Smart Cap, 1 = 1K Smart Cap, 2 = 2K Smart Cap.
		//  - a_fallbackOffset: used when a_capTier < 0, smart cap is disabled, or a handle is untracked.
		//  - a_protectSignageOnVeryLow: when true and a_capTier == 0, signage/kiosk/billboard/poster/screen
		//    textures stay at 1K preset quality (tier 1) instead of dropping to 512px.
		//  - a_allowWarmOffscreenCache: when true on 16 GB+ GPUs (DXGI budget >= 13 GB), keeps off-screen
		//    textures warm at Mip 1 (or Mip 2 under moderate load) instead of evicting to Mip 3, filling
		//    14-17 GB smoothly and eliminating camera-turn pop-in while strictly obeying DXGI headroom.
		static void SetDegradeMode(
			std::int32_t a_capTier,
			std::int32_t a_fallbackOffset,
			bool         a_smartCapEnabled,
			bool         a_protectSignageOnVeryLow,
			bool         a_allowWarmOffscreenCache = false,
			std::int32_t a_largeTextureMode = 0,
			bool         a_protectHeroTextures = true,
			bool         a_smartCapPbrAux = false) noexcept;

		// Configures the integrated Menu Decay Fix (or legacy PauseMenu fallback if surgical hook didn't match).
		static void SetMenuLagFixConfig(bool a_enabled, std::uint32_t a_cooldownMs, bool a_debugLog) noexcept;

		// Configures the automatic DXGI VRAM Watchdog (Anti-1-FPS WDDM paging relief).
		static void SetVramWatchdogConfig(bool a_enabled, std::uint32_t a_holdMs, bool a_debugLog) noexcept;

		// v3.3.4 Safe Close-Up-Protected Mesh VRAM Guard (dynamically tightens distant mesh LOD streaming
		// thresholds under VRAM pressure while keeping close-up meshes protected at LOD 0).
		static void SetMeshVramGuardConfig(bool a_active, bool a_debugLog) noexcept;

		// v3.3 Camera-Aware 1st-Person vs 3rd-Person texture & distance reach control
		// (+ v3.3.6 Smooth Distance Reach Transitions).
		static void SetCameraReachConfig(
			bool                        a_enabled,
			float                       a_firstPersonScale,
			float                       a_thirdPersonScale,
			const std::array<float, 4>& a_baseScreenSize,
			const std::array<float, 4>& a_baseLodDist,
			bool                        a_debugLog,
			float                       a_baseReachScale = 1.0f,
			bool                        a_smoothTransitions = true) noexcept;

		// Returns the number of streaming settings written or queued for restoration after purge.
		static std::uint32_t ApplyStreamingBudget(const EngineTextureProfile& a_profile) noexcept;
		static void RestoreMemoryPosturingIfNeeded() noexcept;
		static bool SetKeepUpscalerInMenusMode(std::int32_t a_mode) noexcept;
		static bool RebuildAnisotropicSamplers(float a_maxAniso) noexcept;
		[[nodiscard]] static std::uint64_t GetTotalSystemRamMB() noexcept;
		[[nodiscard]] static std::uint64_t GetDedicatedVramMB() noexcept;

		// Configures Emergency GPU/VRAM/RenderGraph/Upscaler Purge (manual VK hotkey, auto-lockup, DLSS strategy).
		static void SetPurgeConfig(std::int32_t a_vkCode, bool a_autoOnLockup, std::int32_t a_dlssStrategy = 1) noexcept;

		// Enables/disables the optional diagnostic Freeze Stack-Sampler background watcher.
		static void SetFreezeStackSamplerEnabled(bool a_enabled) noexcept;

		// Logs a 1-line summary of tracked textures by native resolution tier (4K+, 2K, 1K, <=512px).
		static void LogSmartCapStats(std::string_view a_reason);

		[[nodiscard]] static bool AreDegradeHooksActive() noexcept;
		[[nodiscard]] static bool AreSmartCapHooksActive() noexcept;
		[[nodiscard]] static bool IsMenuDecayFixActive() noexcept;
		[[nodiscard]] static bool IsMenuLagFixActive() noexcept;
		[[nodiscard]] static bool IsVramWatchdogActive() noexcept;
	};
}
