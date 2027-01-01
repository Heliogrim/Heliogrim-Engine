#include "pch.h"

/**/

import Editor.UI;
import Engine.Common;
import Engine.Graphics.Scene;
import std;

using namespace hg::engine::graphics::scene;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void expectNear(ref<const math::Location> actual_, const math::fvec3 expected_);

	[[nodiscard]] math::vec2 screenOf(ref<const FreeView> view_, ref<const math::Location> location_);
}

namespace hg::test {
	TEST(FreeView, StaysWithoutInput) {
		auto view = FreeView {};
		view.fly({}, 1.F);
		view.fly({ .forward = true, .left = true, .backward = true, .right = true, .up = true, .down = true }, 1.F);

		expectNear(view.location(), { 0.F, 0.F, -5.F });
	}

	TEST(FreeView, FliesAlongItsAxes) {
		auto view = FreeView {};
		view.fly({ .forward = true }, 1.F);
		expectNear(view.location(), { 0.F, 0.F, 0.F });

		view.fly({ .backward = true, .boost = true }, 1.F);
		expectNear(view.location(), { 0.F, 0.F, -20.F });

		view.fly({ .up = true }, 1.F);
		expectNear(view.location(), math::fvec3 { 0.F, 0.F, -20.F } + math::vec3_up * 5.F);

		view.fly({ .down = true }, 1.F);
		expectNear(view.location(), { 0.F, 0.F, -20.F });
	}

	TEST(FreeView, FliesWhereItLooks) {
		auto view = FreeView {};
		view.look(0.6F, 0.3F);

		auto target = view;
		target.fly({ .forward = true }, 1.F);
		const auto ahead = screenOf(view, target.location());
		EXPECT_NEAR(ahead.x, 0.5F, 1e-3F);
		EXPECT_NEAR(ahead.y, 0.5F, 1e-3F);

		auto right = target;
		right.fly({ .right = true }, 0.1F);
		EXPECT_GT(screenOf(view, right.location()).x, 0.53F);

		auto left = target;
		left.fly({ .left = true }, 0.1F);
		EXPECT_LT(screenOf(view, left.location()).x, 0.47F);

		auto behind = view;
		behind.fly({ .backward = true }, 1.F);
		EXPECT_EQ(screenOf(view, behind.location()).x, -1.F);
	}

	TEST(FreeView, ShowsSeventyDegreesFromTopToBottom) {
		constexpr auto distance = 5.F;
		const auto view = FreeView {};
		const auto reach = distance * std::tan(35.F * std::numbers::pi_v<float> / 180.F);

		const auto up = screenOf(view, math::Location { 0.F, reach, 0.F });
		const auto down = screenOf(view, math::Location { 0.F, -reach, 0.F });
		EXPECT_NEAR(up.y, 0.F, 1e-3F);
		EXPECT_NEAR(down.y, 1.F, 1e-3F);

		/* twice as wide as high */
		const auto side = screenOf(view, math::Location { 2.F * reach, 0.F, 0.F });
		EXPECT_NEAR(std::abs(side.x - 0.5F), 0.5F, 1e-3F);
	}

	TEST(FreeView, ShowsWhatIsBetweenItsClipPlanes) {
		auto view = FreeView {};
		view.setClipPlanes(2.F, 5000.F);
		EXPECT_EQ(view.nearPlane(), 2.F);
		EXPECT_EQ(view.farPlane(), 5000.F);

		auto scene = SceneView { nullptr, nullptr };
		view.applyTo(scene, 1.F);
		const auto depthAt = [&scene](const float distance_) {
			const auto clip = scene.universeToViewProjected(math::Location { 0.F, 0.F, distance_ - 5.F });
			return clip.z / clip.w;
		};
		EXPECT_NEAR(depthAt(2.F), 0.F, 1e-3F);
		EXPECT_NEAR(depthAt(5000.F), 1.F, 1e-3F);
		EXPECT_LT(depthAt(1.F), 0.F);
		EXPECT_GT(depthAt(6000.F), 1.F);
	}

	TEST(FreeView, InfiniteFarPlaneStops) {
		auto view = FreeView {};
		EXPECT_DEATH(view.setClipPlanes(0.5F, std::numeric_limits<float>::infinity()), "");
	}

	TEST(FreeView, LookingKeepsThePlace) {
		auto view = FreeView {};
		view.look(0.5F, -0.25F);
		view.look(0.5F, 0.F);

		expectNear(view.location(), { 0.F, 0.F, -5.F });
		EXPECT_NEAR(view.rotator().yaw(), 1.F, 1e-5F);
		EXPECT_NEAR(view.rotator().pitch(), -0.25F, 1e-5F);
	}

	TEST(FreeView, TwoViewsShowTwoPlaces) {
		auto first = FreeView {};
		const auto second = FreeView {};
		first.fly({ .up = true }, 1.F);

		auto firstScene = SceneView { nullptr, nullptr };
		auto secondScene = SceneView { nullptr, nullptr };
		first.applyTo(firstScene, 1.F);
		second.applyTo(secondScene, 1.F);

		expectNear(firstScene.getOrigin(), first.location().into());
		expectNear(secondScene.getOrigin(), { 0.F, 0.F, -5.F });
	}
}

/**/

namespace {
	void expectNear(ref<const math::Location> actual_, const math::fvec3 expected_) {
		const auto actual = actual_.into();
		EXPECT_NEAR(actual.x, expected_.x, 1e-4F);
		EXPECT_NEAR(actual.y, expected_.y, 1e-4F);
		EXPECT_NEAR(actual.z, expected_.z, 1e-4F);
	}

	math::vec2 screenOf(ref<const FreeView> view_, ref<const math::Location> location_) {
		auto scene = SceneView { nullptr, nullptr };
		view_.applyTo(scene, 2.F);
		return scene.universeToScreen(location_);
	}
}
