#pragma once

#include "EdgeStripBar.hpp"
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

		Opt<PanelId> _drag;
		sptr<Host> _markerHost;
		Opt<u64> _markerStack;

		Vector<sptr<EdgeStripBar>> _strips;
		Opt<PopupHandle> _popup;
		Opt<PanelId> _popupPanel;

		sptr<ActionButton> _expand;

		// shortcut: PanelId has no hash, so the dirty set is a linear Vector; use a DenseSet once PanelId hashes.
		Vector<PanelId> _dirty;

	public:
		std::function<void(ref<const PanelId>)> onCloseRequested;

		/** Asked when a dragged tab is released outside the window; unset: no tear-out. */
		std::function<bool(ref<const PanelId>)> canTearOut;

		/** A dragged tab released outside the window; the position is in screen coordinates. */
		std::function<void(ref<const PanelId>, const math::vec2 screen_)> onTearOut;

		/** Any structural, size, active or collapse change. */
		std::function<void()> onChanged;

		/** Every kept content widget the area drops, after it left its layout; unset: dropped inline. */
		std::function<void(ref<const PanelId>, mref<sptr<Widget>>)> onContentReleased;

		/** Makes the icon of a tab pill, handed to every tab stack the area builds; unset: no icons. */
		std::function<sptr<Widget>(ref<const PanelId>, ref<const Widget>)> makeTabIcon;

	public:
		void setTree(mref<DockTree> tree_);

		/** Marks the panel's tab as dirty; kept across rebuilds, not persisted. */
		void setDirty(ref<const PanelId> panel_, const bool dirty_);

		[[nodiscard]] ref<const DockTree> tree() const;

		/** New tab after the active one, activated and focused. */
		void open(mref<PanelId> panel_, const Opt<u64> stack_);

		void close(ref<const PanelId> panel_);

		u64 move(ref<const PanelId> panel_, const u64 targetStack_, const DockSide side_);

		void setCollapsed(ref<const PanelId> panel_, const EdgeStrip strip_);

		[[nodiscard]] sptr<Widget> content(ref<const PanelId> panel_) const;

		void focusNextPanel(const bool backwards_);

		[[nodiscard]] Opt<PanelId> focusedPanel() const;

		/** Closes the collapsed-panel popup when open and ends a running drag; the editor calls it before it unmounts. */
		void closeOverlays();

		/** Edge strip button of a collapsed panel; null when the panel is not collapsed. */
		[[nodiscard]] sptr<Widget> stripButtonOf(ref<const PanelId> panel_) const;

		/** Expand action of the open popup; null while none is open. */
		[[nodiscard]] sptr<Widget> expandButton() const;

	public:
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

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

		[[nodiscard]] Opt<u64> stackAt(const math::vec2 point_) const;

		void beginDrag(ref<const PanelId> panel_, const math::vec2 pointer_);

		void updateMarkers(const math::vec2 pointer_);

		/** Drops the marker overlay; the drag itself stays. */
		void removeMarkers();

		/** Ends a drag without a result: no markers, no capture left to this area's drag. */
		void cancelDrag();

		void openPopup(ref<const PanelId> panel_, ref<const sptr<EdgeStripBar>> strip_);

		/** Returns the popup's content to the area's custody; no hook fires. */
		void dropPopup();

		void closePopup();

		[[nodiscard]] EdgeStrip nearestEdge(ref<const sptr<TabStack>> stack_) const;

		void finishDrag(const math::vec2 pointer_);

		/** The one place that turns window-local points into screen points. */
		[[nodiscard]] math::vec2 toScreen(const math::vec2 local_) const;
	};
}
