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

#include "Config.h"

namespace STQC
{
	struct EngineTextureProfile
	{
		std::string_view presetName;

		bool          enableLODStreaming{ true };
		bool          limitStreamer{ false };
		std::uint32_t streamMaximumSizePixels{ 1048576 };  // 1024 * 1024
		std::uint32_t defaultDegradeLevel{ 2 };
		std::int32_t  smartCapTier{ 1 };                   // -1=offset mode, 0=512px, 1=1K, 2=2K
		std::int32_t  degradeOffset{ 2 };                  // Fallback uniform mip offset (or active offset when smartCapTier < 0)

		// Vanilla ascending distance curve & screen-size curve (kept identical across all presets when hooks are active)
		std::array<float, 4> degradeScreenSize{ 0.10f, 0.05f, 0.025f, 0.0125f };
		std::array<float, 4> lodDegradeDistance{ 12.5f, 25.0f, 50.0f, 100.0f };
		float                distanceReachScale{ 1.0f };

		std::uint32_t maxIncreasePerIterMB{ 128 };
		std::uint32_t minDecreasePerIterMB{ 512 };

		bool          ignoreGPUBudget{ false };
		std::uint32_t minimumFreeBudgetMB{ 768 };
		std::uint32_t underBudgetThresholdMB{ 1280 };
		float         upgradeTargetPercent{ 0.78f };     // fTextureLODScreenSizeUpgradeTargetPercent:Textures (vanilla 0.65)
		float         textureProcessTimeMs{ 2.5f };      // fTextureProcessTime:Textures (vanilla 2.0 ms QPC upload cutoff)

		// v3.2 P2: Loose .DDS DynamicResidency & Staging Buffer policy
		bool          dynamicResidency{ true };           // bDynamicResidency:Textures
		std::uint32_t dynResMinimumSizePixels{ 262144 };  // uiDynResMinimumSize:Textures (512 * 512)
		std::uint32_t minimumTextureGpuSizeBytes{ 65536 };// uiMinimumTextureGPUSize:Textures (64 KB .. 512 KB)
		bool          cacheStagingBuffer{ false };        // bCacheStagingBuffer:Textures

		// v3.2 P2: Texture Clarity & Filtering
		float maxAnisotropy{ 16.0f };                     // 0 = untouched, 1..16 = fMaxAnisotropy:Display + live rebuild
		bool  forceLayeredAnisotropic{ true };            // bLayeredMaterialAllSamplersForceUseAnisotropic:Display

		bool  mipBiasEnabled{ true };
		float mipBiasOffset{ -0.25f };
	};

	class TextureController
	{
	public:
		[[nodiscard]] static TextureController& GetSingleton() noexcept;

		[[nodiscard]] static EngineTextureProfile ResolveProfile(const Settings& a_settings) noexcept;

		// Applies the resolved profile live to Starfield's INISettingCollection.
		// Returns true if the core settings were located and updated.
		bool Apply(const Settings& a_settings, std::string_view a_reason);

		[[nodiscard]] bool IsReady() const noexcept { return _ready.load(std::memory_order_acquire); }

	private:
		TextureController() = default;

		mutable std::mutex _mutex;
		std::atomic<bool>  _ready{ false };
	};
}
