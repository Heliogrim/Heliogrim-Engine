#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Splits polygons (`faceSizes`) into triangles and reports the counts (`IMP0011`).
	 */
	[[nodiscard]] ImportStep makeTriangulateStep();
}
