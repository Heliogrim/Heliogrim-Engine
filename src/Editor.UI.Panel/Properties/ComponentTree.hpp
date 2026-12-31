#pragma once

#include "ComponentTreeItem.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	/* A searchable tree of the components of one actor. The search field keeps the focus, the tree is driven from it. */
	class ComponentTree :
		public InheritMeta<ComponentTree, engine::reflow::uikit::VerticalLayout> {
		friend SharedPtr<ComponentTree> makeComponentTree();

	public:
		using this_type = ComponentTree;
		using tree_type = engine::reflow::TreeView<ComponentTreeItem, std::type_identity_t>;

	public:
		ComponentTree();

		~ComponentTree() override;

	private:
		Vector<ComponentTreeItem> _items;
		Vector<ComponentTreeItem> _visible;
		String _filter;
		bool _hasItems = false;

		sptr<engine::reflow::uikit::SearchField> _search;
		sptr<tree_type> _tree;
		sptr<engine::reflow::uikit::VerticalLayout> _column;
		sptr<engine::reflow::Widget> _gap;
		sptr<engine::reflow::Widget> _empty;

	public:
		/* Both usually close the popup, and may drop the tree. */
		std::function<void(ref<const engine::acs::ComponentKey> key_)> onPick;
		std::function<void()> onClose;

	public:
		/* The first call highlights `shown_` and opens all items, later calls keep the folds. */
		void setItems(Vector<ComponentTreeItem> items_, ref<const engine::acs::ComponentKey> shown_);

		engine::reflow::EventReply invokeOnPreviewMouseButtonDown(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnPreviewKeyDown(ref<const engine::reflow::KeyboardEvent> event_) override;

	private:
		void build();

		void show(const bool expand_, Opt<ComponentTreeItem> highlight_);

		// Call last, the listener may destroy the tree
		void pick(const engine::acs::ComponentKey key_);

		[[nodiscard]] sptr<engine::reflow::Widget> makeRowContent(ref<const ComponentTreeItem> item_);
	};

	/**/

	[[nodiscard]] extern SharedPtr<ComponentTree> makeComponentTree();
}
