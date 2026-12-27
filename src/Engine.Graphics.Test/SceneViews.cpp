#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics.Scene.Gpu;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics::scene;

namespace {
	/** Smallest signed distance of a camera-relative point to the planes; negative is outside. */
	[[nodiscard]] f32 insideBy(ref<const ViewRecord> record_, ref<const math::fvec3> point_);

	[[nodiscard]] bool has(ref<const ViewRecord> record_, const ViewFlag flag_);

	[[nodiscard]] ViewDesc cameraAt(ref<const math::fvec3> eye_);
}

namespace hg::test {
	TEST(SceneViews, PlanesAreRelativeToTheCamera) {
		// far from the origin, looking along +x
		const auto eye = math::fvec3 { 5000.F, 20.F, -300.F };
		const auto record = makeViewRecord(cameraAt(eye));

		for (auto axis = 0; axis < 3; ++axis) {
			EXPECT_NEAR(record.current.cameraOffset[axis], eye[axis], 1e-2F);
		}
		EXPECT_GT(insideBy(record, { 10.F, 0.F, 0.F }), 0.F);
		EXPECT_LT(insideBy(record, { -10.F, 0.F, 0.F }), 0.F);
		EXPECT_LT(insideBy(record, { .5F, 0.F, 0.F }), 0.F);
		EXPECT_LT(insideBy(record, { 101.F, 0.F, 0.F }), 0.F);
		EXPECT_LT(insideBy(record, { 10.F, 11.F, 0.F }), 0.F);
	}

	TEST(SceneViews, JitterMovesThePlanes) {
		auto desc = cameraAt({});
		const auto centred = makeViewRecord(desc);
		desc.jitter = { .1F, 0.F };
		const auto jittered = makeViewRecord(desc);

		// view space right is world +z
		const auto edge = math::fvec3 { 10.F, 0.F, 9.5F };
		EXPECT_GT(insideBy(centred, edge), 0.F);
		EXPECT_LT(insideBy(jittered, edge), 0.F);
		EXPECT_EQ(jittered.current.projection[2], desc.projection[2]);
	}

	TEST(SceneViews, HistoryNeedsAPreviousRecord) {
		const auto first = makeViewRecord(cameraAt({ 1.F, 2.F, 3.F }));
		EXPECT_FALSE(has(first, ViewFlag::eHistoryValid));
		EXPECT_EQ(first.previous.cameraOffset, first.current.cameraOffset);

		const auto second = makeViewRecord(cameraAt({ 4.F, 2.F, 3.F }), &first);
		EXPECT_TRUE(has(second, ViewFlag::eHistoryValid));
		EXPECT_EQ(second.previous.cameraOffset, first.current.cameraOffset);
		EXPECT_NE(second.previous.cameraOffset, second.current.cameraOffset);
	}

	TEST(SceneViews, ShadowViewMeasuresDistancesFromTheCamera) {
		auto desc = cameraAt({ 100.F, 0.F, 0.F });
		desc.kind = ViewKind::eShadow;
		desc.singlePhase = true;
		desc.depthGreater = true;
		desc.projection = math::ortho(-10.F, 10.F, -10.F, 10.F, 0.F, 50.F);
		desc.extent = { 2048.F, 2048.F };
		desc.distanceOrigin = SomeVal<math::fvec3>(math::fvec3 { 90.F, 5.F, 0.F });
		const auto record = makeViewRecord(desc);

		EXPECT_EQ(record.flags & 0xFu, static_cast<u32>(ViewKind::eShadow));
		EXPECT_TRUE(has(record, ViewFlag::eOrthographic));
		EXPECT_TRUE(has(record, ViewFlag::eSinglePhase));
		EXPECT_TRUE(has(record, ViewFlag::eDepthGreater));
		EXPECT_FALSE(has(makeViewRecord(cameraAt({})), ViewFlag::eDepthGreater));
		EXPECT_NEAR(record.distanceOrigin.x, -10.F, 1e-3F);
		EXPECT_NEAR(record.distanceOrigin.y, 5.F, 1e-3F);
		// 20 m over 2048 pixels
		EXPECT_NEAR(record.projScale, 102.4F, 1e-2F);
	}
}

/**/

namespace {
	f32 insideBy(ref<const ViewRecord> record_, ref<const math::fvec3> point_) {
		auto least = std::numeric_limits<f32>::infinity();
		for (const auto& plane : record_.frustum) {
			least = std::min(least, math::fvec3 { plane.x, plane.y, plane.z }.dot(point_) + plane.w);
		}
		return least;
	}

	bool has(ref<const ViewRecord> record_, const ViewFlag flag_) {
		return (record_.flags & static_cast<u32>(flag_)) != 0u;
	}

	ViewDesc cameraAt(ref<const math::fvec3> eye_) {
		auto desc = ViewDesc {};
		desc.view = math::lookAt(eye_, eye_ + math::fvec3 { 1.F, 0.F, 0.F }, math::fvec3 { 0.F, 1.F, 0.F });
		desc.projection = math::perspective(math::pih_f, 1.F, 1.F, 100.F);
		desc.extent = { 1024.F, 1024.F };
		return desc;
	}
}
