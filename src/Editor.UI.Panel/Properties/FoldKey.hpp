#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	struct Property;
}

namespace hg::editor::ui {
	/* What a fold of the panel is remembered by. */
	struct FoldKey {
		[[nodiscard]] bool operator==(ref<const FoldKey>) const noexcept = default;

		nmpt<const service::Property> property;
		/* Of the component; the default for an actor. */
		ComponentTypeId type {};
		/* The nth section of this property and type in the list, from 0. */
		u32 occurrence = 0u;
		/* The Advanced fold of the section, not the section itself. */
		bool advanced = false;
	};

	[[nodiscard]] inline FoldKey advancedKeyOf(FoldKey key_) {
		key_.advanced = true;
		return key_;
	}
}
