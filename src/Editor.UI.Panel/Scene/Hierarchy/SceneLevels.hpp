#pragma once

#include "SceneHierarchyModel.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Main;
import Engine.ACS;
import Engine.Common;
import Engine.Level;
import std;
#endif

namespace hg::editor::ui {
	/** Replaces levels_ by the levels of the shown universe or level, by none when something else is shown. */
	extern void collectLevels(ref<const EditorUiModel> editor_, ref<Vector<ptr<engine::core::Level>>> levels_);

	/** Replaces actors_ by the actors of the levels; the caller holds their claims. */
	extern void collectActors(const std::span<const ptr<engine::core::Level>> levels_, ref<Vector<ptr<Actor>>> actors_);

	/** Reads while it holds all levels; false, without reading, when one is busy. An empty claim reads without one. */
	[[nodiscard]] extern bool readClaimed(
		ref<const SceneHierarchyClaim> claim_,
		const std::span<const ptr<engine::core::Level>> levels_,
		const FnRef<void()> read_
	);
}
