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

#include "TextureController.h"
#include "EngineHooks.h"
#include "EngineSettings.h"

#include <cmath>

namespace STQC
{
	namespace
	{
		template <class T>
		bool WriteSetting(std::string_view a_key, T a_value, bool a_debugLog)
		{
			auto* setting = FindEngineSetting(a_key);
			if (!setting) {
				REX::WARN("STQC: Engine INI setting '{}' not found in INISettingCollection!", a_key);
				return false;
			}

			if (!setting->Is<T>()) {
				REX::WARN("STQC: Engine INI setting '{}' type mismatch (type={}).",
					a_key, static_cast<int>(setting->GetType()));
				return false;
			}

			const T prev = setting->GetValue(a_value);
			if (!setting->SetValue(a_value)) {
				REX::WARN("STQC: Failed to write '{}'.", a_key);
				return false;
			}

			if (a_debugLog) {
				if constexpr (std::is_same_v<T, float>) {
					REX::DEBUG("STQC:   {} : {:.4f} -> {:.4f}", a_key, prev, a_value);
				} else {
					REX::DEBUG("STQC:   {} : {} -> {}", a_key, prev, a_value);
				}
			}
			return true;
		}
	}

	TextureController& TextureController::GetSingleton() noexcept
	{
		static TextureController instance;
		return instance;
	}

	EngineTextureProfile TextureController::ResolveProfile(const Settings& a_settings) noexcept
	{
		EngineTextureProfile p{};

		// 1. Base preset (0..5)
		// NOTE (v1.2):
		//  - fLODDegradeDistance0..3:LOD is ASCENDING in Starfield.exe (vanilla: 12.5, 25, 50, 100m).
		//  - Every preset now shares the EXACT SAME distance & screen-size curve so objects at
		//    the same distance degrade uniformly across all presets (no kiosk/flag/billboard inversion).
		//  - Resolution tiering is applied cleanly via native DegradeLevel_Calc1/2/3 offset hooks
		//    (VeryLow=+3, Low=+2, Medium=+1, High/Vanilla=0, Ultra=-1), while limitStreamer stays
		//    false so mip chains are never permanently truncated at load time.
		const bool hooksActive = EngineHooks::AreDegradeHooksActive();
		p.degradeScreenSize    = { 0.10f, 0.05f, 0.025f, 0.0125f };
		p.lodDegradeDistance   = { 12.5f, 25.0f, 50.0f, 100.0f };

		switch (std::clamp(a_settings.textureQuality, 0, 5)) {
		case 0:  // Dynamic (Vanilla Bethesda defaults verified from Starfield.exe v1.16.244)
			p.presetName              = "Dynamic (Vanilla)";
			p.limitStreamer           = false;
			p.streamMaximumSizePixels = 4194304;  // 2048 * 2048
			p.defaultDegradeLevel     = 3;
			p.smartCapTier            = -1;
			p.degradeOffset           = 0;
			p.maxIncreasePerIterMB    = 34;
			p.minDecreasePerIterMB    = 34;
			p.ignoreGPUBudget         = false;
			p.minimumFreeBudgetMB     = 128;
			p.underBudgetThresholdMB  = 512;
			p.upgradeTargetPercent    = 0.65f;
			break;

		case 1:  // Very Low (512px Smart Cap / 4 GB VRAM) — caps >512px to 512px, keeps signage/hero at 1K
			p.presetName              = "Very Low (512px Smart Cap / 4 GB)";
			p.limitStreamer           = false;
			p.streamMaximumSizePixels = (a_settings.enableSmartPixelCap && (a_settings.protectSignageOnVeryLow || a_settings.protectHeroTextures))
			                                ? 1048576u   // 1024 * 1024 so protected 1K signage/hero textures are never truncated
			                                : 262144u;   // 512 * 512
			p.defaultDegradeLevel     = 3;
			p.smartCapTier            = 0;
			p.degradeOffset           = 3;
			if (!hooksActive) {
				p.degradeScreenSize = { 10.0f, 10.0f, 10.0f, 0.08f };
			}
			p.maxIncreasePerIterMB   = 48;
			p.minDecreasePerIterMB   = 512;
			p.ignoreGPUBudget        = false;
			p.minimumFreeBudgetMB    = 1024;
			p.underBudgetThresholdMB = 1536;
			p.upgradeTargetPercent   = 0.72f;
			break;

		case 2:  // Low (1K Smart Cap / 6-8 GB VRAM) [Default] — caps >1K to 1K, keeps <=1K native Mip 0 & Hero 2K
		default:
			p.presetName              = "Low (1K Smart Cap / 6-8 GB Default)";
			p.limitStreamer           = false;
			p.streamMaximumSizePixels = (a_settings.enableSmartPixelCap && a_settings.protectHeroTextures)
			                                ? 4194304u   // 2048 * 2048 so Hero textures (weapons/faces/cockpits) can promote to 2K
			                                : 1048576u;  // 1024 * 1024
			p.defaultDegradeLevel     = 2;
			p.smartCapTier            = 1;
			p.degradeOffset           = 2;
			if (!hooksActive) {
				p.degradeScreenSize = { 10.0f, 10.0f, 0.08f, 0.03f };
			}
			p.maxIncreasePerIterMB   = 64;
			p.minDecreasePerIterMB   = 512;
			p.ignoreGPUBudget        = false;
			p.minimumFreeBudgetMB    = 768;
			p.underBudgetThresholdMB = 1280;
			p.upgradeTargetPercent   = 0.78f;
			break;

		case 3:  // Medium (2K Smart Cap / 8 GB VRAM) — caps ONLY 4K->2K, keeps <=2K native Mip 0
			p.presetName              = "Medium (2K Smart Cap / 8 GB VRAM)";
			p.limitStreamer           = false;
			p.streamMaximumSizePixels = 4194304;  // 2048 * 2048
			p.defaultDegradeLevel     = 1;
			p.smartCapTier            = 2;
			p.degradeOffset           = 1;
			if (!hooksActive) {
				p.degradeScreenSize = { 10.0f, 0.05f, 0.025f, 0.0125f };
			}
			// Moderate upload rate (+48 MB/iter) prevents +384 MB D3D12 staging bursts into Shared RAM
			// when upgrading thousands of 512px/1K textures to 2K on 8 GB GPUs.
			p.maxIncreasePerIterMB   = 48;
			p.minDecreasePerIterMB   = 512;
			p.ignoreGPUBudget        = false;
			p.minimumFreeBudgetMB    = 768;
			p.underBudgetThresholdMB = 1280;
			p.upgradeTargetPercent   = 0.78f;
			break;

		case 4:  // High (4K Safe / 10-12 GB VRAM) — uniform 0 mip offset (full mip0 close-up)
			p.presetName              = "High (4K Safe / 10-12 GB)";
			p.limitStreamer           = false;
			p.streamMaximumSizePixels = 16777216;  // 4096 * 4096
			p.defaultDegradeLevel     = 0;
			p.smartCapTier            = -1;
			p.degradeOffset           = 0;
			p.maxIncreasePerIterMB    = 256;
			p.minDecreasePerIterMB    = 512;
			p.ignoreGPUBudget         = false;
			p.minimumFreeBudgetMB     = 384;
			p.underBudgetThresholdMB  = 896;
			p.upgradeTargetPercent    = 0.85f;
			break;

		case 5:  // Ultra (4K+ Sharper Mid-Range / 16 GB+ Safe) — uniform -1 mip offset + 2x reach, DXGI-bounded
			p.presetName              = "Ultra (4K+ Mid-Range / 16 GB+ Safe)";
			p.limitStreamer           = false;
			p.streamMaximumSizePixels = 16777216;  // 4096 * 4096
			p.defaultDegradeLevel     = 0;
			p.smartCapTier            = -1;
			p.degradeOffset           = -1;
			// Expanded screen-size curve (2x-2.5x further full/mid-res reach) so 16-20 GB GPUs
			// fill 14-18 GB with sharper distant/mid-range textures while strictly obeying DXGI budget.
			p.degradeScreenSize       = { 0.05f, 0.025f, 0.0125f, 0.005f };
			p.maxIncreasePerIterMB    = 256;  // Smooth city streaming (no +512 MB bursts in Akila/New Atlantis)
			p.minDecreasePerIterMB    = 512;  // Rapid eviction to absorb 4K menu spikes cleanly
			p.ignoreGPUBudget         = false;
			p.minimumFreeBudgetMB     = 384;
			p.underBudgetThresholdMB  = 640;
			p.upgradeTargetPercent    = 0.90f;
			break;
		}

		// 2. Streaming Speed manual override (0 = Auto from preset)
		// NOTE (v1.2.1): Fast/VeryFast/Instant keep rapid eviction (512 MB/iter) so VRAM
		// pressure spikes from opening/closing menus clear in <1s instead of stalling at 1 FPS.
		switch (std::clamp(a_settings.streamingSpeed, 0, 4)) {
		case 1:
			p.maxIncreasePerIterMB = 34;
			p.minDecreasePerIterMB = 34;
			break;
		case 2:
			p.maxIncreasePerIterMB = 128;
			p.minDecreasePerIterMB = 512;
			break;
		case 3:
			p.maxIncreasePerIterMB = 256;
			p.minDecreasePerIterMB = 512;
			break;
		case 4:
			p.maxIncreasePerIterMB = 512;
			p.minDecreasePerIterMB = 512;
			break;
		case 0:
		default:
			break;
		}

		// 3. VRAM Budget Policy manual override (0 = Auto from preset)
		// NOTE (v2.1): High VRAM (16 GB+ Safe) bridges Aggressive (10-12 GB) and Ignore Limit (24 GB+):
		// it expands the screen-size curve for 2x-2.5x further full-res reach so 16-20 GB GPUs actually
		// utilize 14-18 GB of VRAM while strictly obeying DXGI budget (never overflowing into 30 FPS / hitches).
		switch (std::clamp(a_settings.vramPolicy, 0, 5)) {
		case 1:  // Conservative (4-6 GB VRAM: 1024/1536 MB headroom)
			p.ignoreGPUBudget        = false;
			p.minimumFreeBudgetMB    = 1024;
			p.underBudgetThresholdMB = 1536;
			p.upgradeTargetPercent   = 0.72f;
			if (a_settings.textureQuality == 5) {
				p.degradeScreenSize = { 0.10f, 0.05f, 0.025f, 0.0125f };
			}
			break;
		case 2:  // Safe (8 GB VRAM: 768/1280 MB headroom to absorb menu spikes)
			p.ignoreGPUBudget        = false;
			p.minimumFreeBudgetMB    = 768;
			p.underBudgetThresholdMB = 1280;
			p.upgradeTargetPercent   = 0.78f;
			if (a_settings.textureQuality == 5) {
				p.degradeScreenSize = { 0.10f, 0.05f, 0.025f, 0.0125f };
			}
			break;
		case 3:  // Aggressive (10-12 GB VRAM: 384/768 MB headroom, standard distance curve)
			p.ignoreGPUBudget        = false;
			p.minimumFreeBudgetMB    = 384;
			p.underBudgetThresholdMB = 768;
			p.upgradeTargetPercent   = 0.85f;
			if (a_settings.textureQuality == 5) {
				p.degradeScreenSize = { 0.10f, 0.05f, 0.025f, 0.0125f };
			}
			break;
		case 4:  // High VRAM (16 GB+ Safe: 384/640 MB headroom + 2x reach curve, strictly DXGI-bounded)
			p.ignoreGPUBudget        = false;
			p.minimumFreeBudgetMB    = 384;
			p.underBudgetThresholdMB = 640;
			p.upgradeTargetPercent   = 0.90f;
			if (a_settings.textureQuality >= 4) {
				p.degradeScreenSize = { 0.05f, 0.025f, 0.0125f, 0.005f };
			}
			break;
		case 5:  // Ignore Limit (24 GB+ / Unsafe: bIgnoreGPUBudget = 1, forces Mip 0 everywhere)
			p.ignoreGPUBudget        = true;
			p.minimumFreeBudgetMB    = 64;
			p.underBudgetThresholdMB = 256;
			p.upgradeTargetPercent   = 0.90f;
			break;
		case 0:
		default:
			break;
		}

		// 3b. v3.3 Texture Distance Reach multiplier:
		// 0=Auto/Preset, 1=UltraNear(0.35x), 2=VeryNear(0.50x), 3=Near(0.65x), 4=Balanced(1.0x), 5=Far(1.5x), 6=UltraFar(2.0x)
		// Only overrides screenSize/lodDist when hooks are active so fallback no-hook curves stay intact.
		if (hooksActive) {
			float reachScale = 0.0f;
			switch (std::clamp(a_settings.distanceReach, 0, 6)) {
			case 1:
				reachScale = 0.35f;
				break;
			case 2:
				reachScale = 0.50f;
				break;
			case 3:
				reachScale = 0.65f;
				break;
			case 4:
				reachScale = 1.00f;
				break;
			case 5:
				reachScale = 1.50f;
				break;
			case 6:
				reachScale = 2.00f;
				break;
			case 0:
			default:
				break;
			}
			if (reachScale > 0.0f) {
				p.distanceReachScale = reachScale;
				ComputeDistanceReachCurve(
					reachScale,
					a_settings.smoothDistanceTransitions,
					p.degradeScreenSize,
					p.lodDegradeDistance);
			} else {
				// Auto: reflect effective reach (Ultra/HighVRAM expands screenSize 2x)
				p.distanceReachScale = (p.degradeScreenSize[0] <= 0.06f) ? 2.0f : 1.0f;
			}
		}

		// Scale fTextureProcessTime:Textures (vanilla 2.0 ms QPC upload cutoff at 0x1428F7E40)
		// proportionally to the active streaming speed so fast presets aren't throttled.
		if (p.maxIncreasePerIterMB >= 512u) {
			p.textureProcessTimeMs = 8.0f;
		} else if (p.maxIncreasePerIterMB >= 256u) {
			p.textureProcessTimeMs = 6.0f;
		} else if (p.maxIncreasePerIterMB >= 128u) {
			p.textureProcessTimeMs = 4.0f;
		} else if (p.maxIncreasePerIterMB >= 64u) {
			p.textureProcessTimeMs = 2.5f;
		} else {
			p.textureProcessTimeMs = 2.0f;
		}
		// Keep step-in close-up upgrades responsive on Near presets (< 1.0x) with Smooth Transitions.
		if (a_settings.smoothDistanceTransitions && p.distanceReachScale < 1.0f) {
			p.textureProcessTimeMs = std::max(p.textureProcessTimeMs, 2.5f);
		}

		// v3.2.1: Keep bDynamicResidency:Textures at vanilla false by default because Bethesda's
		// disabled loose-DDS dynamic residency path (0x142A09010 / 0x142A09400) can crash on save
		// load with modded/non-standard .dds files. Opt-in only via bLooseDdsDynamicResidency = 1.
		p.dynamicResidency        = a_settings.looseDdsDynamicResidency;
		p.dynResMinimumSizePixels = 262144u;  // 512 * 512 (applied only when dynamicResidency is enabled)
		if (p.ignoreGPUBudget) {
			p.minimumTextureGpuSizeBytes = 524288u;  // 512 KB floor for 24 GB+ Ignore Limit
		} else if (p.underBudgetThresholdMB <= 640u && a_settings.textureQuality >= 4) {
			p.minimumTextureGpuSizeBytes = 262144u;  // 256 KB floor (~512px warm) for 16 GB+ High VRAM
		} else if (p.minimumFreeBudgetMB <= 384u) {
			p.minimumTextureGpuSizeBytes = 131072u;  // 128 KB floor for 10-12 GB Aggressive / Vanilla
		} else {
			p.minimumTextureGpuSizeBytes = 65536u;   // 64 KB floor (~256px) for 4-8 GB Conservative/Safe
		}
		const std::int32_t ddsCacheMode = std::clamp(a_settings.looseDdsStagingCache, 0, 2);
		const bool         tightVram    = p.minimumFreeBudgetMB >= 768u;
		if (ddsCacheMode == 1) {
			p.cacheStagingBuffer = false;
		} else if (ddsCacheMode == 2) {
			p.cacheStagingBuffer = true;
		} else {
			// Auto: free CPU staging buffers after upload on 4-8 GB VRAM policies or <24 GB RAM
			// (saves GBs of Private RAM for heavy loose .dds modlists; reloads cleanly from SSD).
			const bool hasAbundantRam = EngineHooks::GetTotalSystemRamMB() >= 24576ULL;
			p.cacheStagingBuffer      = hasAbundantRam && !tightVram;
		}

		// v3.3.1-streamline: Native interop with nvSTFix v0.4.6+.
		// When nvSTFix actively clamps Starfield's DXGI Local Budget to physical free VRAM
		// (already subtracting OS/DWM overhead + physical reserve, e.g. 850 MiB), Starfield's
		// TextureStreamer sees a physical-safe ceiling directly. Stacking STQC's unclamped DXGI
		// margins (768/1280 MiB) on top would double-subtract ~2 GB and pin engState=3 (OVER_BUDGET),
		// crushing textures to 512px/256px regardless of manual quality presets. Tighten margins to
		// physical-clamped values (128/192 MiB, or 256/384 MiB on Conservative/Very Low) AFTER
		// computing minimumTextureGpuSizeBytes and cacheStagingBuffer above.
		const auto nvst = EngineHooks::GetCachedNvSTFixInterop();
		if (nvst.physicalClampActive && !p.ignoreGPUBudget) {
			const bool conservativePolicy =
				(a_settings.vramPolicy == 1) ||
				(a_settings.vramPolicy == 0 && a_settings.textureQuality == 1);
			if (conservativePolicy) {
				p.minimumFreeBudgetMB    = std::min<std::uint32_t>(p.minimumFreeBudgetMB, 256u);
				p.underBudgetThresholdMB = std::min<std::uint32_t>(p.underBudgetThresholdMB, 384u);
			} else {
				p.minimumFreeBudgetMB    = std::min<std::uint32_t>(p.minimumFreeBudgetMB, 128u);
				p.underBudgetThresholdMB = std::min<std::uint32_t>(p.underBudgetThresholdMB, 192u);
			}
		}

		// v3.2 P2: Texture Clarity & Filtering
		p.maxAnisotropy           = (a_settings.forceAnisotropic > 0)
		                                ? static_cast<float>(std::clamp(a_settings.forceAnisotropic, 1, 16))
		                                : 0.0f;
		p.forceLayeredAnisotropic = a_settings.forceLayeredAnisotropic;

		// 4. Mipmap Sharpness / Bias (0..4; default 2 = -0.25)
		p.mipBiasEnabled = true;
		switch (std::clamp(a_settings.mipBias, 0, 4)) {
		case 0:
			p.mipBiasOffset = 0.50f;
			break;
		case 1:
			p.mipBiasOffset = 0.00f;
			break;
		case 2:
		default:
			p.mipBiasOffset = -0.25f;
			break;
		case 3:
			p.mipBiasOffset = -0.50f;
			break;
		case 4:
			p.mipBiasOffset = -0.75f;
			break;
		}

		return p;
	}

	bool TextureController::Apply(const Settings& a_settings, std::string_view a_reason)
	{
		std::scoped_lock lock{ _mutex };
		if (!a_settings.enabled) {
			EngineHooks::SetDegradeMode(-1, 0, false, false);
			EngineHooks::SetMenuLagFixConfig(false, 0, a_settings.debugLog);
			EngineHooks::SetVramWatchdogConfig(false, 3000, a_settings.debugLog);
			EngineHooks::SetCameraReachConfig(
				false,
				1.0f,
				1.0f,
				{ 0.10f, 0.05f, 0.025f, 0.0125f },
				{ 12.5f, 25.0f, 50.0f, 100.0f },
				false,
				1.0f,
				false);
			EngineHooks::RestoreMemoryPosturingIfNeeded();
			EngineHooks::SetKeepUpscalerInMenusMode(0);
			EngineHooks::SetFreezeStackSamplerEnabled(false);
			EngineHooks::SetPurgeConfig(0, false, 1);
			REX::INFO("STQC: Plugin disabled via STQC.ini (bEnabled = 0); skipping apply ({}).", a_reason);
			_ready.store(true, std::memory_order_release);
			return true;
		}

		if (!RE::INISettingCollection::GetSingleton()) {
			REX::ERROR("STQC: INISettingCollection singleton is null during '{}'.", a_reason);
			return false;
		}

		const auto nvstInfo = EngineHooks::RefreshNvSTFixInterop(false);
		const auto p        = ResolveProfile(a_settings);
		const bool dbg      = a_settings.debugLog;

		// v3.1.1: Passive Upscaler/FG check + Universal Auto KeepUpscalerInMenus
		// Read upscaler info before writing MipBias so Upscaler-Aware MipBias can clamp extreme
		// negative offsets on aggressive DLSS/FSR/XeSS render scales (prevents temporal shimmer).
		const auto         dlssInfo         = EngineHooks::GetCachedDlssRuntimeInfo();
		const std::int32_t keepUpscalerMode = std::clamp(a_settings.keepUpscalerInMenus, 0, 2);
		const bool upscalerKeptInMenus = EngineHooks::SetKeepUpscalerInMenusMode(keepUpscalerMode);

		float effectiveMipBias = p.mipBiasOffset;
		bool  mipBiasClamped   = false;
		if (a_settings.upscalerAwareMipBias && dlssInfo.upscalingTech > 2u) {
			const float renderScale = ReadEngineSettingHook<float>("fRenderResolutionScaleFactor:Display"sv, 1.0f);
			if (renderScale >= 0.25f && renderScale < 0.99f) {
				const float baseUpscalerBias = std::log2(renderScale);
				const float minSafeOffset    = std::min(0.0f, -1.50f - baseUpscalerBias);
				if (effectiveMipBias < minSafeOffset) {
					effectiveMipBias = std::round(minSafeOffset * 20.0f) / 20.0f;
					mipBiasClamped   = true;
					if (dbg) {
						REX::DEBUG(
							"STQC: [UpscalerAwareMipBias] {} renderScale={:.2f} (baseBias={:+.2f}) -> clamped fMipBiasOffset {:+.2f} -> {:+.2f} (total {:+.2f} >= -1.50).",
							dlssInfo.UpscalerName(),
							renderScale,
							baseUpscalerBias,
							p.mipBiasOffset,
							effectiveMipBias,
							baseUpscalerBias + effectiveMipBias);
					}
				}
			}
		}

		std::uint32_t ok    = 0;
		std::uint32_t total = 23;

		ok += WriteSetting<bool>("bEnableTextureLODStreaming:LOD"sv, p.enableLODStreaming, dbg) ? 1 : 0;
		ok += WriteSetting<bool>("bLimitStreamer:Textures"sv, p.limitStreamer, dbg) ? 1 : 0;
		ok += WriteSetting<std::uint32_t>("uiStreamMaximumSize:Textures"sv, p.streamMaximumSizePixels, dbg) ? 1 : 0;
		ok += WriteSetting<std::uint32_t>("uiDefaultDegradeLevel:Textures"sv, p.defaultDegradeLevel, dbg) ? 1 : 0;

		ok += WriteSetting<float>("fTextureDegradeScreenSize0:LOD"sv, p.degradeScreenSize[0], dbg) ? 1 : 0;
		ok += WriteSetting<float>("fTextureDegradeScreenSize1:LOD"sv, p.degradeScreenSize[1], dbg) ? 1 : 0;
		ok += WriteSetting<float>("fTextureDegradeScreenSize2:LOD"sv, p.degradeScreenSize[2], dbg) ? 1 : 0;
		ok += WriteSetting<float>("fTextureDegradeScreenSize3:LOD"sv, p.degradeScreenSize[3], dbg) ? 1 : 0;

		ok += WriteSetting<float>("fLODDegradeDistance0:LOD"sv, p.lodDegradeDistance[0], dbg) ? 1 : 0;
		ok += WriteSetting<float>("fLODDegradeDistance1:LOD"sv, p.lodDegradeDistance[1], dbg) ? 1 : 0;
		ok += WriteSetting<float>("fLODDegradeDistance2:LOD"sv, p.lodDegradeDistance[2], dbg) ? 1 : 0;
		ok += WriteSetting<float>("fLODDegradeDistance3:LOD"sv, p.lodDegradeDistance[3], dbg) ? 1 : 0;

		ok += EngineHooks::ApplyStreamingBudget(p);
		ok += WriteSetting<std::uint32_t>("uiUnderBudgetThresholdV2:Textures"sv, p.underBudgetThresholdMB, dbg) ? 1 : 0;
		ok += WriteSetting<float>("fTextureLODScreenSizeUpgradeTargetPercent:Textures"sv, p.upgradeTargetPercent, dbg) ? 1 : 0;
		ok += WriteSetting<float>("fTextureProcessTime:Textures"sv, p.textureProcessTimeMs, dbg) ? 1 : 0;

		// v3.2.1: Loose .DDS DynamicResidency (default OFF/vanilla) & Staging Buffer settings
		ok += WriteSetting<bool>("bDynamicResidency:Textures"sv, p.dynamicResidency, dbg) ? 1 : 0;
		if (p.dynamicResidency) {
			total += 2;
			ok += WriteSetting<std::uint32_t>("uiDynResMinimumSize:Textures"sv, p.dynResMinimumSizePixels, dbg) ? 1 : 0;
			ok += WriteSetting<std::uint32_t>("uiMinimumTextureGPUSize:Textures"sv, p.minimumTextureGpuSizeBytes, dbg) ? 1 : 0;
		}
		ok += WriteSetting<bool>("bCacheStagingBuffer:Textures"sv, p.cacheStagingBuffer, dbg) ? 1 : 0;

		ok += WriteSetting<bool>("bMipBiasEnabled:Display"sv, p.mipBiasEnabled, dbg) ? 1 : 0;
		ok += WriteSetting<float>("fMipBiasOffset:Display"sv, effectiveMipBias, dbg) ? 1 : 0;

		// v3.2 P2: Optional Anisotropic Filtering & Layered Material AF enforcement
		bool anisoRebuilt = false;
		if (p.maxAnisotropy > 0.0f) {
			++total;
			const float prevAniso = ReadEngineSettingHook<float>("fMaxAnisotropy:Display"sv, 0.0f);
			if (WriteSetting<float>("fMaxAnisotropy:Display"sv, p.maxAnisotropy, dbg)) {
				++ok;
				if (std::abs(prevAniso - p.maxAnisotropy) > 0.01f) {
					anisoRebuilt = EngineHooks::RebuildAnisotropicSamplers(p.maxAnisotropy);
				}
			}
		}
		if (p.forceLayeredAnisotropic) {
			++total;
			ok += WriteSetting<bool>("bLayeredMaterialAllSamplersForceUseAnisotropic:Display"sv, true, dbg) ? 1 : 0;
		}

		// Update live native hooks (v3.2 SmartCap + Priority Tiers + High-VRAM WarmCache + MenuDecayFix + Watchdog + Ordered DLSS Purge)
		const bool allowWarmOffscreenCache =
			!p.ignoreGPUBudget &&
			a_settings.textureQuality >= 4 &&
			(a_settings.vramPolicy == 4 || (a_settings.vramPolicy == 0 && a_settings.textureQuality == 5));
		const bool enablePbrAuxSmartCap =
			a_settings.smartCapPbrAuxMaps &&
			a_settings.enableSmartPixelCap &&
			a_settings.textureQuality != 0;
		EngineHooks::SetDegradeMode(
			p.smartCapTier,
			p.degradeOffset,
			a_settings.enableSmartPixelCap,
			a_settings.protectSignageOnVeryLow,
			allowWarmOffscreenCache,
			a_settings.largeTextureOverride,
			a_settings.protectHeroTextures,
			enablePbrAuxSmartCap);
		EngineHooks::SetMenuLagFixConfig(
			a_settings.enableMenuLagFix,
			static_cast<std::uint32_t>(std::clamp(a_settings.menuLagCooldownMs, 0, 5000)),
			dbg);
		EngineHooks::SetVramWatchdogConfig(
			a_settings.enableVramWatchdog,
			static_cast<std::uint32_t>(std::clamp(a_settings.vramWatchdogHoldMs, 1000, 15000)),
			dbg);
		const std::uint64_t dedicatedVramMB = EngineHooks::GetDedicatedVramMB();
		const bool enableMeshVramGuard =
			(a_settings.meshVramGuard == 2) ||
			(a_settings.meshVramGuard == 1 &&
			 (a_settings.vramPolicy == 1 ||
			  a_settings.vramPolicy == 2 ||
			  (a_settings.vramPolicy == 0 &&
			   ((dedicatedVramMB > 0 && dedicatedVramMB <= 8704ULL) ||
			    (a_settings.textureQuality >= 1 && a_settings.textureQuality <= 3)))));
		EngineHooks::SetMeshVramGuardConfig(enableMeshVramGuard, dbg);
		EngineHooks::SetCameraReachConfig(
			a_settings.cameraAwareTextures && EngineHooks::AreDegradeHooksActive(),
			a_settings.firstPersonReachScale,
			a_settings.thirdPersonReachScale,
			p.degradeScreenSize,
			p.lodDegradeDistance,
			dbg,
			p.distanceReachScale,
			a_settings.smoothDistanceTransitions && EngineHooks::AreDegradeHooksActive());
		EngineHooks::SetPurgeConfig(
			a_settings.purgeHotkeyVK,
			a_settings.autoPurgeOnLockup,
			a_settings.purgeDlssStrategy);
		EngineHooks::SetFreezeStackSamplerEnabled(a_settings.freezeStackSampler);

		_ready.store(true, std::memory_order_release);

		const char* menuFixMode =
			EngineHooks::IsMenuDecayFixActive() ? "surgical" :
			EngineHooks::IsMenuLagFixActive()   ? "fallback-pause" : "off";
		const char* keepMenuModeStr =
			(keepUpscalerMode == 2)
				? (upscalerKeptInMenus
				       ? "auto:ON"
				       : ((nvstInfo.shimActive && dlssInfo.NeedsOverrideProtection()) ? "auto:nvSTFix" : "auto:standby"))
				: (keepUpscalerMode == 1) ? "always:ON" : "off";

		const char* nvstTag =
			nvstInfo.physicalClampActive
				? (nvstInfo.apiVersion >= 2u ? " | nvSTFix=interop-v2(clamp=ON)" : " | nvSTFix=interop-v1(clamp=ON)")
				: nvstInfo.interopAvailable
				      ? (nvstInfo.apiVersion >= 2u ? " | nvSTFix=interop-v2(clamp=OFF)" : " | nvSTFix=interop-v1(clamp=OFF)")
				      : nvstInfo.detected ? " | nvSTFix=legacy" : "";

		REX::INFO(
			"STQC: Applied [{}] ({}) -> {}/{} settings | smartCap={} (tier={}, pbrAux={}, meshGuard={}({}), smoothDist={}, signage1K={}, heroProt={}, camAware={}(1P={:.2f}x,3P={:.2f}x), fallbackOff={:+d}, warmCache={}, hooks={}), keepUpscalerInMenus={} (upscaler={}[{}], dlss={}.{}.{}, ovr={}, fg={}), purgeDlssStrat={}, menuFix={}({}ms), watchdog={}({}ms), defDeg={}, reach={:.2f}x screenSize=[{:.4f}, {:.4f}, {:.4f}, {:.4f}], lodDist=[{:.1f}, {:.1f}, {:.1f}, {:.1f}], speed=+{}/-{} MB (procTime={:.1f}ms), ignoreBudget={}, free/under={}/{} MB (upgTarget={:.2f}), ddsRes=(dyn={},minGpu={}KB,cache={}), af={:.0f}x(rebuilt={},layered={}), mipBias={:+.2f}{}{}",
			p.presetName,
			a_reason,
			ok,
			total,
			EngineHooks::AreSmartCapHooksActive(),
			p.smartCapTier,
			enablePbrAuxSmartCap,
			enableMeshVramGuard,
			a_settings.meshVramGuard,
			a_settings.smoothDistanceTransitions,
			a_settings.protectSignageOnVeryLow,
			a_settings.protectHeroTextures,
			a_settings.cameraAwareTextures,
			a_settings.firstPersonReachScale,
			a_settings.thirdPersonReachScale,
			p.degradeOffset,
			allowWarmOffscreenCache,
			EngineHooks::AreDegradeHooksActive(),
			keepMenuModeStr,
			dlssInfo.upscalingTech,
			dlssInfo.UpscalerName(),
			dlssInfo.dlssMajor,
			dlssInfo.dlssMinor,
			dlssInfo.dlssPatch,
			dlssInfo.driverOverrideActive || dlssInfo.optiScalerDetected,
			dlssInfo.anyFrameGenActive,
			a_settings.purgeDlssStrategy,
			menuFixMode,
			a_settings.menuLagCooldownMs,
			EngineHooks::IsVramWatchdogActive(),
			a_settings.vramWatchdogHoldMs,
			p.defaultDegradeLevel,
			p.distanceReachScale,
			p.degradeScreenSize[0],
			p.degradeScreenSize[1],
			p.degradeScreenSize[2],
			p.degradeScreenSize[3],
			p.lodDegradeDistance[0],
			p.lodDegradeDistance[1],
			p.lodDegradeDistance[2],
			p.lodDegradeDistance[3],
			p.maxIncreasePerIterMB,
			p.minDecreasePerIterMB,
			p.textureProcessTimeMs,
			p.ignoreGPUBudget,
			p.minimumFreeBudgetMB,
			p.underBudgetThresholdMB,
			p.upgradeTargetPercent,
			p.dynamicResidency,
			p.minimumTextureGpuSizeBytes / 1024u,
			p.cacheStagingBuffer,
			p.maxAnisotropy,
			anisoRebuilt,
			p.forceLayeredAnisotropic,
			effectiveMipBias,
			mipBiasClamped ? "[upscaler-clamped]" : "",
			nvstTag);

		if (dbg && EngineHooks::AreSmartCapHooksActive()) {
			EngineHooks::LogSmartCapStats(a_reason);
		}

		return ok == total;
	}
}
