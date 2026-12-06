#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Reorders each primitive with meshoptimizer for the vertex cache, then for vertex fetch; the triangle set is unchanged.
	 */
	[[nodiscard]] ImportStep makeOptimizeStep();
}
