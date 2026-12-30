#pragma once

#include "InputFloat.hpp"

namespace hg::engine::reflow::uikit {
	/** makeInputFloat for one axis of a vector, see buildFieldContent. */
	[[nodiscard]] extern sptr<InputFloat> makeAxisField(const StringView unit_, sptr<Widget> leading_);
}
