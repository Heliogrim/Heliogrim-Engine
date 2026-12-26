#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine {
	class color :
		public math::fvec4 {
	public:
		/**
		 * Default constructor
		 */
		color();

		/**
		 * Constructor
		 *
		 * @param  r_ The r.
		 * @param  g_ The g.
		 * @param  b_ The b.
		 * @param  a_ (Optional) A.
		 */
		constexpr color(const float& r_, const float& g_, const float& b_, const float& a_ = 1.F) noexcept:
			math::fvec4(r_, g_, b_, a_) {}

		/**
		 * Constructor
		 *
		 * @param  rgb_ The RGB.
		 * @param  a_ (Optional) A.
		 */
		color(const math::fvec3& rgb_, const float a_ = 1.F);

		/**
		 * Constructor
		 *
		 * @param  rgba_ The RGBA.
		 */
		color(const math::fvec4& rgba_);

		/**
		 * Gets the RGB space values
		 *
		 * @returns A types::fvec3.
		 */
		[[nodiscard]] math::fvec3 rgb() const;

		/**
		 * Gets the RGBA space values
		 *
		 * @returns A types::fvec4.
		 */
		[[nodiscard]] math::fvec4 rgba() const;

		/**
		 * Gets the HSL space values
		 *
		 * @returns A types::fvec3.
		 */
		[[nodiscard]] math::fvec3 hsl() const;

		/**
		 * Gets the HSLA space values
		 *
		 * @returns A types::fvec4.
		 */
		[[nodiscard]] math::fvec4 hsla() const;

		/**
		 * Converts this to a vector 3
		 *
		 * @returns The result of the operation.
		 */
		operator math::fvec3() const;

		/**
		 * Converts this to a vector 4
		 *
		 * @returns The result of the operation.
		 */
		operator math::fvec4() const;
	};
}
