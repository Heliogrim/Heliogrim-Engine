#include "SceneHierarchyKey.hpp"

import Engine.ACS;
import Engine.Common;

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg::engine::acs;
using namespace hg;

SceneHierarchyKey service::hierarchyKeyOf(ref<const ComponentKey> key_) noexcept {
	return { key_.actor, key_.serial };
}
