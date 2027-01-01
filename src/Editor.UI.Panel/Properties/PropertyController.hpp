#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Main;
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	class PropertyModel;
	struct HeadMenu;
	struct ComponentTreePopup;
	class PropertyView;
}

namespace hg::editor::ui::service {
	class PropertyService;
}

namespace hg::editor::ui {
	struct PropertyOptions {
		ref<EditorUiModel> editorUiModel;
		SharedPtr<service::PropertyService> service;
		sptr<engine::reflow::uikit::TooltipService> tooltips = {};
	};

	class PropertyController {
	public:
		explicit PropertyController(mref<PropertyOptions> options_);

		~PropertyController();

	private:
		ref<EditorUiModel> _editor;

		SharedPtr<PropertyModel> _model;
		/* Held weakly by what the button, the menu and the dialog do. */
		SharedPtr<HeadMenu> _more;
		/* Held weakly by what "+N" and its tree do. */
		SharedPtr<ComponentTreePopup> _tree;
		UniquePtr<PropertyView> _view;

	public:
		[[nodiscard]] ref<PropertyModel> getModel() noexcept;

		[[nodiscard]] ref<const PropertyModel> getModel() const noexcept;

		[[nodiscard]] ref<const PropertyView> getView() const noexcept;
	};

	/**/

	[[nodiscard]] extern UniquePtr<PropertyController> makeProperty(mref<PropertyOptions> options_);
}
