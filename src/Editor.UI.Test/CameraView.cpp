#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>

#include "PanelTestKit.hpp"

import Editor.UI;
import Engine.ACS;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Graphics.Scene;
import std;

using namespace hg::engine::graphics::scene;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	/* A camera below the root of its actor, like one on an arm. */
	struct MountedCamera {
		VolatileActor<> actor;
		ptr<HierarchyComponent> root;
		ptr<CameraComponent> camera;
	};

	[[nodiscard]] MountedCamera mountCamera();

	void pose(ref<HierarchyComponent> component_, const math::fvec3 location_, const math::Rotator rotator_);

	/* Where a point given in the space of the camera shows up in its image. */
	[[nodiscard]] math::vec2 screenOf(ref<const CameraComponent> camera_, const math::fvec3 local_);

	void expectLooksAlongItsAxes(ref<const CameraComponent> camera_);
}

namespace hg::test {
	class CameraView :
		public testing::Test {
	protected:
		HeliogrimApi::test_engine::SpawnEngine _engine {};
	};

	TEST_F(CameraView, LooksAlongItsAxes) {
		const auto mounted = mountCamera();
		expectLooksAlongItsAxes(*mounted.camera);
	}

	TEST_F(CameraView, FollowsItsOffset) {
		const auto mounted = mountCamera();
		pose(*mounted.camera, { 3.F, 2.F, -6.F }, { 0.F, 0.F, 0.F });
		expectLooksAlongItsAxes(*mounted.camera);
	}

	TEST_F(CameraView, FollowsATurnedParent) {
		const auto mounted = mountCamera();
		pose(*mounted.root, { 1.F, 2.F, 3.F }, { 0.4F, 1.1F, -0.3F });
		pose(*mounted.camera, { 0.F, 2.F, -6.F }, { 0.5F, -0.2F, 0.1F });
		expectLooksAlongItsAxes(*mounted.camera);
	}

	TEST_F(CameraView, LooksBackwards) {
		const auto mounted = mountCamera();
		pose(*mounted.root, { 0.F, 0.F, 0.F }, { 0.F, 2.6F, 0.F });
		pose(*mounted.camera, { 0.F, 1.F, -4.F }, { 0.3F, 0.F, 0.F });
		expectLooksAlongItsAxes(*mounted.camera);
	}

	TEST_F(CameraView, UsesTheFieldOfView) {
		const auto mounted = mountCamera();
		const auto point = math::fvec3 { 0.F, 1.F, 10.F };

		mounted.camera->setFov(40.F);
		const auto narrow = std::abs(screenOf(*mounted.camera, point).y - 0.5F);
		mounted.camera->setFov(90.F);
		const auto wide = std::abs(screenOf(*mounted.camera, point).y - 0.5F);

		EXPECT_NEAR(narrow, 0.05F / std::tan(glm::radians(20.F)), 1e-3F);
		EXPECT_NEAR(wide, 0.05F, 1e-3F);
	}

	TEST_F(CameraView, OrthographicIgnoresTheDistance) {
		const auto mounted = mountCamera();
		mounted.camera->setProjectMode(engine::graphics::CameraProjectionMode::eOrthographic);

		const auto near = screenOf(*mounted.camera, { 144.F, 72.F, 5.F });
		const auto far = screenOf(*mounted.camera, { 144.F, 72.F, 40.F });
		EXPECT_NEAR(near.x, 0.6F, 1e-3F);
		EXPECT_NEAR(near.y, 0.4F, 1e-3F);
		EXPECT_NEAR(far.x, near.x, 1e-3F);
		EXPECT_NEAR(far.y, near.y, 1e-3F);
	}

	TEST_F(CameraView, DepthGrowsFromTheNearToTheFarPlane) {
		const auto mounted = mountCamera();
		for (const auto mode : { engine::graphics::CameraProjectionMode::ePerspective, engine::graphics::CameraProjectionMode::eOrthographic }) {
			mounted.camera->setProjectMode(mode);
			auto scene = SceneView { nullptr, nullptr };
			applyCamera(*mounted.camera, scene, 2.F, 0.5F, 48.F);

			const auto near = scene.universeToViewProjected(math::Location { 0.F, 0.F, 0.5F });
			const auto far = scene.universeToViewProjected(math::Location { 0.F, 0.F, 48.F });
			EXPECT_NEAR(near.z / near.w, 0.F, 1e-3F);
			EXPECT_NEAR(far.z / far.w, 1.F, 1e-3F);
		}
	}
}

/**/

namespace {
	MountedCamera mountCamera() {
		auto& registry = *engine::ActorModule::get()->getRegistry();
		auto created = CreateActor();
		auto* const root = &created->addComponent<HierarchyComponent>().value();
		auto* const camera = &created->addComponent<CameraComponent>().value();

		auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
		return { VolatileActor<> { std::move(moved) }, root, camera };
	}

	void pose(ref<HierarchyComponent> component_, const math::fvec3 location_, const math::Rotator rotator_) {
		auto next = component_.getLocalTransform();
		next.location() = math::Location { location_ };
		next.rotator() = rotator_;
		component_.setLocalTransform(next);
	}

	math::vec2 screenOf(ref<const CameraComponent> camera_, const math::fvec3 local_) {
		auto scene = SceneView { nullptr, nullptr };
		applyCamera(camera_, scene, 2.F, 0.5F, 48.F);

		const auto point = camera_.getUniverseTransform().matrix * math::fvec4 { local_, 1.F };
		return scene.universeToScreen(math::Location { point.x, point.y, point.z });
	}

	void expectLooksAlongItsAxes(ref<const CameraComponent> camera_) {
		const auto slope = std::tan(glm::radians(camera_.getFov()) * 0.5F);

		const auto ahead = screenOf(camera_, { 0.F, 0.F, 10.F });
		EXPECT_NEAR(ahead.x, 0.5F, 1e-3F);
		EXPECT_NEAR(ahead.y, 0.5F, 1e-3F);

		const auto right = screenOf(camera_, math::vec3_right + math::fvec3 { 0.F, 0.F, 10.F });
		EXPECT_NEAR(right.x, 0.5F + 0.025F / slope, 1e-3F);
		EXPECT_NEAR(right.y, 0.5F, 1e-3F);

		const auto up = screenOf(camera_, math::vec3_up + math::fvec3 { 0.F, 0.F, 10.F });
		EXPECT_NEAR(up.x, 0.5F, 1e-3F);
		EXPECT_NEAR(up.y, 0.5F - 0.05F / slope, 1e-3F);

		// Behind the camera nothing shows
		EXPECT_EQ(screenOf(camera_, { 0.F, 0.F, -10.F }).x, -1.F);
	}
}
