#pragma once

#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Exp/Button.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/Stack.hpp>

#include "DockTree.hpp"
#include "PanelId.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * An island: a framed header band with the tab pills above the content of the active tab; each tab's content sits in its own panel focus scope.
	 */
	class TabStack :
		public InheritMeta<TabStack, Stack> {
	public:
		using this_type = TabStack;

		/** Pointer travel in px before a pressed header turns into a tab drag. */
		inline constexpr static float dragThreshold = 6.F;

	public:
		explicit TabStack(ref<EventRouter> router_);

		~TabStack() override;

	public:
		/**
		 * Fires when a close button is clicked; the stack never removes the tab by itself.
		 */
		std::function<void(ref<const PanelId>)> onCloseRequested;

		/**
		 * Fires with the active tab when the collapse button is clicked; the stack never collapses the tab by itself.
		 */
		std::function<void(ref<const PanelId>)> onCollapseRequested;

		std::function<void(ref<const PanelId>)> onActivated;

		/**
		 * Fires once the pointer moved past `dragThreshold` while pressed on a header.
		 */
		std::function<void(ref<const PanelId>, const math::vec2 pointer_)> onTabDragStart;

		/**
		 * Makes the icon of a tab pill; the pill is passed as the state host. Unset: no icon.
		 */
		std::function<sptr<Widget>(ref<const PanelId>, ref<const Widget> host_)> makeIcon;

	private:
		struct Tab {
			PanelId id;
			sptr<FocusScope> scope;
			sptr<Button> header;
			sptr<Button> close;
		};

		ref<EventRouter> _router;
		Vector<Tab> _tabs;
		sptr<VerticalLayout> _column;
		sptr<Stack> _header;
		sptr<ActionButton> _collapse;
		sptr<HorizontalLayout> _headers;
		sptr<Stack> _content;
		Opt<PanelId> _active;

	public:
		void addTab(ref<const PanelId> id_, const StringView title_, sptr<Widget> content_, const Opt<u32> at_);

		void removeTab(ref<const PanelId> id_);

		/**
		 * Shows the tab and focuses its scope's remembered widget, or the scope itself without restoreFocus_ (pointer press).
		 */
		void activate(ref<const PanelId> id_, const bool restoreFocus_ = true);

		[[nodiscard]] Opt<PanelId> activeTab() const;

		[[nodiscard]] sptr<FocusScope> scopeOf(ref<const PanelId> id_) const;

		[[nodiscard]] sptr<Widget> headerOf(ref<const PanelId> id_) const;

		/**
		 * Marks the tab as having unsaved changes; the pill shows a dot in its slot while it is neither hovered nor selected.
		 */
		void setDirty(ref<const PanelId> id_, const bool dirty_);

		[[nodiscard]] bool isDirty(ref<const PanelId> id_) const;

		/**
		 * The slot of the pill, which requests the close on click.
		 */
		[[nodiscard]] sptr<Widget> closeButtonOf(ref<const PanelId> id_) const;

		/**
		 * The island's single collapse button for the active tab; null for any other tab.
		 */
		[[nodiscard]] sptr<Widget> collapseButtonOf(ref<const PanelId> id_) const;

	public:
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

	private:
		void rebuildHeaders();

		void shift(const bool backwards_);
	};
}
