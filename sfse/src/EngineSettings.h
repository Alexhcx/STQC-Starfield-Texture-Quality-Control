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
