#include "CameraFrustum.hpp"

import Engine.Common;

using namespace hg::engine::graphics;
using namespace hg;

void CameraFrustum::update(math::mat4 src_) {
	_planes[eLeft].x = src_[0].w + src_[0].x;
	_planes[eLeft].y = src_[1].w + src_[1].x;
	_planes[eLeft].z = src_[2].w + src_[2].x;
	_planes[eLeft].w = src_[3].w + src_[3].x;

	_planes[eRight].x = src_[0].w - src_[0].x;
	_planes[eRight].y = src_[1].w - src_[1].x;
	_planes[eRight].z = src_[2].w - src_[2].x;
	_planes[eRight].w = src_[3].w - src_[3].x;

	_planes[eTop].x = src_[0].w + src_[0].y;
	_planes[eTop].y = src_[1].w + src_[1].y;
	_planes[eTop].z = src_[2].w + src_[2].y;
	_planes[eTop].w = src_[3].w + src_[3].y;

	_planes[eBottom].x = src_[0].w - src_[0].y;
	_planes[eBottom].y = src_[1].w - src_[1].y;
	_planes[eBottom].z = src_[2].w - src_[2].y;
	_planes[eBottom].w = src_[3].w - src_[3].y;

	// depth runs from 0 to 1, not from -w to w
	_planes[eBack].x = src_[0].z;
	_planes[eBack].y = src_[1].z;
	_planes[eBack].z = src_[2].z;
	_planes[eBack].w = src_[3].z;

	_planes[eFront].x = src_[0].w - src_[0].z;
	_planes[eFront].y = src_[1].w - src_[1].z;
	_planes[eFront].z = src_[2].w - src_[2].z;
	_planes[eFront].w = src_[3].w - src_[3].z;

	for (auto& plane : _planes) {
		const float length = math::sqrtf(
			plane.x * plane.x +
			plane.y * plane.y +
			plane.z * plane.z
		);
		// An infinite projection has no plane at infinity, this one accepts everything.
		plane = length > 0.F ? plane / length : math::vec4 { 0.F, 0.F, 0.F, 1.F };
	}
}

bool CameraFrustum::checkSpherical(const math::vec3& origin_, const float radius_) const noexcept {
	for (auto plane : _planes) {
		if ((plane.x * origin_.x) + (plane.y * origin_.y) + (plane.z * origin_.z) + plane.w <= -radius_) {
			return false;
		}
	}

	return true;
}

const std::array<math::vec4, 6>& CameraFrustum::planes() const noexcept {
	return _planes;
}
