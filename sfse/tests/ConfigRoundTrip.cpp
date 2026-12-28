// Copyright (C) 2026 alexhcx
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// Contact: ale.df.hc@gmail.com

#include "Config.h"
#include "ModulePath.h"

#include <iostream>
#include <thread>

int main()
{
	namespace fs = std::filesystem;
	const auto exe = STQC::ModulePath();
	if (exe.empty()) {
		return 1;
	}
	const auto ini = fs::path(exe).replace_extension(L".ini");
	const auto link = fs::path(exe).replace_extension(L".hardlink");
	const auto pending = fs::path(exe).replace_extension(L".pending");
	if (fs::exists(ini) || fs::exists(link) || fs::exists(pending) || fs::exists(pending.wstring() + L".tmp")) {
		std::cerr << "Test paths already in use\n";
		return 1;
	}
	{
		std::ofstream file(ini, std::ios::binary);
		file << "\xEF\xBB\xBF[General]\n"
		        "bDebugLog=0\niMenuLagCooldownMs=010\niPurgeHotkeyVK=0x7B\n"
		        "bSmartCapPbrAuxMaps=0\niMeshVramGuard=2\nbSmoothDistanceTransitions=0\n"
		        "bProtectHeroTextures=0\nbCameraAwareTextures=1\nfFirstPersonReachScale=0.85\nfThirdPersonReachScale=1.35\niForceAnisotropic=8\niLooseDdsStagingCache=1\nbLooseDdsDynamicResidency=1\n"
		        "[TextureQuality]\niTextureQuality=4junk\niMipBias=09\niDistanceReach=5\n"
		        "[HeapTuner]\nbEnableHeapTuner=0\niEnableTinyTexturesPool=-1\niGeneralTextureSlabMB=32\niStreamedTextureSlabMB=16\niTinyTextureSlabMB=4\niBufferSlabMB=16\niD3D12MABlockMB=32\niRenderGraphPageMB=64\niUploadBufferSlabMB=32\niUploadTextureSlabMB=16\n"
		        "[Reflections]\niReflectionProbeResolution=256\niReflectionProbeArraySize=16\n";
		if (!file) {
			return 1;
		}
	}
	fs::create_hard_link(ini, link);
	auto& config = STQC::Config::GetSingleton();
	config.Load();
	const auto first = config.GetSnapshot();
	bool ok = !first.debugLog && first.menuLagCooldownMs == 10 && first.purgeHotkeyVK == 123 &&
	          first.autoPurgeOnLockup && !first.smartCapPbrAuxMaps && first.meshVramGuard == 2 && !first.smoothDistanceTransitions && !first.protectHeroTextures && first.cameraAwareTextures &&
	          first.firstPersonReachScale > 0.84f && first.firstPersonReachScale < 0.86f &&
	          first.thirdPersonReachScale > 1.34f && first.thirdPersonReachScale < 1.36f &&
	          first.upscalerAwareMipBias && first.forceAnisotropic == 8 &&
	          first.forceLayeredAnisotropic && first.looseDdsStagingCache == 1 && first.looseDdsDynamicResidency &&
	          first.textureQuality == 2 && first.mipBias == 4 && first.largeTextureOverride == 1 &&
	          first.distanceReach == 5 &&
	          !first.heapTuner.enabled && first.heapTuner.enableTinyTexturesPool == -1 &&
	          first.heapTuner.generalTextureSlabMB == 32 && first.heapTuner.streamedTextureSlabMB == 16 &&
	          first.heapTuner.tinyTextureSlabMB == 4 && first.heapTuner.bufferSlabMB == 16 &&
	          first.heapTuner.d3d12maBlockMB == 32 && first.heapTuner.renderGraphPageMB == 64 &&
	          first.heapTuner.uploadBufferSlabMB == 32 && first.heapTuner.uploadTextureSlabMB == 16 &&
	          first.heapTuner.reflectionProbeResolution == 256 && first.heapTuner.reflectionProbeArraySize == 16;

	ok = config.UpdateFromGameplayOptions(-1, -1, -1, -1, 0, 2) && ok;
	config.UpdateFromGameplayOptions(4, 3, 2, 1);
	std::atomic<bool> saved{ true };
	{
		std::array<std::jthread, 4> writers;
		for (auto& thread : writers) {
			thread = std::jthread([&] {
				for (int iteration = 0; iteration < 8; ++iteration) {
					if (!config.Save()) {
						saved = false;
					}
				}
			});
		}
	}
	config.Load();
	const auto last = config.GetSnapshot();
	ok = ok && saved && fs::equivalent(ini, link) && !last.debugLog &&
	     !last.smartCapPbrAuxMaps && last.meshVramGuard == 2 && !last.smoothDistanceTransitions &&
	     !last.protectHeroTextures && last.cameraAwareTextures &&
	     last.firstPersonReachScale > 0.84f && last.firstPersonReachScale < 0.86f &&
	     last.thirdPersonReachScale > 1.34f && last.thirdPersonReachScale < 1.36f &&
	     last.upscalerAwareMipBias && last.forceAnisotropic == 8 &&
	     last.forceLayeredAnisotropic && last.looseDdsStagingCache == 1 && last.looseDdsDynamicResidency &&
	     last.textureQuality == 4 && last.streamingSpeed == 3 && last.vramPolicy == 2 && last.mipBias == 1 &&
	     last.largeTextureOverride == 0 && last.distanceReach == 2 &&
	     !last.heapTuner.enabled && last.heapTuner.enableTinyTexturesPool == -1 &&
	     last.heapTuner.generalTextureSlabMB == 32 && last.heapTuner.streamedTextureSlabMB == 16 &&
	     last.heapTuner.tinyTextureSlabMB == 4 && last.heapTuner.bufferSlabMB == 16 &&
	     last.heapTuner.d3d12maBlockMB == 32 && last.heapTuner.renderGraphPageMB == 64 &&
	     last.heapTuner.uploadBufferSlabMB == 32 && last.heapTuner.uploadTextureSlabMB == 16 &&
	     last.heapTuner.reflectionProbeResolution == 256 && last.heapTuner.reflectionProbeArraySize == 16;

	// A read-only deployed INI must stay intact across multiple menu edits.
	const auto revision = fs::last_write_time(ini);
	constexpr auto writeBits = fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;
	fs::permissions(ini, writeBits, fs::perm_options::remove);
	{
		std::ofstream legacy(pending);
		legacy << "STQC1 " << revision.time_since_epoch().count() << " 5 2 3 0 END\n";
	}
	config.Load();
	ok = ok && config.GetSnapshot().textureQuality == 5 && config.GetSnapshot().largeTextureOverride == 0;
	config.UpdateFromGameplayOptions(-1, -1, -1, -1, 2, 6);
	ok = config.Save() && ok;
	config.UpdateFromGameplayOptions(3, 1, 4, 2);
	ok = config.Save() && ok;
	config.Load();
	const auto restored = config.GetSnapshot();
	ok = ok && fs::exists(pending) && fs::last_write_time(ini) == revision &&
	     restored.textureQuality == 3 && restored.streamingSpeed == 1 && restored.vramPolicy == 4 &&
	     restored.mipBias == 2 && !restored.debugLog && restored.purgeHotkeyVK == 123 &&
	     restored.largeTextureOverride == 2 && restored.distanceReach == 6;
	fs::permissions(ini, writeBits, fs::perm_options::add);

	// A newer manual configuration takes precedence over a stale fallback.
	fs::last_write_time(ini, revision + std::chrono::seconds{ 2 });
	config.Load();
	ok = ok && config.GetSnapshot().textureQuality == 4;
	config.UpdateFromGameplayOptions(1, 0, 0, 4);
	ok = config.Save() && ok;
	config.Load();
	ok = ok && !fs::exists(pending) && fs::equivalent(ini, link) && config.GetSnapshot().textureQuality == 1;
	fs::remove(pending);
	fs::remove(link);
	fs::remove(ini);
	std::cout << (ok ? "Config round trip passed\n" : "Config round trip failed\n");
	return ok ? 0 : 1;
}
