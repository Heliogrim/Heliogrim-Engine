#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Rotates the scene to engine axes (`upAxis`), scales positions by `unitScale` and re-pivots (`pivot`).
	 */
	[[nodiscard]] ImportStep makeConvertSpaceStep();
}
