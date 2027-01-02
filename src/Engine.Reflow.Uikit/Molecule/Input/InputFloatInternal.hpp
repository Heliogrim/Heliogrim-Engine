#pragma once

#include "InputFloat.hpp"

namespace hg::engine::reflow::uikit {
	/** makeInputFloat for one axis of a vector, see buildFieldContent. */
	[[nodiscard]] extern sptr<InputFloat> makeAxisField(const StringView unit_, sptr<Widget> leading_);

	/** left_ equals right_, NaN equals NaN: a NaN set again is no change. */
	[[nodiscard]] extern bool sameNumber(const ::hg::f64 left_, const ::hg::f64 right_) noexcept;
}
