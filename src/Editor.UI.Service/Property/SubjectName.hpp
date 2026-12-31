#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	/* The name of a component type as the editor shows it; "Component" for a type without one. */
	[[nodiscard]] StringView componentTypeName(ref<const ComponentTypeId> typeId_);
}
