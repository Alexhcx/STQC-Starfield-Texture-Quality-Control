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

namespace STQC
{
	inline std::filesystem::path ModulePath(REX::W32::HMODULE a_module = nullptr)
	{
		for (std::uint32_t size = 512; size <= 32768; size *= 2) {
			std::wstring path(size, L'\0');
			const auto len = REX::W32::GetModuleFileNameW(a_module, path.data(), size);
			if (!len) {
				break;
			}
			if (len < size) {
				path.resize(len);
				return std::filesystem::path{ std::move(path) };
			}
		}
		return {};
	}

	inline std::string PathToUtf8(const std::filesystem::path& a_path)
	{
		try {
			const auto bytes = a_path.u8string();
			return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
		} catch (const std::system_error&) {
			return "<invalid path>";
		}
	}
}
