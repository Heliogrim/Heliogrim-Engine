#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui {
	/* A component of an actor as the panel names it. */
	struct PropertyComponent {
		engine::acs::ComponentKey key;
		engine::acs::ComponentSerial parent;
		StringView type;
		String name;
		/* 0, or 2.. for the later ones of components with equal name and type. */
		u32 number;

		[[nodiscard]] bool operator==(ref<const PropertyComponent>) const = default;
	};

	/**/

	/* "Lamp \u00B7 Point Light", without a name "Point Light", then the number. */
	[[nodiscard]] extern String chipLabelOf(ref<const PropertyComponent> component_);
}
