#pragma once

#include "DockSide.hpp"
#include "DockSplit.hpp"
#include "DockStack.hpp"
#include "EdgeStrip.hpp"
#include "PanelId.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	using DockNode = std::variant<DockSplit, DockStack>;

	/**
	 * Pure model of the dock layout: splits of tab stacks, plus edge-collapsed panels.
	 */
	class DockTree {
	public:
		DockTree();

	public:
		[[nodiscard]] u64 root() const noexcept;

		[[nodiscard]] ptr<const DockNode> node(const u64 id_) const noexcept;

		[[nodiscard]] ref<const Vector<DockNode>> nodes() const noexcept;

		/** Depth-first, left/top first. */
		[[nodiscard]] Vector<u64> stacks() const;

		[[nodiscard]] Opt<u64> stackOf(ref<const PanelId> panel_) const;

		void insertIntoStack(const u64 stack_, mref<PanelId> panel_, const Opt<u32> at_);

		/** Returns the stack now holding the panel; eCenter docks into the target stack. */
		u64 dock(const u64 targetStack_, const DockSide side_, mref<PanelId> panel_);

		/** Docks at the target, then removes from the source; own-stack only-panel moves are no-ops. */
		u64 move(ref<const PanelId> panel_, const u64 targetStack_, const DockSide side_);

		/** Returns the newly active panel of the affected stack (or of the sibling replacing an emptied stack). */
		Opt<PanelId> remove(ref<const PanelId> panel_);

		void activate(ref<const PanelId> panel_);

		void setFractions(const u64 split_, std::span<const float> fractions_);

		void setCollapsed(ref<const PanelId> panel_, const EdgeStrip strip_);

		[[nodiscard]] EdgeStrip collapsed(ref<const PanelId> panel_) const;

		[[nodiscard]] Vector<std::pair<PanelId, EdgeStrip>> collapsedPanels() const;

	private:
		Vector<DockNode> _nodes;
		u64 _root;
		u64 _next;

		Vector<std::pair<PanelId, EdgeStrip>> _collapsed;

	private:
		Opt<PanelId> removeAt(const u64 stack_, const u32 at_);

	public:
		[[nodiscard]] static DockTree single();

		[[nodiscard]] static Opt<DockTree> fromNodes(
			mref<Vector<DockNode>> nodes_,
			const u64 root_,
			mref<Vector<std::pair<PanelId, EdgeStrip>>> collapsed_
		);
	};
}
