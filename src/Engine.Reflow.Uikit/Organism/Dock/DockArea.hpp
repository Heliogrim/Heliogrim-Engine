#pragma once

#include "TabStack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Turns a DockTree into nested Splits and TabStacks and keeps one content widget per panel.
	 */
	class DockArea :
		public CompoundWidget {
	public:
		using this_type = DockArea;

	public:
		DockArea(
			ref<EventRouter> router_,
			wptr<Window> window_,
			std::function<sptr<Widget>(ref<const PanelId>)> makeContent_,
			std::function<String(ref<const PanelId>)> title_
		);

		~DockArea() override;

		[[nodiscard]] string getTag() const noexcept override;

	private:
		ref<EventRouter> _router;
		wptr<Window> _window;
		std::function<sptr<Widget>(ref<const PanelId>)> _makeContent;
		std::function<String(ref<const PanelId>)> _title;

		DockTree _tree;
		Vector<std::pair<PanelId, sptr<Widget>>> _contents;
		Vector<std::pair<u64, sptr<TabStack>>> _stacks;

	private:
		void detachContent(ref<const sptr<Widget>> content_);

		[[nodiscard]] sptr<Widget> contentFor(ref<const PanelId> panel_);

		void releaseContent(ref<const PanelId> panel_);

		void releaseAll();

		void rebuild();

		[[nodiscard]] sptr<Widget> build(const u64 node_, ref<const wptr<DockArea>> self_);

		[[nodiscard]] sptr<TabStack> stackWidget(const u64 stack_) const;

		void focusPanel(ref<const PanelId> panel_);

		void requestClose(ref<const PanelId> panel_);

		void changed();

	public:
		std::function<void(ref<const PanelId>)> onCloseRequested;

		/** Any structural, size, active or collapse change. */
		std::function<void()> onChanged;

		/** Every kept content widget the area drops, after it left its layout; unset: dropped inline. */
		std::function<void(ref<const PanelId>, mref<sptr<Widget>>)> onContentReleased;

	public:
		void setTree(mref<DockTree> tree_);

		[[nodiscard]] ref<const DockTree> tree() const;

		/** New tab after the active one, activated and focused. */
		void open(mref<PanelId> panel_, const Opt<u64> stack_);

		void close(ref<const PanelId> panel_);

		u64 move(ref<const PanelId> panel_, const u64 targetStack_, const DockSide side_);

		void setCollapsed(ref<const PanelId> panel_, const EdgeStrip strip_);

		[[nodiscard]] sptr<Widget> content(ref<const PanelId> panel_) const;

		void focusNextPanel(const bool backwards_);

		[[nodiscard]] Opt<PanelId> focusedPanel() const;

	public:
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;
	};
}
