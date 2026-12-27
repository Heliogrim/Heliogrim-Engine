module Engine.Graphics.Scene.Gpu;

import Engine.Common;
import Engine.Graphics;
import glm;
import std;

import :Views;

using namespace hg::engine::graphics::scene;
using namespace hg::engine::graphics;
using namespace hg;

ViewRecord hg::engine::graphics::scene::makeViewRecord(
	ref<const ViewDesc> desc_,
	const nmpt<const ViewRecord> previous_
) {
	const auto& view = desc_.view;
	const auto axis = [&](const size_t column_) { return math::fvec3 { view[column_].x, view[column_].y, view[column_].z }; };
	const auto shift = axis(3);
	const auto camera = math::fvec3 { -axis(0).dot(shift), -axis(1).dot(shift), -axis(2).dot(shift) };

	auto record = ViewRecord {};
	record.current = ViewData {
		.jitterX = desc_.jitter.x,
		.cameraOffset = camera,
		.jitterY = desc_.jitter.y,
		.rotation = {
			math::fvec4 { view[0].x, view[1].x, view[2].x, 0.F },
			math::fvec4 { view[0].y, view[1].y, view[2].y, 0.F },
			math::fvec4 { view[0].z, view[1].z, view[2].z, 0.F }
		},
		.projection = desc_.projection
	};
	record.previous = previous_ != nullptr ? previous_->current : record.current;

	auto jitter = math::fmat4 { 1.F };
	jitter[3] = math::fvec4 { desc_.jitter.x, desc_.jitter.y, 0.F, 1.F };
	auto rotation = view;
	rotation[3] = math::fvec4 { 0.F, 0.F, 0.F, 1.F };
	auto frustum = CameraFrustum {};
	frustum.update(jitter * desc_.projection * rotation);
	record.frustum = frustum.planes();

	record.sphere = math::fvec4 { 0.F, 0.F, 0.F, desc_.radius };
	if (desc_.distanceOrigin.has_value()) {
		record.distanceOrigin = *desc_.distanceOrigin - camera;
	}
	record.projScale = std::abs(desc_.projection[1][1]) * .5F * desc_.extent.y;
	record.extent = desc_.extent;

	const auto flag = [&](const bool set_, const ViewFlag flag_) { record.flags |= set_ ? static_cast<u32>(flag_) : 0u; };
	record.flags = static_cast<u32>(desc_.kind);
	flag(desc_.singlePhase, ViewFlag::eSinglePhase);
	flag(desc_.depthGreater, ViewFlag::eDepthGreater);
	flag(desc_.projection[2][3] == 0.F, ViewFlag::eOrthographic);
	flag(previous_ != nullptr, ViewFlag::eHistoryValid);

	record.hzbSlot = desc_.hzbSlot;
	record.includeMask = desc_.includeMask;
	record.excludeMask = desc_.excludeMask;
	record.cullDistanceScale = desc_.cullDistanceScale;
	record.minScreenSizeScale = desc_.minScreenSizeScale;
	record.lodScale = desc_.lodScale;
	record.lastDrawnSerial = desc_.lastDrawnSerial;
	return record;
}
