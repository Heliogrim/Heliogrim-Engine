#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	class InputDropdown;
	class InputFloat;
	class Surface;

	/**
	 * One field surface around a number and its unit dropdown, showing the merged states of both.
	 */
	class UnitFieldFrame final :
		public InheritMeta<UnitFieldFrame, Stack> {
	public:
		/** The surfaces are placed by the caller, which adds them as children. */
		UnitFieldFrame(
			sptr<InputFloat> number_,
			sptr<InputDropdown> unit_,
			sptr<Surface> frame_,
			sptr<Surface> line_,
			sptr<Surface> fill_
		);

		~UnitFieldFrame() override;

	private:
		sptr<InputFloat> _number;
		sptr<InputDropdown> _unit;

		sptr<Surface> _frame;
		sptr<Surface> _line;
		sptr<Surface> _fill;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		void onStyleStatesChanged() override;
	};
}
