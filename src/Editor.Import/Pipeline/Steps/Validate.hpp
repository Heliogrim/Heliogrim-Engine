#pragma once

#include "../ImportStep.hpp"

namespace hg::editor::import {
	/**
	 * Rejects malformed meshes and cube images (`IMP0003`); renormalises skin weights (`IMP0009`).
	 */
	[[nodiscard]] ImportStep makeValidateStep();
}
