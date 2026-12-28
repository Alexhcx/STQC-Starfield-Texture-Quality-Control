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

#pragma once

#include <cstring>
#include <vector>

namespace STQC
{
	struct CodeBuf
	{
		std::vector<std::uint8_t> bytes;

		void emit(std::initializer_list<std::uint8_t> a_list)
		{
			bytes.insert(bytes.end(), a_list.begin(), a_list.end());
		}

		void emitI32(std::int32_t a_val)
		{
			const auto offset = bytes.size();
			bytes.resize(offset + sizeof(a_val));
			std::memcpy(bytes.data() + offset, &a_val, sizeof(a_val));
		}

		void emitU64(std::uint64_t a_val)
		{
			const auto offset = bytes.size();
			bytes.resize(offset + sizeof(a_val));
			std::memcpy(bytes.data() + offset, &a_val, sizeof(a_val));
		}

		[[nodiscard]] std::size_t emitRel8Branch(std::uint8_t a_opcode)
		{
			bytes.push_back(a_opcode);
			const std::size_t dispPos = bytes.size();
			bytes.push_back(0x00);
			return dispPos;
		}

		[[nodiscard]] bool patchRel8(std::size_t a_dispPos, std::size_t a_targetPos) noexcept
		{
			const auto rel = static_cast<std::intptr_t>(a_targetPos) - static_cast<std::intptr_t>(a_dispPos + 1);
			if (rel < -128 || rel > 127) {
				return false;
			}
			bytes[a_dispPos] = static_cast<std::uint8_t>(static_cast<std::int8_t>(rel));
			return true;
		}

		// Save above the GPR pushes, shadow space and Calc3's maxDeg spill.
		// The injected call leaves RSP 8 mod 16, so use unaligned MOVDQU.
		static constexpr std::uint8_t kXmmSpace = 6 * 16;
		static constexpr std::uint8_t kCalc1Space = kXmmSpace + 16;

		void preserveVolatiles(bool a_restore, bool a_rcx)
		{
			const auto space = a_rcx ? kCalc1Space : kXmmSpace;
			if (!a_restore) {
				emit({ 0x48, 0x83, 0xEC, space });
			}
			for (unsigned reg = 0; reg < 6; ++reg) {
				emit({ 0xF3, 0x0F, static_cast<std::uint8_t>(a_restore ? 0x6F : 0x7F),
					static_cast<std::uint8_t>(0x44 | (reg << 3)), 0x24, static_cast<std::uint8_t>(reg * 16) });
			}
			if (a_rcx) {
				emit({ 0x48, static_cast<std::uint8_t>(a_restore ? 0x8B : 0x89), 0x4C, 0x24, kXmmSpace });
			}
			if (a_restore) {
				emit({ 0x48, 0x83, 0xC4, space });
			}
		}
	};
}
