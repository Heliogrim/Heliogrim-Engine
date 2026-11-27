#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** The branch each named switch renders. A plain value; a switch never selected renders branch 0. */
	class SwitchState {
	public:
		using this_type = SwitchState;

	private:
		std::map<String, u32, std::less<>> _branches;

	public:
		void select(StringView switchName_, u32 branch_);

		/** The selected branch, 0 when `select` never named the switch. */
		[[nodiscard]] u32 branchOf(StringView switchName_) const;
	};
}
