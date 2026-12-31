#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	class PropertyService;
}

namespace hg::editor::ui::service {
	extern void registerGeometryProperties(ref<PropertyService> service_);
}
