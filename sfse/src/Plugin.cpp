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

#include "Config.h"
#include "EngineHooks.h"
#include "HeapTuner.h"
#include "PapyrusBridge.h"
#include "TextureController.h"
#include "Version.h"
#include <spdlog/spdlog.h>

SFSE_PLUGIN_VERSION = []() noexcept {
	SFSE::PluginVersionData v{};
	v.PluginVersion({ STQC::Version::MAJOR, STQC::Version::MINOR, STQC::Version::PATCH, 0 });
	v.PluginName(STQC::Version::NAME);
	v.AuthorName(STQC::Version::AUTHOR);
	v.UsesSigScanning(false);
	v.UsesAddressLibrary(true);
	v.HasNoStructUse(false);
	v.IsLayoutDependent(true);
	v.CompatibleVersions({ SFSE::RUNTIME_LATEST });
	v.MinimumRequiredXSEVersion({ 0, 2, 0, 0 });
	return v;
}();

namespace
{
	void HeapTunerLogBridge(int a_level, const char* a_msg)
	{
		if (!a_msg) {
			return;
		}
		switch (a_level) {
		case 1:
			REX::WARN("{}", a_msg);
			break;
		case 2:
			REX::ERROR("{}", a_msg);
			break;
		default:
			REX::INFO("{}", a_msg);
			break;
		}
	}

	class QuitSink final : public RE::BSTEventSink<RE::PauseMenu_QuitToDesktop>
	{
	public:
		static QuitSink& GetSingleton() noexcept
		{
			static QuitSink instance;
			return instance;
		}

		RE::BSEventNotifyControl ProcessEvent(
			const RE::PauseMenu_QuitToDesktop&,
			RE::BSTEventSource<RE::PauseMenu_QuitToDesktop>*) override
		{
			STQC::EngineHooks::StopBackgroundWork();
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	class LoadGameSink final : public RE::BSTEventSink<RE::TESLoadGameEvent>
	{
	public:
		static LoadGameSink& GetSingleton() noexcept
		{
			static LoadGameSink instance;
			return instance;
		}

		RE::BSEventNotifyControl ProcessEvent(
			const RE::TESLoadGameEvent&,
			RE::BSTEventSource<RE::TESLoadGameEvent>*) override
		{
			if (STQC::Config::GetSingleton().GetSnapshot().enabled) {
				// Do not carry an orbital exemption over to a different save.
				STQC::EngineHooks::UpdateSpaceState(false);
				STQC::EngineHooks::RegisterMenuSink();
				STQC::EngineHooks::ResetMenuState();
			}
			STQC::PapyrusBridge::ResetSyncCache();
			STQC::PapyrusBridge::Register();
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	void OnSFSEMessage(SFSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) {
			return;
		}

		switch (a_msg->type) {
		case SFSE::MessagingInterface::kPostDataLoad: {
			const auto settings = STQC::Config::GetSingleton().GetSnapshot();
			if (settings.enabled) {
				// CommonLibSF uses ID 0 for unavailable events. Resolving it is fatal
				// inside GetEventSource(), before we can check the returned pointer.
				if constexpr (RE::ID::PauseMenu_QuitToDesktop::GetEventSource.id() != 0) {
					if (auto* quitSrc = RE::PauseMenu_QuitToDesktop::GetEventSource()) {
						quitSrc->RegisterSink(&QuitSink::GetSingleton());
					}
				} else {
					REX::INFO("STQC: QuitToDesktop event unavailable in CommonLibSF; skipping optional listener.");
				}
				STQC::EngineHooks::InitWatchdog();
				STQC::EngineHooks::RegisterMenuSink();
			}

			STQC::TextureController::GetSingleton().Apply(settings, "Boot_kPostDataLoad");

			static_assert(RE::ID::TESLoadGameEvent::GetEventSource.id() != 0,
				"STQC requires a CommonLibSF mapping for TESLoadGameEvent");
			if (auto* loadSrc = RE::TESLoadGameEvent::GetEventSource()) {
				loadSrc->RegisterSink(&LoadGameSink::GetSingleton());
			}
			STQC::PapyrusBridge::Register();
		} break;

		case SFSE::MessagingInterface::kPostPostDataLoad: {
			if (STQC::Config::GetSingleton().GetSnapshot().enabled) {
				STQC::EngineHooks::RegisterMenuSink();
			}
			if (!STQC::PapyrusBridge::Register()) {
				REX::WARN("STQC: GameVM unavailable at kPostPostDataLoad; will bind on TESLoadGameEvent.");
			}
		} break;

		default:
			break;
		}
	}
}

SFSE_PLUGIN_LOAD(const SFSE::LoadInterface* a_sfse)
{
	SFSE::Init(a_sfse, {
		.log            = true,
		.logLevel       = REX::ELogLevel::Debug,
		.trampoline     = true,
		.trampolineSize = 2048,
		.hook           = false
	});

	REX::INFO("STQC: Plugin loaded (Starfield Texture Quality Control v{} SFSE Native SmartCap + Signage1K + MenuFix + Universal Upscaler/FG Guard)",
		STQC::Version::DISPLAY);

	if (const auto* messaging = SFSE::GetMessagingInterface()) {
		if (!messaging->RegisterListener(OnSFSEMessage)) {
			REX::ERROR("STQC: Failed to register SFSE messaging listener.");
			return false;
		}
	} else {
		REX::ERROR("STQC: SFSE MessagingInterface unavailable.");
		return false;
	}

	// Read the INI before installing any hooks. Engine settings still wait for kPostDataLoad.
	auto& cfg = STQC::Config::GetSingleton();
	cfg.Load();
	const auto settings = cfg.GetSnapshot();
	spdlog::set_level(settings.debugLog ? spdlog::level::debug : spdlog::level::info);
	if (settings.enabled) {
		STQC::HeapTuner::SetLogCallback(&HeapTunerLogBridge);
		STQC::HeapTuner::Install(settings.heapTuner);
		STQC::EngineHooks::Install();
	}
	return true;
}
