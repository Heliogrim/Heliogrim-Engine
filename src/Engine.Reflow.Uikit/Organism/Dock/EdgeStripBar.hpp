#pragma once

#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/Stack.hpp>

#include "DockTree.hpp"
#include "EdgeStrip.hpp"
#include "PanelId.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Strip along one window edge with a button per collapsed panel.
	 */
	class EdgeStripBar final :
		public Stack {
	public:
		using this_type = EdgeStripBar;

		/** Thickness of the strip in px. */
		inline constexpr static float thickness = 22.F;

	public:
		explicit EdgeStripBar(const EdgeStrip edge_);

		~EdgeStripBar() override;

		[[nodiscard]] string getTag() const noexcept override;

	private:
		EdgeStrip _edge;
		sptr<Widget> _row;
		Vector<std::pair<PanelId, sptr<ActionButton>>> _buttons;

	public:
		[[nodiscard]] EdgeStrip edge() const noexcept;

		void addPanel(ref<const PanelId> panel_, const StringView title_, std::function<void()> onClick_);

		[[nodiscard]] sptr<Widget> buttonOf(ref<const PanelId> panel_) const;
	};
}
