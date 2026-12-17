#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine {
	class color :
		public math::fvec4 {
	public:
		color();

		constexpr color(const float& r_, const float& g_, const float& b_, const float& a_ = 1.F) noexcept:
			math::fvec4(r_, g_, b_, a_) {}

		color(const math::fvec3& rgb_, const float a_ = 1.F);

		color(const math::fvec4& rgba_);

		[[nodiscard]] math::fvec3 rgb() const;

		[[nodiscard]] math::fvec4 rgba() const;

		[[nodiscard]] math::fvec3 hsl() const;

		[[nodiscard]] math::fvec4 hsla() const;

		operator math::fvec3() const;

		operator math::fvec4() const;
	};
}
