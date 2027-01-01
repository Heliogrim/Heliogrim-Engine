#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Components;
import Engine.Graphics.Scene;
#endif

namespace hg::engine::reflow {
	/** Shows what the camera sees from its place in the universe, in an image with the ratio `aspectRatio_` (width to height). */
	// shortcut: the caller gives the clip planes, take them from the camera once it has its own
	extern void applyCamera(
		ref<const CameraComponent> camera_,
		ref<graphics::scene::SceneView> view_,
		const float aspectRatio_,
		const float nearPlane_,
		const float farPlane_
	);
}
