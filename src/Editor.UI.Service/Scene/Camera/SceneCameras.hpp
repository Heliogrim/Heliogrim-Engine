#pragma once

#include "SceneCamera.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import std;
#endif

namespace hg::editor::ui::service {
	/** @returns The cameras of the actors, sorted by label. */
	[[nodiscard]] extern Vector<SceneCamera> collectSceneCameras(const std::span<const ptr<Actor>> actors_);
}
