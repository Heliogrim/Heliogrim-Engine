#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Recomputes tangents with MikkTSpace when `tangents` is `recompute`; handedness goes in w. Needs normals and uv0.
	 */
	[[nodiscard]] ImportStep makeTangentsStep();
}
