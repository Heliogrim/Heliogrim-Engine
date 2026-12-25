#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	class CellViewController;
	class CellViewModel;
}

namespace hg::editor::ui {
	class CellViewView {
	public:
		CellViewView(
			ref<CellViewController> controller_,
			SharedPtr<engine::reflow::uikit::Card> main_,
			SharedPtr<engine::reflow::uikit::HorizontalLayout> layers_,
			SharedPtr<engine::reflow::uikit::Text> stats_,
			SharedPtr<engine::reflow::uikit::VerticalLayout> cells_
		);

	public:
		SharedPtr<engine::reflow::uikit::Card> main;

	private:
		ref<CellViewController> _controller;
		SharedPtr<engine::reflow::uikit::HorizontalLayout> _layers;
		SharedPtr<engine::reflow::uikit::Text> _stats;
		SharedPtr<engine::reflow::uikit::VerticalLayout> _cells;

	public:
		void display(ref<const CellViewModel> model_);
	};

	/**/

	[[nodiscard]] extern UniquePtr<CellViewView> makeCellViewView(_Inout_ ref<CellViewController> controller_);
}
