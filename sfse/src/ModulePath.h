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
