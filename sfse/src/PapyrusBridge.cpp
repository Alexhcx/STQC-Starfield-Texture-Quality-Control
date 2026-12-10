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
#include "TextureController.h"

namespace STQC::PapyrusBridge
{
	namespace
	{
		constexpr std::string_view kScriptClass = "STQC_Native"sv;

		struct SyncState
		{
			bool         hasApplied{ false };
			std::int32_t textureQuality{ -1 };
			std::int32_t streamingSpeed{ -1 };
			std::int32_t vramPolicy{ -1 };
			std::int32_t mipBias{ -1 };
		};

		RE::BSScript::IVirtualMachine* g_boundVM{ nullptr };
		std::mutex                     g_bindMutex;
		SyncState                      g_lastSync{};
		std::mutex                     g_syncMutex;

		bool IsDllLoaded(std::monostate)
		{
			return TextureController::GetSingleton().IsReady();
		}

		void SyncGameplayOptions(
			std::monostate,
			std::int32_t a_textureQuality,
			std::int32_t a_streamingSpeed,
			std::int32_t a_vramPolicy,
			std::int32_t a_mipBias)
		{
			{
				std::scoped_lock lock{ g_syncMutex };
				if (g_lastSync.hasApplied &&
					g_lastSync.textureQuality == a_textureQuality &&
					g_lastSync.streamingSpeed == a_streamingSpeed &&
					g_lastSync.vramPolicy == a_vramPolicy &&
					g_lastSync.mipBias == a_mipBias) {
					if (Config::GetSingleton().GetSnapshot().debugLog) {
						REX::DEBUG("STQC: Skipping duplicate GameplayOptionsSync ({}/{}/{}/{}).",
							a_textureQuality, a_streamingSpeed, a_vramPolicy, a_mipBias);
					}
					return;
				}
			}

			auto&      cfg     = Config::GetSingleton();
			const bool changed = cfg.UpdateFromGameplayOptions(
				a_textureQuality,
				a_streamingSpeed,
				a_vramPolicy,
				a_mipBias);

			const auto snap = cfg.GetSnapshot();
			TextureController::GetSingleton().Apply(
				snap,
				changed ? "GameplayOptionsChanged"sv : "GameplayOptionsSync"sv);

			{
				std::scoped_lock lock{ g_syncMutex };
				g_lastSync = SyncState{
					.hasApplied     = true,
					.textureQuality = a_textureQuality,
					.streamingSpeed = a_streamingSpeed,
					.vramPolicy     = a_vramPolicy,
					.mipBias        = a_mipBias
				};
			}

			if (changed && snap.autoSaveFromMenu) {
				cfg.Save();
			}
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
		vm->BindNativeMethod(kScriptClass, "LogMessage"sv, &LogMessage, true, false);

		g_boundVM = vm;
		REX::INFO("STQC: Bound 3 native Papyrus methods on '{}'.", kScriptClass);
		return true;
	}

	void ResetSyncCache() noexcept
	{
		std::scoped_lock lock{ g_syncMutex };
		g_lastSync.hasApplied = false;
	}
}
