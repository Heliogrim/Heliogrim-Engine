#pragma once

#include "../Hierarchy/SceneHierarchyModel.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI;
import Editor.UI.Main;
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/** Picks what the viewport shows: its free view or a camera of the scene. */
	[[nodiscard]] extern sptr<engine::reflow::uikit::HorizontalLayout> makeViewSelector(
		ref<EditorUiModel> editor_,
		SceneHierarchyClaim claim_,
		sptr<engine::reflow::Viewport> viewport_
	);
}
