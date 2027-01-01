#include "ApplyCamera.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Graphics.Scene;

using namespace hg;

void hg::engine::reflow::applyCamera(
	ref<const CameraComponent> camera_,
	ref<graphics::scene::SceneView> view_,
	const float aspectRatio_,
	const float nearPlane_,
	const float farPlane_
) {

	// shortcut: a fixed height in universe units, take it from the camera once it has one
	constexpr auto orthoExtent = 360.F;

	const auto pose = camera_.getUniverseTransform();
	// A view turns the universe against the camera; inversedRotator() only negates the angles, which is no inverse
	const auto m = pose.rotator.asRotationMatrix();
	view_.updateView(
		pose.location,
		math::Rotator::fromRotationMatrix({ m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8] })
	);

	view_.updateProjection(
		camera_.getProjectMode() == graphics::CameraProjectionMode::ePerspective ?
			math::perspective(glm::radians(camera_.getFov()), aspectRatio_, nearPlane_, farPlane_) :
			math::ortho(-orthoExtent * aspectRatio_, orthoExtent * aspectRatio_, -orthoExtent, orthoExtent, nearPlane_, farPlane_)
	);
}
