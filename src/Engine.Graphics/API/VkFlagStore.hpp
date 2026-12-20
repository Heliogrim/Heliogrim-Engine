#pragma once

#include "__vkFwd.hpp"

/* Definitions live here, not in `__vkFwd.hpp`: MSVC rejects re-defining them textually after `import Engine.Graphics;`. */
namespace hg::_ {
	// No <concepts>: this header lands in module global fragments, where C++ std headers clash with `import std;`.
	template <typename A, typename B>
	inline constexpr bool vkSameType = false;

	template <typename A>
	inline constexpr bool vkSameType<A, A> = true;
}

namespace hg {
	/**
	 * Holds a `vk::Flags<BitType>` by value where only these declarations are visible.
	 * Converts implicitly from `BitType` and to/from `vk::Flags<BitType>` where the full headers are visible.
	 */
	template <typename BitType>
	struct VkFlagStore {
		VkFlags mask = 0;

		constexpr VkFlagStore() noexcept = default;

		constexpr VkFlagStore(BitType bit_) noexcept :
			mask(static_cast<VkFlags>(bit_)) {}

		template <typename Flags_> requires ::hg::_::vkSameType<Flags_, ::vk::Flags<BitType>>
		constexpr VkFlagStore(const Flags_& flags_) noexcept :
			mask(static_cast<VkFlags>(flags_)) {}

		template <typename Flags_> requires ::hg::_::vkSameType<Flags_, ::vk::Flags<BitType>>
		constexpr operator Flags_() const noexcept {
			return Flags_ { mask };
		}
	};
}
