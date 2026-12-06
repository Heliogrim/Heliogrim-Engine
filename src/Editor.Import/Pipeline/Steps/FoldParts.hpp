#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Folds `UCX_<Name>[_nn]` meshes into the collision of `<Name>` and `<Name>_LOD<n>` into its LOD n.
	 */
	[[nodiscard]] ImportStep makeFoldPartsStep();
}
