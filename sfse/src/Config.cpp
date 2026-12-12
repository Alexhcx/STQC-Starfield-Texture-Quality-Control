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
#include "ModulePath.h"
#include "Version.h"

namespace STQC
{
	namespace
	{
		[[nodiscard]] std::string Trim(std::string_view a_sv)
		{
			std::size_t start = 0;
			while (start < a_sv.size() && std::isspace(static_cast<unsigned char>(a_sv[start]))) {
				++start;
			}
			std::size_t end = a_sv.size();
			while (end > start && std::isspace(static_cast<unsigned char>(a_sv[end - 1]))) {
				--end;
			}
			return std::string{ a_sv.substr(start, end - start) };
		}

		[[nodiscard]] std::string ToLower(std::string_view a_sv)
		{
			std::string out;
			out.reserve(a_sv.size());
			for (const char c : a_sv) {
				out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
			}
			return out;
		}

		[[nodiscard]] bool ParseBool(std::string_view a_val, bool a_default)
		{
			const auto low = ToLower(Trim(a_val));
			if (low == "1" || low == "true" || low == "yes" || low == "on") {
				return true;
			}
			if (low == "0" || low == "false" || low == "no" || low == "off") {
				return false;
			}
			return a_default;
		}

		[[nodiscard]] std::int32_t ParseKeepUpscalerMode(std::string_view a_val, std::int32_t a_default)
		{
			const auto low = ToLower(Trim(a_val));
			if (low == "auto" || low == "2") {
				return 2;
			}
			if (low == "1" || low == "true" || low == "yes" || low == "on") {
				return 1;
			}
			if (low == "0" || low == "false" || low == "no" || low == "off") {
				return 0;
			}
			return a_default;
		}

		[[nodiscard]] std::int32_t ParseInt(std::string_view a_val, std::int32_t a_default, std::int32_t a_min, std::int32_t a_max)
		{
			try {
				const auto s = Trim(a_val);
				if (s.empty()) {
					return a_default;
				}
				const int base = s.starts_with("0x") || s.starts_with("0X") ? 16 : 10;
				std::size_t consumed = 0;
				const auto value = std::stoi(s, &consumed, base);
				return consumed == s.size() ? std::clamp(value, a_min, a_max) : a_default;
			} catch (...) {
				return a_default;
			}
		}
	}

	Config& Config::GetSingleton() noexcept
	{
		static Config instance;
		return instance;
	}

	std::filesystem::path Config::GetIniPath()
	{
		auto path = ModulePath(REX::W32::GetCurrentModule());
		if (!path.empty()) {
			return path.replace_extension(L".ini");
		}
		return std::filesystem::path(L"Data\\SFSE\\Plugins\\STQC.ini");
	}

	void Config::Load()
	{
		std::scoped_lock ioLock{ _ioMutex };
		const auto iniPath = GetIniPath();
		Settings   loaded{};

		std::ifstream in(iniPath);
		if (!in.is_open()) {
			REX::WARN("STQC: '{}' not found - using built-in 8 GB VRAM defaults.", PathToUtf8(iniPath));
		} else {
			std::string section;
			std::string line;
			bool firstLine = true;
			while (std::getline(in, line)) {
				if (firstLine && line.starts_with("\xEF\xBB\xBF")) {
					line.erase(0, 3);
				}
				firstLine = false;
				const auto commentPos = line.find_first_of(";#");
				if (commentPos != std::string::npos) {
					line.erase(commentPos);
				}
				line = Trim(line);
				if (line.empty()) {
					continue;
				}
				if (line.front() == '[' && line.back() == ']') {
					section = ToLower(Trim(line.substr(1, line.size() - 2)));
					continue;
				}
				const auto eq = line.find('=');
				if (eq == std::string::npos) {
					continue;
				}

				const auto key = ToLower(Trim(line.substr(0, eq)));
				const auto val = Trim(line.substr(eq + 1));

				if (section == "general") {
					if (key == "benabled") {
						loaded.enabled = ParseBool(val, loaded.enabled);
					} else if (key == "bautosavefrommenu") {
						loaded.autoSaveFromMenu = ParseBool(val, loaded.autoSaveFromMenu);
					} else if (key == "bdebuglog") {
						loaded.debugLog = ParseBool(val, loaded.debugLog);
					} else if (key == "benablemenulagfix") {
						loaded.enableMenuLagFix = ParseBool(val, loaded.enableMenuLagFix);
					} else if (key == "imenulagcooldownms") {
						loaded.menuLagCooldownMs = ParseInt(val, loaded.menuLagCooldownMs, 0, 5000);
					} else if (key == "benablevramwatchdog") {
						loaded.enableVramWatchdog = ParseBool(val, loaded.enableVramWatchdog);
					} else if (key == "ivramwatchdogholdms") {
						loaded.vramWatchdogHoldMs = ParseInt(val, loaded.vramWatchdogHoldMs, 1000, 15000);
					} else if (key == "benablesmartpixelcap") {
						loaded.enableSmartPixelCap = ParseBool(val, loaded.enableSmartPixelCap);
					} else if (key == "bprotectsignageonverylow") {
						loaded.protectSignageOnVeryLow = ParseBool(val, loaded.protectSignageOnVeryLow);
					} else if (key == "ikeepupscalerinmenus" || key == "bkeepupscalerinmenus") {
						loaded.keepUpscalerInMenus = ParseKeepUpscalerMode(val, loaded.keepUpscalerInMenus);
					} else if (key == "ipurgehotkeyvk") {
						loaded.purgeHotkeyVK = ParseInt(val, loaded.purgeHotkeyVK, 0, 255);
					} else if (key == "bautopurgeonlockup") {
						loaded.autoPurgeOnLockup = ParseBool(val, loaded.autoPurgeOnLockup);
					} else if (key == "ipurgedlssstrategy") {
						loaded.purgeDlssStrategy = ParseInt(val, loaded.purgeDlssStrategy, 0, 2);
					} else if (key == "bfreezestacksampler") {
						loaded.freezeStackSampler = ParseBool(val, loaded.freezeStackSampler);
					}
				} else if (section == "texturequality") {
					if (key == "itexturequality") {
						loaded.textureQuality = ParseInt(val, loaded.textureQuality, 0, 5);
					} else if (key == "istreamingspeed") {
						loaded.streamingSpeed = ParseInt(val, loaded.streamingSpeed, 0, 4);
					} else if (key == "ivrampolicy") {
						loaded.vramPolicy = ParseInt(val, loaded.vramPolicy, 0, 5);
					} else if (key == "imipbias") {
						loaded.mipBias = ParseInt(val, loaded.mipBias, 0, 4);
					}
				}
			}
		}

		{
			std::scoped_lock lock{ _mutex };
			_settings = loaded;
		}

		REX::INFO(
			"STQC: Loaded config from '{}' (enabled={}, autoSave={}, smartCap={}, protectSignage={}, keepUpscaler={}, menuLagFix={}({}ms), vramWatchdog={}({}ms), purgeVK=0x{:X}, autoPurge={}, purgeDlssStrat={}, freezeSampler={}, quality={}, speed={}, vramPolicy={}, mipBias={})",
			PathToUtf8(iniPath),
			loaded.enabled,
			loaded.autoSaveFromMenu,
			loaded.enableSmartPixelCap,
			loaded.protectSignageOnVeryLow,
			loaded.keepUpscalerInMenus,
			loaded.enableMenuLagFix,
			loaded.menuLagCooldownMs,
			loaded.enableVramWatchdog,
			loaded.vramWatchdogHoldMs,
			loaded.purgeHotkeyVK,
			loaded.autoPurgeOnLockup,
			loaded.purgeDlssStrategy,
			loaded.freezeStackSampler,
			loaded.textureQuality,
			loaded.streamingSpeed,
			loaded.vramPolicy,
			loaded.mipBias);
	}

	bool Config::Save() const
	{
		std::scoped_lock ioLock{ _ioMutex };
		const auto snap    = GetSnapshot();
		const auto iniPath = GetIniPath();

		// NOTE (v1.2.3): Write directly in-place instead of temp-file + rename so
		// Vortex NTFS hardlinks stay intact and MO2 does not spawn an Overwrite shadow copy.
		std::ofstream out(iniPath, std::ios::binary | std::ios::trunc);
		if (!out.is_open()) {
			REX::WARN("STQC: Failed to open '{}' for writing.", PathToUtf8(iniPath));
			return false;
		}

		out << "; ============================================================================\n"
		    << "; STQC - Starfield Texture Quality Control v" << Version::DISPLAY << "\n"
		    << "; Auto-saved from Settings -> Gameplay Options so texture presets apply\n"
		    << "; from the very first texture loaded at game boot.\n"
		    << "; ============================================================================\n\n"
		    << "[General]\n"
		    << "bEnabled = " << (snap.enabled ? 1 : 0) << "\n"
		    << "bAutoSaveFromMenu = " << (snap.autoSaveFromMenu ? 1 : 0) << "\n"
		    << "bDebugLog = " << (snap.debugLog ? 1 : 0) << "\n"
		    << "; Smart Per-Texture Pixel Cap: caps only oversized textures (keeps <=1K/512px native Mip 0)\n"
		    << "bEnableSmartPixelCap = " << (snap.enableSmartPixelCap ? 1 : 0) << "\n"
		    << "; Protect Signage/Kiosks/Billboards/Posters/Screens on Very Low (keeps 1K quality)\n"
		    << "bProtectSignageOnVeryLow = " << (snap.protectSignageOnVeryLow ? 1 : 0) << "\n"
		    << "; Keep upscaler active in menus (0=Off/Vanilla native previews, 1=Always On, 2=Auto for all temporal upscalers DLSS/FSR2/FSR3/XeSS/OptiScaler [Default])\n"
		    << "iKeepUpscalerInMenus = " << snap.keepUpscalerInMenus << "\n"
		    << "; Surgical MenuDecayFix: restores Bethesda's missing bMenuOpen check on SortLODs textures\n"
		    << "; (yields at 85% VRAM for 3D previews and 93% for other menus)\n"
		    << "bEnableMenuLagFix = " << (snap.enableMenuLagFix ? 1 : 0) << "\n"
		    << "iMenuLagCooldownMs = " << snap.menuLagCooldownMs << "\n"
		    << "; DXGI VRAM Watchdog: proportional LOCAL + NON_LOCAL (Shared RAM) overflow guard\n"
		    << "bEnableVramWatchdog = " << (snap.enableVramWatchdog ? 1 : 0) << "\n"
		    << "iVramWatchdogHoldMs = " << snap.vramWatchdogHoldMs << "\n"
		    << "; Emergency GPU/VRAM/RenderGraph/Upscaler Purge hotkey VK code (121 = F10, 0 = disabled)\n"
		    << "iPurgeHotkeyVK = " << snap.purgeHotkeyVK << "\n"
		    << "; Auto-trigger Emergency Purge on sustained slow gameplay frames (>=280 ms leaky-bucket, 20s cooldown)\n"
		    << "bAutoPurgeOnLockup = " << (snap.autoPurgeOnLockup ? 1 : 0) << "\n"
		    << "; Purge FG/Upscaler strategy (0=Legacy toggle, 1=Ordered 4-Stage Reset FG->Upscaler->FG->Textures [Default], 2=Safe Nudge only)\n"
		    << "iPurgeDlssStrategy = " << snap.purgeDlssStrategy << "\n"
		    << "; Diagnostic only (default off): sample instruction pointers on freezes >=1.15s.\n"
		    << "; Briefly suspends threads; may interfere with synchronization or cause stalls.\n"
		    << "bFreezeStackSampler = " << (snap.freezeStackSampler ? 1 : 0) << "\n\n"
		    << "[TextureQuality]\n"
		    << "; 0=Vanilla, 1=VeryLow(512px+Signage1K), 2=Low(1K/6-8GB default), 3=Medium(2K/8GB), 4=High(4KSafe), 5=Ultra(4K+/16GB+Safe)\n"
		    << "iTextureQuality = " << snap.textureQuality << "\n"
		    << "; 0=Auto, 1=Vanilla(34MB), 2=Fast(128/512MB), 3=VeryFast(256/512MB), 4=Instant(512MB)\n"
		    << "iStreamingSpeed = " << snap.streamingSpeed << "\n"
		    << "; 0=Auto, 1=Conservative(4-6GB), 2=Safe(8GB), 3=Aggressive(10-12GB), 4=HighVRAM(16GB+ Safe), 5=IgnoreLimit(24GB+/Unsafe)\n"
		    << "iVramPolicy = " << snap.vramPolicy << "\n"
		    << "; 0=Soft(+0.50), 1=Default(0.00), 2=Sharp(-0.25), 3=VerySharp(-0.50), 4=Maximum(-0.75)\n"
		    << "iMipBias = " << snap.mipBias << "\n";

		out.close();
		if (!out.good()) {
			REX::WARN("STQC: Write error while saving '{}'.", PathToUtf8(iniPath));
			return false;
		}

		if (snap.debugLog) {
			REX::INFO("STQC: Saved settings in-place to '{}'.", PathToUtf8(iniPath));
		}
		return true;
	}

	Settings Config::GetSnapshot() const
	{
		std::scoped_lock lock{ _mutex };
		return _settings;
	}

	bool Config::UpdateFromGameplayOptions(
		std::int32_t a_textureQuality,
		std::int32_t a_streamingSpeed,
		std::int32_t a_vramPolicy,
		std::int32_t a_mipBias)
	{
		const auto q = std::clamp(a_textureQuality, 0, 5);
		const auto s = std::clamp(a_streamingSpeed, 0, 4);
		const auto v = std::clamp(a_vramPolicy, 0, 5);
		const auto m = std::clamp(a_mipBias, 0, 4);

		bool changed = false;
		{
			std::scoped_lock lock{ _mutex };
			changed = (_settings.textureQuality != q) ||
			          (_settings.streamingSpeed != s) ||
			          (_settings.vramPolicy != v) ||
			          (_settings.mipBias != m);
			_settings.textureQuality = q;
			_settings.streamingSpeed = s;
			_settings.vramPolicy     = v;
			_settings.mipBias        = m;
		}
		return changed;
	}
}
