#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import std;
#endif

namespace hg::editor::ui::service {
	/* Same equality as sameSubject: actor and serial, not the location. */
	using SceneHierarchyKey = std::pair<engine::acs::Uid, engine::acs::ComponentSerial>;

	[[nodiscard]] SceneHierarchyKey hierarchyKeyOf(ref<const engine::acs::ComponentKey> key_) noexcept;
}
