#pragma once

#include "Hierarchy/SceneHierarchyModel.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Main;
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	struct EditorSceneViewportPanelOptions {
		ref<EditorUiModel> editorUiModel;
		/* Guards the reads of the actors; empty reads without a claim. */
		SceneHierarchyClaim claim {};
	};

	/**/

	class EditorSceneViewportPanel :
		public engine::reflow::uikit::VerticalLayout {
	protected:
		EditorSceneViewportPanel();

	public:
		static sptr<EditorSceneViewportPanel> make(EditorSceneViewportPanelOptions options_);
	};
}
