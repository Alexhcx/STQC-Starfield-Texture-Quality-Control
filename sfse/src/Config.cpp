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

#include <charconv>
#include <cmath>
#include <cstdio>

#include <optional>

namespace STQC
{
	namespace
	{
		// Keep the fallback beside the active INI so it follows the mod manager's
		// file mapping. Never import another installation's preferences globally.
		std::filesystem::path PendingPath(std::filesystem::path a_ini)
		{
			return a_ini.replace_extension(L".pending");
		}

		bool IsPendingFile(const std::filesystem::path& a_path)
		{
			std::ifstream in(a_path, std::ios::binary);
			char signature[6]{};
			if (!in.read(signature, sizeof(signature))) {
				return false;
			}
			const std::string_view tag(signature, sizeof(signature));
			return tag == "STQC1 " || tag == "STQC2 " || tag == "STQC3 ";
		}

		std::optional<std::int64_t> IniRevision(const std::filesystem::path& a_ini)
		{
			std::error_code ec;
			const auto time = std::filesystem::last_write_time(a_ini, ec);
			if (ec || !std::filesystem::is_regular_file(a_ini, ec)) {
				return std::nullopt;
			}
			return time.time_since_epoch().count();
		}

		bool SavePending(const std::filesystem::path& a_ini, const Settings& a_settings)
		{
			const auto revision = IniRevision(a_ini);
			if (!revision || !a_settings.enabled || !a_settings.autoSaveFromMenu) {
				return false;
			}
			const auto path = PendingPath(a_ini);
			std::error_code ec;
			if ((std::filesystem::exists(path, ec) && !IsPendingFile(path)) || ec) {
				return false;
			}
			auto temp = path;
			temp += L".tmp";
			std::ofstream out(temp, std::ios::binary | std::ios::noreplace);
			if (!out) {
				return false;
			}
			out << "STQC3 " << *revision << ' ' << a_settings.textureQuality << ' '
			    << a_settings.streamingSpeed << ' ' << a_settings.vramPolicy << ' '
			    << a_settings.mipBias << ' ' << a_settings.largeTextureOverride << ' '
			    << a_settings.distanceReach << " END\n";
			out.close();
			if (out) {
				std::filesystem::rename(temp, path, ec);
				if (!ec) {
					REX::WARN("STQC: Cannot write '{}'. Saved menu options to '{}' until the INI changes.",
						PathToUtf8(a_ini), PathToUtf8(path));
					return true;
				}
			}
			std::filesystem::remove(temp, ec);
			return false;
		}

		void LoadPending(const std::filesystem::path& a_ini, Settings& a_settings)
		{
			if (!a_settings.enabled || !a_settings.autoSaveFromMenu) {
				return;
			}
			const auto path = PendingPath(a_ini);
			std::ifstream in(path, std::ios::binary);
			if (!in) {
				return;
			}
			// A manual edit or replacement of the base INI always wins. Never
			// partially apply a truncated record or restore advanced settings.
			std::string tag, end;
			std::int64_t revision{};
			int q{}, s{}, v{}, m{};
			int mode  = a_settings.largeTextureOverride;
			int reach = a_settings.distanceReach;
			if (!(in >> tag >> revision >> q >> s >> v >> m) ||
			    (tag != "STQC1" && tag != "STQC2" && tag != "STQC3") ||
			    ((tag == "STQC2" || tag == "STQC3") && !(in >> mode)) ||
			    (tag == "STQC3" && !(in >> reach)) ||
			    !(in >> end) || end != "END" || revision != IniRevision(a_ini) || mode < 0 || mode > 2 ||
			    reach < 0 || reach > 6 ||
			    q < 0 || q > 5 || s < 0 || s > 4 || v < 0 || v > 5 || m < 0 || m > 4) {
				REX::WARN("STQC: Ignoring stale or invalid menu options in '{}'.", PathToUtf8(path));
				return;
			}
			a_settings.textureQuality = q;
			a_settings.streamingSpeed = s;
			a_settings.vramPolicy = v;
			a_settings.mipBias = m;
			a_settings.largeTextureOverride = mode;
			a_settings.distanceReach = reach;
			REX::INFO("STQC: Restored menu options from '{}'.", PathToUtf8(path));
		}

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

		[[nodiscard]] float ParseFloat(std::string_view a_val, float a_default, float a_min, float a_max)
		{
			const auto s = Trim(a_val);
			if (s.empty()) {
				return a_default;
			}
			float value = a_default;
			const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
			if (ec != std::errc{} || ptr != s.data() + s.size() || !std::isfinite(value)) {
				return a_default;
			}
			return std::clamp(value, a_min, a_max);
		}

		[[nodiscard]] std::string FormatFloat2(float a_val)
		{
			char buf[32]{};
			std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(a_val));
			return std::string{ buf };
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
			REX::WARN("STQC: Cannot read '{}' - using built-in defaults.", PathToUtf8(iniPath));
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
					} else if (key == "bsmartcappbrauxmaps") {
						loaded.smartCapPbrAuxMaps = ParseBool(val, loaded.smartCapPbrAuxMaps);
					} else if (key == "imeshvramguard") {
						loaded.meshVramGuard = ParseInt(val, loaded.meshVramGuard, 0, 2);
					} else if (key == "bprotectsignageonverylow") {
						loaded.protectSignageOnVeryLow = ParseBool(val, loaded.protectSignageOnVeryLow);
					} else if (key == "bprotectherotextures") {
						loaded.protectHeroTextures = ParseBool(val, loaded.protectHeroTextures);
					} else if (key == "bcameraawaretextures") {
						loaded.cameraAwareTextures = ParseBool(val, loaded.cameraAwareTextures);
					} else if (key == "ffirstpersonreachscale") {
						loaded.firstPersonReachScale = ParseFloat(val, loaded.firstPersonReachScale, 0.35f, 2.00f);
					} else if (key == "fthirdpersonreachscale") {
						loaded.thirdPersonReachScale = ParseFloat(val, loaded.thirdPersonReachScale, 0.35f, 2.00f);
					} else if (key == "bsmoothdistancetransitions") {
						loaded.smoothDistanceTransitions = ParseBool(val, loaded.smoothDistanceTransitions);
					} else if (key == "bupscalerawaremipbias") {
						loaded.upscalerAwareMipBias = ParseBool(val, loaded.upscalerAwareMipBias);
					} else if (key == "iforceanisotropic") {
						loaded.forceAnisotropic = ParseInt(val, loaded.forceAnisotropic, 0, 16);
					} else if (key == "bforcelayeredanisotropic") {
						loaded.forceLayeredAnisotropic = ParseBool(val, loaded.forceLayeredAnisotropic);
					} else if (key == "ilooseddsstagingcache") {
						loaded.looseDdsStagingCache = ParseInt(val, loaded.looseDdsStagingCache, 0, 2);
					} else if (key == "blooseddsdynamicresidency") {
						loaded.looseDdsDynamicResidency = ParseBool(val, loaded.looseDdsDynamicResidency);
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
					} else if (key == "ilargetextureoverride") {
						loaded.largeTextureOverride = ParseInt(val, loaded.largeTextureOverride, 0, 2);
					} else if (key == "idistancereach") {
						loaded.distanceReach = ParseInt(val, loaded.distanceReach, 0, 6);
					}
				} else if (section == "heaptuner") {
					if (key == "benableheaptuner") {
						loaded.heapTuner.enabled = ParseBool(val, loaded.heapTuner.enabled);
					} else if (key == "ienabletinytexturespool") {
						loaded.heapTuner.enableTinyTexturesPool = ParseInt(val, loaded.heapTuner.enableTinyTexturesPool, -1, 1);
					} else if (key == "igeneraltextureslabmb") {
						loaded.heapTuner.generalTextureSlabMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.generalTextureSlabMB), 0, 252));
					} else if (key == "istreamedtextureslabmb") {
						loaded.heapTuner.streamedTextureSlabMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.streamedTextureSlabMB), 0, 252));
					} else if (key == "itinytextureslabmb") {
						loaded.heapTuner.tinyTextureSlabMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.tinyTextureSlabMB), 0, 252));
					} else if (key == "ibufferslabmb") {
						loaded.heapTuner.bufferSlabMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.bufferSlabMB), 0, 252));
					} else if (key == "iuploadbufferslabmb") {
						loaded.heapTuner.uploadBufferSlabMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.uploadBufferSlabMB), 0, 252));
					} else if (key == "iuploadtextureslabmb") {
						loaded.heapTuner.uploadTextureSlabMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.uploadTextureSlabMB), 0, 252));
					} else if (key == "id3d12mablockmb") {
						loaded.heapTuner.d3d12maBlockMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.d3d12maBlockMB), 0, 256));
					} else if (key == "irendergraphpagemb") {
						loaded.heapTuner.renderGraphPageMB = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.renderGraphPageMB), 0, 256));
					}
				} else if (section == "reflections") {
					if (key == "ireflectionproberesolution") {
						loaded.heapTuner.reflectionProbeResolution = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.reflectionProbeResolution), 0, 256));
					} else if (key == "ireflectionprobearraysize") {
						loaded.heapTuner.reflectionProbeArraySize = static_cast<std::uint32_t>(ParseInt(val, static_cast<std::int32_t>(loaded.heapTuner.reflectionProbeArraySize), 0, 32));
					}
				}
			}
			if (!in.bad()) {
				LoadPending(iniPath, loaded);
			}
		}

		{
			std::scoped_lock lock{ _mutex };
			_settings = loaded;
		}

		REX::INFO(
			"STQC: Loaded config from '{}' (enabled={}, autoSave={}, smartCap={}, pbrAux={}, meshGuard={}, smoothDist={}, protectSignage={}, protectHero={}, camAware={}(1P={:.2f}x,3P={:.2f}x), smartMipBias={}, forceAF={}x(layered={}), ddsCache={}, ddsDynRes={}, keepUpscaler={}, menuLagFix={}({}ms), vramWatchdog={}({}ms), purgeVK=0x{:X}, autoPurge={}, purgeDlssStrat={}, freezeSampler={}, quality={}, speed={}, vramPolicy={}, mipBias={}, largeTextureOverride={}, distanceReach={})",
			PathToUtf8(iniPath),
			loaded.enabled,
			loaded.autoSaveFromMenu,
			loaded.enableSmartPixelCap,
			loaded.smartCapPbrAuxMaps,
			loaded.meshVramGuard,
			loaded.smoothDistanceTransitions,
			loaded.protectSignageOnVeryLow,
			loaded.protectHeroTextures,
			loaded.cameraAwareTextures,
			loaded.firstPersonReachScale,
			loaded.thirdPersonReachScale,
			loaded.upscalerAwareMipBias,
			loaded.forceAnisotropic,
			loaded.forceLayeredAnisotropic,
			loaded.looseDdsStagingCache,
			loaded.looseDdsDynamicResidency,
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
			loaded.mipBias,
			loaded.largeTextureOverride,
			loaded.distanceReach);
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
			if (SavePending(iniPath, snap)) {
				return true;
			}
			REX::WARN("STQC: Cannot save menu options. Check write access to '{}' and its folder. Changes are session-only.",
				PathToUtf8(iniPath));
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
		    << "; Asymmetric SmartCap for low-frequency PBR auxiliary maps (_rough/_metal/_ao/_gloss/_spec -> +1 mip)\n"
		    << "bSmartCapPbrAuxMaps = " << (snap.smartCapPbrAuxMaps ? 1 : 0) << "\n"
		    << "; Safe Close-Up-Protected Mesh VRAM Guard (0=Off, 1=Auto for <=8GB VRAM [Default], 2=Always On)\n"
		    << "iMeshVramGuard = " << snap.meshVramGuard << "\n"
		    << "; Protect Signage/Kiosks/Billboards/Posters/Screens on Very Low (keeps 1K quality)\n"
		    << "bProtectSignageOnVeryLow = " << (snap.protectSignageOnVeryLow ? 1 : 0) << "\n"
		    << "; Protect Hero textures (faces/eyes, cockpits; weapons in 1st-person, spacesuits/apparel in 3rd-person)\n"
		    << "bProtectHeroTextures = " << (snap.protectHeroTextures ? 1 : 0) << "\n"
		    << "; Camera-Aware 1st-Person vs 3rd-Person mode: swaps Hero priority (weapons vs spacesuits/apparel)\n"
		    << "; and applies separate distance-reach multipliers (3rd-person auto-clamped <=1.0x under >=88% VRAM)\n"
		    << "bCameraAwareTextures = " << (snap.cameraAwareTextures ? 1 : 0) << "\n"
		    << "fFirstPersonReachScale = " << FormatFloat2(snap.firstPersonReachScale) << "\n"
		    << "fThirdPersonReachScale = " << FormatFloat2(snap.thirdPersonReachScale) << "\n"
		    << "; Smooth Distance Reach Transitions: progressive staging rings on Near presets (<1.0x) + on-screen downgrade hysteresis\n"
		    << "bSmoothDistanceTransitions = " << (snap.smoothDistanceTransitions ? 1 : 0) << "\n"
		    << "; Clamp negative MipBias automatically on low upscaler render scales to prevent DLSS/FSR/XeSS shimmer\n"
		    << "bUpscalerAwareMipBias = " << (snap.upscalerAwareMipBias ? 1 : 0) << "\n"
		    << "; Force Anisotropic Filtering (0=Game Default, 1..16=Enforce fMaxAnisotropy + live sampler rebuild)\n"
		    << "iForceAnisotropic = " << snap.forceAnisotropic << "\n"
		    << "; Force Anisotropic Filtering on all layered material samplers (fixes blurry oblique floors/terrain)\n"
		    << "bForceLayeredAnisotropic = " << (snap.forceLayeredAnisotropic ? 1 : 0) << "\n"
		    << "; Loose .DDS CPU staging buffer cache (0=Auto [Default], 1=Off/Save RAM, 2=On/Fast RAM Cache)\n"
		    << "iLooseDdsStagingCache = " << snap.looseDdsStagingCache << "\n"
		    << "; Experimental (default 0/Off): enable Starfield's vanilla-disabled bDynamicResidency:Textures (may CTD on modded loose .dds)\n"
		    << "bLooseDdsDynamicResidency = " << (snap.looseDdsDynamicResidency ? 1 : 0) << "\n"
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
		    << "; INI-only: 0=Vanilla(34MB/2.0ms default), 1=Vanilla(34MB), 2=Fast(128/512MB), 3=VeryFast(256/512MB), 4=Instant(512MB)\n"
		    << "iStreamingSpeed = " << snap.streamingSpeed << "\n"
		    << "; INI-only: 0=Vanilla(128/512MB default; 128/192MB w/ nvSTFix), 1=Conservative(4-6GB), 2=Safe(8GB), 3=Aggressive(10-12GB), 4=HighVRAM(16GB+ Safe), 5=IgnoreLimit(24GB+/Unsafe)\n"
		    << "iVramPolicy = " << snap.vramPolicy << "\n"
		    << "; 0=Soft(+0.50), 1=Default(0.00), 2=Sharp(-0.25), 3=VerySharp(-0.50), 4=Maximum(-0.75)\n"
		    << "iMipBias = " << snap.mipBias << "\n"
		    << "; Bypass preset caps and offsets for 4K+ textures (0=Off, 1=Space only, 2=Always)\n"
		    << "iLargeTextureOverride = " << snap.largeTextureOverride << "\n"
		    << "; Texture distance reach (0=Auto/Preset, 1=UltraNear 0.35x, 2=VeryNear 0.50x, 3=Near 0.65x, 4=Balanced 1.0x, 5=Far 1.5x, 6=UltraFar 2.0x)\n"
		    << "iDistanceReach = " << snap.distanceReach << "\n\n"
		    << "[HeapTuner]\n"
		    << "; D3D12 Heap Slab & Fragmentation Optimizer (0% visual loss; works on NVIDIA, AMD, and Intel GPUs).\n"
		    << "; Set bEnableHeapTuner = 0 to revert all D3D12 heap sizes to vanilla.\n"
		    << "bEnableHeapTuner = " << (snap.heapTuner.enabled ? 1 : 0) << "\n"
		    << "; Enable Starfield's hidden tiny textures pool (<=64 KB textures in 8 MiB slabs; -1=Game INI, 0=Off, 1=On [Default])\n"
		    << "iEnableTinyTexturesPool = " << snap.heapTuner.enableTinyTexturesPool << "\n"
		    << "; Placed-resource heap slab sizes in MiB (0 = leave vanilla untouched; textures must be multiples of 4 MiB):\n"
		    << "; Vanilla defaults: GeneralTex=64, StreamedTex=64, TinyTex=8, Buffer=64, D3D12MA=64, RenderGraph=128\n"
		    << "; 3-tier texture sizing: Tiny=8 (<=64 KB), Streamed=16 (<=2K & 4K BC1/BC4), General=48 (4K/8K fallback + 12 GB overflow)\n"
		    << "iGeneralTextureSlabMB = " << snap.heapTuner.generalTextureSlabMB << "\n"
		    << "iStreamedTextureSlabMB = " << snap.heapTuner.streamedTextureSlabMB << "\n"
		    << "iTinyTextureSlabMB = " << snap.heapTuner.tinyTextureSlabMB << "\n"
		    << "iBufferSlabMB = " << snap.heapTuner.bufferSlabMB << "\n"
		    << "iD3D12MABlockMB = " << snap.heapTuner.d3d12maBlockMB << "\n"
		    << "iRenderGraphPageMB = " << snap.heapTuner.renderGraphPageMB << "\n"
		    << "; Optional system-RAM upload heap tuning (0 = keep vanilla 64 MiB)\n"
		    << "iUploadBufferSlabMB = " << snap.heapTuner.uploadBufferSlabMB << "\n"
		    << "iUploadTextureSlabMB = " << snap.heapTuner.uploadTextureSlabMB << "\n\n"
		    << "[Reflections]\n"
		    << "; Dynamic Reflection Probe Cubemap Cache (397.1 MiB fixed VRAM at Ultra 256px x 32 probes).\n"
		    << "; Independent from [HeapTuner]: set BOTH to 0 for 100% vanilla reflections while keeping all heap savings.\n"
		    << "; Presets to test:\n"
		    << ";   Balanced [Default] (~298 MiB saved, all 32 probes): iReflectionProbeResolution = 128, iReflectionProbeArraySize = 0\n"
		    << ";   Ultra Sharp (~195 MiB saved, 16 nearest probes):    iReflectionProbeResolution = 256, iReflectionProbeArraySize = 16\n"
		    << ";   Vanilla (0 MiB saved):                              iReflectionProbeResolution = 0,   iReflectionProbeArraySize = 0\n"
		    << "iReflectionProbeResolution = " << snap.heapTuner.reflectionProbeResolution << "\n"
		    << "iReflectionProbeArraySize = " << snap.heapTuner.reflectionProbeArraySize << "\n";

		out.close();
		if (!out.good()) {
			REX::WARN("STQC: Write error while saving '{}'.", PathToUtf8(iniPath));
			return false;
		}

		const auto pending = PendingPath(iniPath);
		if (IsPendingFile(pending)) {
			std::error_code ec;
			std::filesystem::remove(pending, ec);
		}
		REX::INFO("STQC: Saved settings in-place to '{}' (quality={}, speed={}, vramPolicy={}, mipBias={}, largeTextureOverride={}, distanceReach={}).",
			PathToUtf8(iniPath), snap.textureQuality, snap.streamingSpeed, snap.vramPolicy, snap.mipBias, snap.largeTextureOverride, snap.distanceReach);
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
		std::int32_t a_mipBias,
		std::int32_t a_largeTextureOverride,
		std::int32_t a_distanceReach)
	{
		std::scoped_lock lock{ _mutex };
		bool changed = false;
		const auto update = [&](std::int32_t& field, std::int32_t value, std::int32_t max) {
			if (value != -1) {
				const auto next = std::clamp(value, 0, max);
				changed |= field != next;
				field = next;
			}
		};
		update(_settings.textureQuality, a_textureQuality, 5);
		update(_settings.streamingSpeed, a_streamingSpeed, 4);
		update(_settings.vramPolicy, a_vramPolicy, 5);
		update(_settings.mipBias, a_mipBias, 4);
		update(_settings.largeTextureOverride, a_largeTextureOverride, 2);
		update(_settings.distanceReach, a_distanceReach, 6);
		return changed;
	}
}
