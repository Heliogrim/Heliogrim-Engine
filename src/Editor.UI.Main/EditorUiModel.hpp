#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Rx;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	struct EditorUiModel {
		struct Scene {
			/* Set it before the old universe is destroyed, the hierarchy polls it. */
			rx::Subject<Variant<nmpt<engine::core::Universe>, nmpt<engine::core::Level>, nmpt<Actor>>> instance;
			engine::reflow::Signal<engine::acs::ComponentKey> selected {};
		} scene;
	};
}
