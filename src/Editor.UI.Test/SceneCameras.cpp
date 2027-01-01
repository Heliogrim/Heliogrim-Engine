#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>

#include "PanelTestKit.hpp"

import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Graphics.Components;
import std;

using namespace hg::editor::ui::service;
using namespace hg;

namespace hg::test {
	class SceneCameras :
		public testing::Test {
	protected:
		HeliogrimApi::test_engine::SpawnEngine _engine {};
	};

	TEST_F(SceneCameras, ListsOnlyCamerasByLabel) {
		const auto player = spawnActor<HierarchyComponent, CameraComponent>();
		const auto intro = spawnActor<HierarchyComponent, CameraComponent>();
		const auto unnamed = spawnActor<HierarchyComponent, CameraComponent>();
		const auto other = spawnActor<HierarchyComponent>();

		player->setLabel({ "Player" });
		cameraOf(*player)->setLabel({ "View" });
		intro->setLabel({ "Intro" });
		other->setLabel({ "Other" });

		const auto actors = std::array<ptr<Actor>, 4> { player.get(), other.get(), intro.get(), unnamed.get() };
		const auto cameras = collectSceneCameras(actors);

		ASSERT_EQ(cameras.size(), 3u);
		EXPECT_EQ(cameras[0].label, "Camera");
		EXPECT_EQ(cameras[1].label, "Intro");
		EXPECT_EQ(cameras[2].label, "View (Player)");
		EXPECT_EQ(std::addressof(cameras[2].camera.get().value()), cameraOf(*player));
	}

	TEST_F(SceneCameras, NamesTheCameraOfAnUnnamedActor) {
		const auto actor = spawnActor<HierarchyComponent, CameraComponent>();
		cameraOf(*actor)->setLabel({ "View" });

		const auto actors = std::array<ptr<Actor>, 1> { actor.get() };
		const auto cameras = collectSceneCameras(actors);
		ASSERT_EQ(cameras.size(), 1u);
		EXPECT_EQ(cameras[0].label, "View");
	}

	TEST_F(SceneCameras, ForgetsARemovedCamera) {
		auto actor = spawnActor<HierarchyComponent, CameraComponent>();
		const auto actors = std::array<ptr<Actor>, 1> { actor.get() };
		const auto cameras = collectSceneCameras(actors);
		ASSERT_EQ(cameras.size(), 1u);
		ASSERT_TRUE(cameras[0].camera.get().has_value());

		actor.reset();
		EXPECT_FALSE(cameras[0].camera.get().has_value());
	}
}
