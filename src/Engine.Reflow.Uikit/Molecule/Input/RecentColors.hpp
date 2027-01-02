#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * The last picked colours, newest first. Each is the linear tint of what was added, and two with the same hex
	 * are the same colour.
	 */
	class RecentColors {
	public:
		using this_type = RecentColors;

		constexpr static u32 capacity = 6u;

	private:
		Vector<math::dvec3> _colors;
		u32 _revision = 0u;

	public:
		/** A colour without a tint (black, not finite) is ignored. */
		void add(ref<const math::dvec3> linear_);

		/** Newest first, the span is valid until the next `add`. */
		[[nodiscard]] std::span<const math::dvec3> colors() const noexcept;

		[[nodiscard]] u32 revision() const noexcept;
	};
}
