#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	class PropertyService;
}

namespace hg::editor::ui::service {
	inline constexpr StringView globalTransformSection = "Global Transform";
	inline constexpr StringView localTransformSection = "Local Transform";

	[[nodiscard]] extern bool isTransformSection(const StringView section_);

	extern void registerTransformProperties(ref<PropertyService> service_);
}
