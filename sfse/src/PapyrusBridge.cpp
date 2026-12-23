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

#include "PapyrusBridge.h"
#include "Config.h"
#include "EngineHooks.h"
#include "TextureController.h"

namespace STQC::PapyrusBridge
{
	namespace
	{
		constexpr std::string_view kScriptClass = "STQC_Native"sv;

		RE::BSScript::IVirtualMachine* g_boundVM{ nullptr };
		std::mutex                     g_bindMutex;
		bool                           g_hasApplied{ false };
		bool                           g_savePending{ false };
		std::mutex                     g_syncMutex;

		bool IsDllLoaded(std::monostate)
		{
			return TextureController::GetSingleton().IsReady();
		}

		void SyncGameplayOptionsV3(
			std::monostate,
			std::int32_t a_textureQuality,
			std::int32_t a_streamingSpeed,
			std::int32_t a_vramPolicy,
			std::int32_t a_mipBias,
			std::int32_t a_largeTextureOverride,
			std::int32_t a_distanceReach)
		{
			// Serialize the whole merge/apply/save transaction across Papyrus VM threads.
			std::scoped_lock lock{ g_syncMutex };
			auto& cfg = Config::GetSingleton();
			if (!cfg.GetSnapshot().enabled) {
				return;
			}
			const bool changed = cfg.UpdateFromGameplayOptions(
				a_textureQuality, a_streamingSpeed, a_vramPolicy, a_mipBias, a_largeTextureOverride, a_distanceReach);

			const auto snap = cfg.GetSnapshot();
			// Config compares clamped values. Retry partial applies and failed saves independently.
			if (changed || !g_hasApplied) {
				g_hasApplied = TextureController::GetSingleton().Apply(snap, "GameplayOptionsChanged"sv);
			}
			if ((changed || g_savePending) && snap.autoSaveFromMenu) {
				g_savePending = !cfg.Save();
			}
		}

		// Keep 5-argument and 4-argument bindings for older scripts/callers.
		void SyncGameplayOptionsEx(
			std::monostate a_self,
			std::int32_t a_textureQuality,
			std::int32_t a_streamingSpeed,
			std::int32_t a_vramPolicy,
			std::int32_t a_mipBias,
			std::int32_t a_largeTextureOverride)
		{
			SyncGameplayOptionsV3(
				a_self, a_textureQuality, a_streamingSpeed, a_vramPolicy, a_mipBias, a_largeTextureOverride, -1);
		}

		void SyncGameplayOptions(
			std::monostate a_self,
			std::int32_t a_textureQuality,
			std::int32_t a_streamingSpeed,
			std::int32_t a_vramPolicy,
			std::int32_t a_mipBias)
		{
			SyncGameplayOptionsV3(a_self, a_textureQuality, a_streamingSpeed, a_vramPolicy, a_mipBias, -1, -1);
		}

		bool UpdateSpaceState(std::monostate, bool a_inSpace)
		{
			return EngineHooks::UpdateSpaceState(a_inSpace);
		}

		void LogMessage(std::monostate, std::string a_message)
		{
			if (Config::GetSingleton().GetSnapshot().debugLog) {
				REX::INFO("STQC [Papyrus]: {}", a_message);
			}
		}
	}

	bool Register()
	{
		auto* gameVM = RE::GameVM::GetSingleton();
		auto* vm     = gameVM ? gameVM->GetVM() : nullptr;
		if (!vm) {
			return false;
		}

		std::scoped_lock lock{ g_bindMutex };
		if (g_boundVM == vm) {
			return true;
		}

		vm->BindNativeMethod(kScriptClass, "IsDllLoaded"sv, &IsDllLoaded, true, false);
		vm->BindNativeMethod(kScriptClass, "SyncGameplayOptions"sv, &SyncGameplayOptions, true, false);
		vm->BindNativeMethod(kScriptClass, "SyncGameplayOptionsEx"sv, &SyncGameplayOptionsEx, true, false);
		vm->BindNativeMethod(kScriptClass, "SyncGameplayOptionsV3"sv, &SyncGameplayOptionsV3, true, false);
		vm->BindNativeMethod(kScriptClass, "UpdateSpaceState"sv, &UpdateSpaceState, true, false);
		vm->BindNativeMethod(kScriptClass, "LogMessage"sv, &LogMessage, true, false);

		g_boundVM = vm;
		REX::INFO("STQC: Bound 6 native Papyrus methods on '{}'.", kScriptClass);
		return true;
	}

	void ResetSyncCache() noexcept
	{
		std::scoped_lock lock{ g_syncMutex };
		g_hasApplied = false;
	}
}
