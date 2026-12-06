#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Recomputes vertex normals when `normals` is `recompute`: angle-weighted, vertices split where faces meet beyond `normalAngle` degrees.
	 */
	[[nodiscard]] ImportStep makeNormalsStep();
}
