#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Merges meshes by `partsMode`, baking node transforms when `bakeNodeTransform` is set.
	 */
	[[nodiscard]] ImportStep makePartsModeStep();
}
