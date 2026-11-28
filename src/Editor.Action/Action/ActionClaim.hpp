#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Pedantic.Resource;
import std;
#endif

namespace hg::editor {
	/**
	 * Key is the address of the claimed object (Level, asset, ...); key 0 is reserved for the manager's global claim.
	 */
	struct ActionClaim {
		std::uintptr_t key;
		ResourceAccessMode mode;
	};
}
