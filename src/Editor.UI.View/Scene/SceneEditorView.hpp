#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	class SceneEditorController;
}

namespace hg::editor::ui {
	struct SceneEditorView {
		/** The scene viewport panel; the tool panels live in their controllers. */
		SharedPtr<engine::reflow::Widget> viewport;
	};

	[[nodiscard]] extern UniquePtr<SceneEditorView> makeSceneEditorView();
}
