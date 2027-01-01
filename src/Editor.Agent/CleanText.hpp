#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::agent {
	inline constexpr auto maxTextBytes = 512uLL;

	/**
	 * For text taken from content: drops control and invisible code points and cuts after maxBytes_,
	 * marked with `[cut]`.
	 */
	[[nodiscard]] extern String cleanText(const StringView text_, const String::size_type maxBytes_ = maxTextBytes);
}
