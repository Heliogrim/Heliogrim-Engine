#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	/** The branch each named switch renders. A plain value; a switch never selected renders branch 0. */
	class SwitchState {
	public:
		using this_type = SwitchState;

	private:
		DenseMap<String, u32> _branches;

	public:
		void select(const StringView switchName_, const u32 branch_);

		/** The selected branch, 0 when `select` never named the switch. */
		[[nodiscard]] u32 branchOf(const StringView switchName_) const;
	};
}
