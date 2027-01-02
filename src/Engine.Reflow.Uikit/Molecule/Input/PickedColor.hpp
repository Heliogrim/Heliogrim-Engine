#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * The colour inside a picker. Hue, saturation and tint are kept beside the linear colour, as grey and black
	 * have none of their own.
	 */
	class PickedColor {
	public:
		using this_type = PickedColor;

	public:
		explicit PickedColor(ref<const math::dvec3> linear_);

	private:
		math::dvec3 _linear { 0., 0., 0. };
		math::dvec3 _hsv { 0., 0., 0. };
		math::dvec3 _tint { 1., 1., 1. };

		// After `setHsv` the numbers are what the user edits, a scaled tint would drift away from them
		bool _followsHsv = false;

	public:
		/** V alone, hue and saturation stay to the bit, and the tint too unless `setHsv` came last. */
		void setValue(const f64 value_);

		void setHsv(ref<const math::dvec3> hsv_);

		void setLinear(ref<const math::dvec3> linear_);

		/**
		 * Keeps the largest linear channel, on black the pick shows once V rises. A colour without a tint is ignored.
		 */
		void pickTint(ref<const math::dvec3> tint_);

		[[nodiscard]] ref<const math::dvec3> linear() const noexcept;

		[[nodiscard]] ref<const math::dvec3> tint() const noexcept;

		[[nodiscard]] ref<const math::dvec3> hsv() const noexcept;
	};
}
