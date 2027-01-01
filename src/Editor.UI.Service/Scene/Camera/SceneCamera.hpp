#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Graphics.Components;
#endif

namespace hg::editor::ui::service {
	struct SceneCamera {
		String label;
		ComponentRef<CameraComponent> camera;
	};
}
