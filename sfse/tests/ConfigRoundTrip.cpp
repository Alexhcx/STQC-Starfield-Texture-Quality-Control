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
	if (fs::exists(ini) || fs::exists(link)) {
		std::cerr << "Test paths already in use\n";
		return 1;
	}
	{
		std::ofstream file(ini, std::ios::binary);
		file << "\xEF\xBB\xBF[General]\n"
		        "bDebugLog=0\niMenuLagCooldownMs=010\niPurgeHotkeyVK=0x7B\n"
		        "[TextureQuality]\niTextureQuality=4junk\niMipBias=09\n";
		if (!file) {
			return 1;
		}
	}
	fs::create_hard_link(ini, link);
	auto& config = STQC::Config::GetSingleton();
	config.Load();
	const auto first = config.GetSnapshot();
	bool ok = !first.debugLog && first.menuLagCooldownMs == 10 && first.purgeHotkeyVK == 123 &&
	          first.textureQuality == 2 && first.mipBias == 4;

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
	     last.textureQuality == 4 && last.streamingSpeed == 3 && last.vramPolicy == 2 && last.mipBias == 1;
	fs::remove(link);
	fs::remove(ini);
	std::cout << (ok ? "Config round trip passed\n" : "Config round trip failed\n");
	return ok ? 0 : 1;
}
