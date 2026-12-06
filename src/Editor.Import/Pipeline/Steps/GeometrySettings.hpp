#pragma once

#include "../../Settings/SettingsSchema.hpp"

namespace hg::editor::import {
	/**
	 * Fields of the geometry steps: `upAxis`, `unitScale`, `pivot`, `partsMode`, `normals`, `normalAngle`, `tangents`, `bakeNodeTransform`, `foldCollision`, `foldLods`.
	 * Steps cannot see the schema at run time, so each one captures this copy to read defaults.
	 */
	[[nodiscard]] SettingsSchema makeGeometrySchema();
}
