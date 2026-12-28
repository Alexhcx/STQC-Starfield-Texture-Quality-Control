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
	[[nodiscard]] inline RE::Setting* FindEngineSetting(std::string_view a_key) noexcept
	{
		if (auto* ini = RE::INISettingCollection::GetSingleton()) {
			if (auto* setting = ini->GetSetting(a_key)) {
				return setting;
			}
		}
		auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
		return prefs ? prefs->GetSetting(a_key) : nullptr;
	}

	template <class T>
	[[nodiscard]] T ReadEngineSettingHook(std::string_view a_key, T a_default) noexcept
	{
		auto* setting = FindEngineSetting(a_key);
		return setting && setting->Is<T>() ? setting->GetValue(a_default) : a_default;
	}

	template <class T>
	bool WriteEngineSettingHook(std::string_view a_key, T a_value) noexcept
	{
		auto* setting = FindEngineSetting(a_key);
		return setting && setting->Is<T>() && setting->SetValue(a_value);
	}
}
