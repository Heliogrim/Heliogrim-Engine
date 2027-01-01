#include "FreeView.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Graphics.Scene;
import std;

using namespace hg::engine::reflow;
using namespace hg;

void FreeView::fly(const Controls controls_, const float seconds_) {
	const auto heading = math::Rotator { 0.F, _rotator.yaw(), 0.F };
	auto forward = math::Rotator::combine(heading, math::Rotator { _rotator.pitch(), 0.F, 0.F }).into().__forward();
	forward.x *= -1.F;
	const auto right = heading.into()._left();

	auto delta = math::fvec3 { 0.F };
	if (controls_.forward != controls_.backward) {
		delta += controls_.forward ? forward.normalize() : -forward.normalize();
	}

	if (controls_.left != controls_.right) {
		delta += controls_.right ? right.normalized() : -right.normalized();
	}

	if (controls_.up != controls_.down) {
		delta += controls_.up ? math::vec3_up : math::vec3_down;
	}

	if (delta.zero()) {
		return;
	}

	const auto distance = (controls_.boost ? 20.F : 5.F) * seconds_;
	_location = math::Location(_location.into() + delta.normalize() * distance);
}

void FreeView::look(const float yaw_, const float pitch_) {
	_rotator = _rotator + math::Rotator { pitch_, yaw_, 0.F };
}

void FreeView::setClipPlanes(const float near_, const float far_) {
	::hg::assertrt(near_ > 0.F && near_ < far_ && std::isfinite(far_));
	_nearPlane = near_;
	_farPlane = far_;
}

ref<const math::Location> FreeView::location() const noexcept {
	return _location;
}

ref<const math::Rotator> FreeView::rotator() const noexcept {
	return _rotator;
}

float FreeView::nearPlane() const noexcept {
	return _nearPlane;
}

float FreeView::farPlane() const noexcept {
	return _farPlane;
}

void FreeView::applyTo(ref<graphics::scene::SceneView> view_, const float aspectRatio_) const {
	view_.updateView(_location, _rotator);
	view_.updateProjection(math::perspective(glm::radians(_fov), aspectRatio_, _nearPlane, _farPlane));
}
