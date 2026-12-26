#pragma once

#include "SceneHierarchyModel.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	class SceneHierarchyController;
}

namespace hg::editor::ui {
	/* The visible rows of the hierarchy; a click selects one, the arrow keys move over them and open or close them. */
	class SceneHierarchyList :
		public InheritMeta<SceneHierarchyList, engine::reflow::uikit::VScrollBox> {
	public:
		using this_type = SceneHierarchyList;

		using source_type = engine::reflow::ListSource<SceneHierarchyModel::key_type, SceneHierarchyModel::row_type>;

	public:
		SceneHierarchyList(ref<SceneHierarchyController> controller_, sptr<source_type> source_);

		~SceneHierarchyList() override;

	private:
		ptr<SceneHierarchyController> _controller;
		sptr<source_type> _source;

	public:
		/* The list may outlive the controller, input is ignored from then on. */
		void detach() noexcept;

	public:
		[[nodiscard]] ref<const sptr<source_type>> source() const noexcept;

	public:
		engine::reflow::EventReply invokeOnMouseButtonDown(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::reflow::KeyboardEvent> event_) override;

	private:
		/* Index of the selected row, the count of rows when none is selected. */
		[[nodiscard]] std::size_t selectedIndex() const;

		void selectRow(const std::size_t index_);
	};
}
