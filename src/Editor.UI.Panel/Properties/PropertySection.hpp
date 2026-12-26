#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::editor::ui::service {
	struct Property;
}

namespace hg::editor::ui {
	struct PropertySection {
		[[nodiscard]] bool operator==(ref<const PropertySection>) const noexcept = default;

		nmpt<const service::Property> property;
		/* The nth section of this property in the list, from 0. */
		u32 occurrence = 0u;
		/* How many sections before this one have the same title, of any property. */
		u32 sameTitleBefore = 0u;
		engine::acs::ComponentKey target;
	};

	/* What keeps a section over a selection change: its property and occurrence. */
	using PropertySectionKey = std::pair<nmpt<const service::Property>, u32>;
	using PropertySectionList = engine::reflow::ListSource<PropertySectionKey, PropertySection>;
}
