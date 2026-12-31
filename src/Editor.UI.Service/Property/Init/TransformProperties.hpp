#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	class PropertyService;
}

namespace hg::editor::ui::service {
	extern void registerTransformProperties(ref<PropertyService> service_);
}
