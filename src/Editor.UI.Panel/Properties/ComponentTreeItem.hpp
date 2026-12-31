#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import std;
#endif

namespace hg::editor::ui {
	/* One component of the shown actor; two items are equal when their keys are. */
	struct ComponentTreeItem {
		engine::acs::ComponentKey key {};
		engine::acs::ComponentSerial parent = engine::acs::invalidSerial;
		String label {};
		bool hit = true;

		[[nodiscard]] bool operator==(ref<const ComponentTreeItem> other_) const noexcept {
			return key == other_.key;
		}
	};
}

template <>
struct std::hash<hg::editor::ui::ComponentTreeItem> {
	[[nodiscard]] std::size_t operator()(const hg::editor::ui::ComponentTreeItem& item_) const noexcept {
		// shortcut: the serial only, one tree shows the components of one actor
		return std::hash<hg::u32> {}(static_cast<hg::u32>(item_.key.serial));
	}
};
