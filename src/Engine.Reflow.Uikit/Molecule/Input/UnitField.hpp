#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	class InputDropdown;
	class InputFloat;

	/**
	 * A number and its unit side by side; each stays its own input.
	 * The join is for good: an input joins once, and out of the frame it draws no field of its own.
	 */
	[[nodiscard]] extern SharedPtr<Stack> makeUnitField(
		SharedPtr<InputFloat> number_,
		SharedPtr<InputDropdown> unit_
	);
}
