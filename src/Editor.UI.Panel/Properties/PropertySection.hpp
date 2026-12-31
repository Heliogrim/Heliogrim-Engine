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
	struct PropertySection;

	/* What keeps a section over a selection change: its property and occurrence. */
	using PropertySectionKey = std::pair<nmpt<const service::Property>, u32>;
	using PropertySectionList = engine::reflow::ListSource<PropertySectionKey, PropertySection>;

	struct PropertySection {
		[[nodiscard]] bool operator==(ref<const PropertySection>) const noexcept = default;

		nmpt<const service::Property> property;
		/* Of the target; unused for an actor. */
		ComponentTypeId componentType {};
		engine::acs::ComponentKey target;

		/* The nth section of this property in the list, from 0. */
		u32 occurrence = 0u;
		/* How many sections before this one have the same property and component type. */
		u32 sameTypeBefore = 0u;

		/* How many sections of the list, of any property, have the same title. */
		u32 sameTitleTotal = 0u;
		/* How many sections before this one have the same title and the same suffix. */
		u32 sameTitleBefore = 0u;
	};

	/* The component type which tells equal titles apart; empty where the title needs none. */
	[[nodiscard]] extern StringView titleSuffixOf(ref<const PropertySection> section_);
}
