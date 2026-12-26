#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	class SceneHierarchyController;
	class SceneHierarchyList;
}

namespace hg::editor::ui {
	class SceneHierarchyView {
	public:
		SceneHierarchyView(SharedPtr<engine::reflow::uikit::Card> main_, sptr<SceneHierarchyList> list_);

	public:
		SharedPtr<engine::reflow::uikit::Card> main;
		sptr<SceneHierarchyList> list;
	};

	/**/

	[[nodiscard]] extern UniquePtr<SceneHierarchyView> makeSceneHierarchyView(_Inout_ ref<SceneHierarchyController> controller_);
}
