#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Main;
import Editor.UI.Service;
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::editor::ui {
	/* Runs the read while the resource is claimed; false, without running it, when the resource is busy. */
	using SceneHierarchyClaim = std::function<bool(std::uintptr_t, FnRef<void()>)>;

	/**/

	class SceneHierarchyModel {
	public:
		using key_type = service::SceneHierarchyKey;
		using row_type = service::SceneHierarchyRow;

	private:
		struct State;

	public:
		/* An empty claim reads without one. */
		SceneHierarchyModel(ref<EditorUiModel> editor_, mref<SceneHierarchyClaim> claim_);

		~SceneHierarchyModel();

	private:
		/* Shared with the row sources, which may outlive the model. */
		sptr<State> _state;

	public:
		void toggle(ref<const key_type> key_);

		[[nodiscard]] bool isExpanded(ref<const key_type> key_) const noexcept;

	public:
		/* The visible rows, polled from the scene of the editor. */
		[[nodiscard]] sptr<engine::reflow::ListSource<key_type, row_type>> rows() const;
	};
}
