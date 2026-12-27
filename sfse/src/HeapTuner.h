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

#include <cstdint>

namespace STQC::HeapTuner
{
	struct Options
	{
		bool          enabled{ true };
		std::int32_t  enableTinyTexturesPool{ 1 };      // -1=Game INI, 0=Off, 1=On (8 MiB slabs for <=64 KB textures)
		std::uint32_t generalTextureSlabMB{ 48 };       // gm+0x68 (vanilla 64 MiB; 48 MiB fits 2x 4K BC5/BC7 [21.3 MiB] & 8K BC1 [42.7 MiB] fallback + 12 GB cap)
		std::uint32_t streamedTextureSlabMB{ 16 };      // gm+0x98 (vanilla 64 MiB; 0=untouched)
		std::uint32_t tinyTextureSlabMB{ 8 };           // gm+0xA0 (vanilla 8 MiB; 0=untouched)
		std::uint32_t bufferSlabMB{ 32 };               // gm+0x38 (vanilla 64 MiB; 0=untouched)
		std::uint32_t uploadBufferSlabMB{ 0 };          // gm+0x48 (vanilla 64 MiB; 0=untouched)
		std::uint32_t uploadTextureSlabMB{ 0 };         // gm+0x78 (vanilla 64 MiB; 0=untouched)
		std::uint32_t d3d12maBlockMB{ 16 };             // D3D12MA PreferredBlockSize (vanilla 64 MiB; 0=untouched)
		std::uint32_t renderGraphPageMB{ 48 };          // RenderGraphResourcePool page size (vanilla 128 MiB; 0=Game INI)
		std::uint32_t reflectionProbeResolution{ 128 }; // 0=Vanilla/Preset, 64, 128 [Default], 256
		std::uint32_t reflectionProbeArraySize{ 0 };    // 0=Vanilla/Preset (32/30), or 4..32 (e.g. 16 with 256px)
	};

	using LogCallback = void (*)(int a_level, const char* a_msg);

	void SetLogCallback(LogCallback a_cb) noexcept;
	bool Install(const Options& a_opts) noexcept;
}
