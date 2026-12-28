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

#include <Windows.h>
#include <winver.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <string_view>

namespace STQC
{
	// Inspect file resources by path, without loading or retaining the candidate DLL.
	class ModuleVersion
	{
	public:
		explicit ModuleVersion(const wchar_t* a_path) noexcept
		{
			const auto& api = Api();
			if (!a_path || !*a_path || !api.size || !api.read || !api.query) {
				return;
			}
			DWORD handle = 0;
			const DWORD size = api.size(a_path, &handle);
			if (!size || size > 262144u) {
				return;
			}
			_data.reset(new (std::nothrow) BYTE[size]);
			if (_data && !api.read(a_path, 0, size, _data.get())) {
				_data.reset();
			}
		}

		[[nodiscard]] const VS_FIXEDFILEINFO* FixedInfo() const noexcept
		{
			UINT len = 0;
			auto* info = static_cast<const VS_FIXEDFILEINFO*>(Query(L"\\", len));
			return info && len >= sizeof(*info) && info->dwSignature == 0xFEEF04BDu ? info : nullptr;
		}

		[[nodiscard]] static bool IsOptiScaler(std::wstring_view a_lowerName, const wchar_t* a_path) noexcept
		{
			if (a_lowerName == L"optiscaler.dll") {
				return true;
			}
			static constexpr std::wstring_view aliases[]{
				L"dxgi.dll", L"winmm.dll", L"d3d12.dll", L"dbghelp.dll",
				L"version.dll", L"wininet.dll", L"winhttp.dll", L"nvngx.dll"
			};
			if (std::ranges::find(aliases, a_lowerName) == std::end(aliases) || !a_path || !*a_path) {
				return false;
			}

			// Skip native Windows modules before doing any file I/O.
			const auto& api = Api();
			if (api.systemPrefixLength && _wcsnicmp(a_path, api.systemVersion, api.systemPrefixLength) == 0) {
				return false;
			}
			const ModuleVersion version{ a_path };
			struct Translation
			{
				WORD language;
				WORD codePage;
			};
			UINT bytes = 0;
			auto* tables = static_cast<const Translation*>(version.Query(L"\\VarFileInfo\\Translation", bytes));
			for (UINT i = 0; tables && i < bytes / sizeof(Translation); ++i) {
				for (const auto* field : { L"OriginalFilename", L"ProductName" }) {
					wchar_t key[80]{};
					swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\%ls", tables[i].language, tables[i].codePage, field);
					UINT chars = 0;
					auto* value = static_cast<const wchar_t*>(version.Query(key, chars));
					if (value && chars && value[chars - 1] == L'\0' &&
					    (_wcsicmp(value, L"OptiScaler.dll") == 0 || _wcsicmp(value, L"OptiScaler") == 0)) {
						return true;
					}
				}
			}
			return false;
		}

	private:
		struct VersionApi
		{
			wchar_t systemVersion[MAX_PATH]{};
			UINT systemPrefixLength{};
			decltype(&GetFileVersionInfoSizeW) size{};
			decltype(&GetFileVersionInfoW) read{};
			decltype(&VerQueryValueW) query{};

			VersionApi() noexcept
			{
				// version.dll itself can be the proxy. Resolve the OS APIs once by full
				// path and keep their module alive for as long as these pointers are used.
				const auto len = GetSystemDirectoryW(systemVersion, MAX_PATH);
				if (!len || len + std::size(L"\\version.dll") > MAX_PATH) {
					return;
				}
				wcscat_s(systemVersion, L"\\version.dll");
				systemPrefixLength = len + 1;
				if (auto mod = LoadLibraryW(systemVersion)) {
					size = reinterpret_cast<decltype(size)>(GetProcAddress(mod, "GetFileVersionInfoSizeW"));
					read = reinterpret_cast<decltype(read)>(GetProcAddress(mod, "GetFileVersionInfoW"));
					query = reinterpret_cast<decltype(query)>(GetProcAddress(mod, "VerQueryValueW"));
				}
			}
		};

		static const VersionApi& Api() noexcept
		{
			static const VersionApi api;
			return api;
		}

		const void* Query(const wchar_t* a_key, UINT& a_length) const noexcept
		{
			void* value = nullptr;
			return _data && Api().query(_data.get(), a_key, &value, &a_length) ? value : nullptr;
		}

		std::unique_ptr<BYTE[]> _data;
	};
}
