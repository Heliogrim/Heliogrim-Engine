#pragma once

#include "SceneHierarchyModel.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Main;
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui {
	class SceneHierarchyView;
}

namespace hg::editor::ui {
	struct SceneHierarchyOptions {
		ref<EditorUiModel> editorUiModel;
		/* Claims a level while its actors are read; empty reads without a claim. */
		SceneHierarchyClaim claim {};
	};

	/**/

	class SceneHierarchyController {
	public:
		SceneHierarchyController(ref<EditorUiModel> editor_);

		~SceneHierarchyController();

	private:
		ref<EditorUiModel> _editor;
		UniquePtr<SceneHierarchyModel> _model;
		UniquePtr<SceneHierarchyView> _view;

	public:
		void setup(mref<SceneHierarchyOptions> options_);

	public:
		[[nodiscard]] ref<SceneHierarchyModel> getModel() noexcept;

		[[nodiscard]] ref<const SceneHierarchyView> getView() const noexcept;

		[[nodiscard]] ref<EditorUiModel> getEditorModel() const noexcept;

		[[nodiscard]] ref<const engine::acs::ComponentKey> getSelected() const noexcept;

	public:
		void select(ref<const engine::acs::ComponentKey> key_);
	};

	/**/

	[[nodiscard]] extern UniquePtr<SceneHierarchyController> makeSceneHierarchy(SceneHierarchyOptions options_);
}
