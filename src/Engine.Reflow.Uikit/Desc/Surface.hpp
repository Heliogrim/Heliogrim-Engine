#pragma once

#include "../Atom/Paint.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * A paint which takes its style from a component style and its state layers, on top of an instance rule.
	 */
	class Surface :
		public InheritMeta<Surface, Paint> {
	public:
		Surface();

		~Surface() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		String component;
		theming::StyleRule<PaintStyleAttributes> instance;

		/**
		 * When set, the style resolves with the parent's states merged in, so the surface follows its host.
		 */
		bool inheritStates = false;

		/**
		 * When set, the style resolves with this widget's states merged in instead of the parent's. The host must outlive the surface.
		 */
		nmpt<const Widget> stateHost {};

	public:
		void onStyleStatesChanged() override;

		void cascadeContextChange(bool invalidate_) override;

	private:
		void restyle();
	};

	/**
	 * A surface of the given component style which follows its parent's interactive states.
	 */
	[[nodiscard]] sptr<Surface> makeStateSurface(const StringView component_);

	/**
	 * A fixed gap whose size the theme owns, so no visual value lives in the kit.
	 */
	[[nodiscard]] sptr<Surface> makeSpacer(const StringView component_);

	/**
	 * A "field" surface which follows the focus, invalid and disabled states of the given input.
	 */
	[[nodiscard]] sptr<Surface> makeFieldSurface(ref<InputBase> host_);
}
