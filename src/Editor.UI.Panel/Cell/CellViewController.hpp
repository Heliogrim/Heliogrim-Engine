#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Main;
import Engine.Cell;
import Engine.Common;
import Engine.Level;
#endif

namespace hg::editor::ui {
	class CellViewModel;
	class CellViewView;
}

namespace hg::editor::ui {
	struct CellViewOptions {
		ref<EditorUiModel> editorUiModel;
	};

	/**/

	class CellViewController {
	public:
		CellViewController(ref<EditorUiModel> editor_);

		~CellViewController();

	private:
		ref<EditorUiModel> _editor;
		UniquePtr<CellViewModel> _model;
		UniquePtr<CellViewView> _view;

		decltype(EditorUiModel::Scene::instance)::subscription_type _sceneSubscribe;
		u64 _universeRemoveHook = 0uLL;

	public:
		void setup(mref<CellViewOptions> options_);

	public:
		void onSelectLayer(const engine::cell::LayerId layer_);

		void onInspect(const bool inspect_);

		void onPin(const engine::cell::CellKey key_);

		void onUnpin(const engine::cell::CellKey key_);

		void onRefresh();

	public:
		[[nodiscard]] ref<const CellViewModel> getModel() const noexcept;

		[[nodiscard]] ref<const CellViewView> getView() const noexcept;

	private:
		void bindCellStreaming();

		void redraw();
	};

	/**/

	[[nodiscard]] extern UniquePtr<CellViewController> makeCellView(CellViewOptions options_);
}
