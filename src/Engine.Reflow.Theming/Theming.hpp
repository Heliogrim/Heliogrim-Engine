#pragma once

#include "Theme.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::theming {
	class Theming {
	public:
		using this_type = Theming;

	public:
		Theming() noexcept;

		Theming (ref<const this_type>) = delete;

		Theming (mref<this_type>) = delete;

		~Theming() noexcept;

	private:
		std::map<size_t, UniquePtr<Theme>> _themes;

	public:
		[[nodiscard]] Opt<ref < const Theme>
		>
		getBaseTheme() const noexcept;

		[[nodiscard]] Opt<ref < const Theme>
		>
		getTheme(StringView key_) const noexcept;

		void storeBaseTheme(mref<Theme> theme_);

		void storeTheme(StringView key_, mref<Theme> theme_);
	};
}
