#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	struct SceneHierarchyRow {
		[[nodiscard]] bool operator==(ref<const SceneHierarchyRow>) const noexcept = default;

		engine::acs::ComponentKey key;
		u32 depth = 0u;
		bool hasChildren = false;
		bool expanded = false;
		bool selected = false;
		String label;
	};
}
