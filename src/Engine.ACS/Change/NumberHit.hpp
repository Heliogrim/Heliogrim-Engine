#pragma once

#include "ChangeKinds.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class HierarchyComponent;
}

namespace hg::engine::acs {
	/** A component that changed for a reader, or whose own numbers did if it is `shared`. */
	struct NumberHit {
	public:
		ptr<HierarchyComponent> component = nullptr;
		ChangeKinds kinds {};
		// Only its actor tells which components changed.
		bool shared = false;
	};
}
