#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::agent {
	/** The name of a known asset or component type, the hash as text for any other. */
	[[nodiscard]] String typeName(const type_id typeId_);
}
