#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	[[nodiscard]] extern std::wstring stringToWString(ref<const std::string> string_);

	/** UTF-8 text of a path; `path::string()` converts through the ANSI code page and throws on characters it lacks. */
	[[nodiscard]] extern std::string pathToUtf8(ref<const std::filesystem::path> path_);
}
