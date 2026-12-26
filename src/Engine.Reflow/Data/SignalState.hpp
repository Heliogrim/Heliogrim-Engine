#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	class BindingBase;
}

namespace hg::engine::reflow {
	/* Shared by a signal and its sources, so a source may outlive the signal. */
	template <class T_>
	struct SignalState {
		T_ value;
		Vector<wptr<BindingBase>> bindings;
	};
}
