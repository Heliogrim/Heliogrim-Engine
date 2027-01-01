#include "pch.h"

/**/

#include <Engine.Common/Functional/FnRef.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Level;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace eui = ::hg::editor::ui;

namespace hg::test {
	class ViewSelector :
		public ::testing::Test {
	protected:
		HeliogrimApi::test_engine::SpawnEngine engine {};
		eui::EditorUiModel model {};
		decltype(core::make_root_like_level()) level = core::make_root_like_level();
		bool busy = false;

		sptr<Viewport> first;
		sptr<Viewport> second;
		sptr<Widget> selector;
		std::optional<FieldHost> host;

	protected:
		void SetUp() override {
			TestWindowManager::install();
			model.scene.instance.set(nmpt<core::Level> { level.get() });
			first = make_sptr<Viewport>();
			second = make_sptr<Viewport>();
			selector = makeSelector(first);
			host.emplace();
			host->show(selector);
		}

		void TearDown() override {
			host.reset();
			selector.reset();
			second.reset();
			first.reset();
			WindowManager::destroy();
		}

	protected:
		[[nodiscard]] sptr<Widget> makeSelector(ref<const sptr<Viewport>> viewport_) {
			auto claim = [this](std::uintptr_t, FnRef<void()> read_) {
				if (not busy) {
					read_();
				}
				return not busy;
			};
			return eui::makeViewSelector(model, ::hg::move(claim), viewport_);
		}

		ptr<Actor> addCamera(ref<const String> label_) {
			auto* const actor = level->addActor(spawnActor<HierarchyComponent, CameraComponent>());
			actor->setLabel({ .text = label_ });
			return actor;
		}

		void settle() {
			host->tick(std::chrono::milliseconds { 300 });
			host->tick();
			host->reflow();
		}

		[[nodiscard]] sptr<uikit::InputDropdown> dropdown() const {
			return allOf<uikit::InputDropdown>(selector).front();
		}

		void pick(const u32 index_) {
			const auto field = dropdown();
			field->setValue(index_);
			field->updateValueAndValidity();
			settle();
		}

		[[nodiscard]] String shown() const {
			return String { allOf<uikit::Text>(dropdown()).front()->getText() };
		}

		[[nodiscard]] bool showsNotice() const {
			return not allOf<uikit::Button>(selector).empty();
		}
	};

	TEST_F(ViewSelector, StartsInTheFreeView) {
		addCamera("Intro");
		settle();
		EXPECT_EQ(first->activeCamera(), nullptr);
		EXPECT_EQ(shown(), "Free view");
		EXPECT_FALSE(showsNotice());
	}

	TEST_F(ViewSelector, SwitchesBetweenCamerasAndBack) {
		const auto* const outro = addCamera("Outro");
		const auto* const intro = addCamera("Intro");
		settle();

		pick(1u);
		EXPECT_EQ(first->activeCamera(), cameraOf(*intro));
		EXPECT_EQ(shown(), "Intro");
		EXPECT_TRUE(showsNotice());

		pick(2u);
		EXPECT_EQ(first->activeCamera(), cameraOf(*outro));
		EXPECT_EQ(shown(), "Outro");

		pick(0u);
		EXPECT_EQ(first->activeCamera(), nullptr);
		EXPECT_FALSE(showsNotice());
	}

	TEST_F(ViewSelector, KeepsTheCameraWhenTheListMoves) {
		const auto* const outro = addCamera("Outro");
		settle();
		pick(1u);

		addCamera("Intro");
		settle();
		EXPECT_EQ(dropdown()->value(), 2u);
		EXPECT_EQ(shown(), "Outro");
		EXPECT_EQ(first->activeCamera(), cameraOf(*outro));
	}

	TEST_F(ViewSelector, ReturnsToTheFreeViewWithoutTheCamera) {
		addCamera("Intro");
		settle();
		pick(1u);
		ASSERT_NE(first->activeCamera(), nullptr);

		level = core::make_root_like_level();
		model.scene.instance.set(nmpt<core::Level> { level.get() });
		settle();
		EXPECT_EQ(first->activeCamera(), nullptr);
		EXPECT_EQ(shown(), "Free view");
		EXPECT_FALSE(showsNotice());
	}

	TEST_F(ViewSelector, TheButtonReturnsToTheFreeView) {
		addCamera("Intro");
		settle();
		pick(1u);

		const auto buttons = allOf<uikit::Button>(selector);
		ASSERT_EQ(buttons.size(), 1u);
		const auto& box = buttons.front()->getLayoutState();
		const auto center = box.layoutOffset + box.layoutSize * 0.5F;
		clickAt(*host, math::ivec2 { static_cast<s32>(center.x), static_cast<s32>(center.y) });
		settle();
		EXPECT_EQ(first->activeCamera(), nullptr);
		EXPECT_EQ(shown(), "Free view");
		EXPECT_FALSE(showsNotice());
	}

	TEST_F(ViewSelector, PickingAGoneCameraShowsTheFreeView) {
		addCamera("Intro");
		settle();

		// Busy, so that the list still offers the camera of the old level
		busy = true;
		level = core::make_root_like_level();
		model.scene.instance.set(nmpt<core::Level> { level.get() });
		pick(1u);
		EXPECT_EQ(first->activeCamera(), nullptr);
		EXPECT_EQ(shown(), "Free view");
	}

	TEST_F(ViewSelector, KeepsTheListWhileTheLevelIsBusy) {
		const auto* const intro = addCamera("Intro");
		settle();

		busy = true;
		addCamera("Another");
		settle();
		pick(1u);
		EXPECT_EQ(shown(), "Intro");
		EXPECT_EQ(first->activeCamera(), cameraOf(*intro));
	}

	TEST_F(ViewSelector, TwoViewportsShowTwoCameras) {
		const auto* const intro = addCamera("Intro");
		const auto* const outro = addCamera("Outro");
		settle();
		pick(1u);

		selector = makeSelector(second);
		host->show(selector);
		settle();
		pick(2u);
		EXPECT_EQ(first->activeCamera(), cameraOf(*intro));
		EXPECT_EQ(second->activeCamera(), cameraOf(*outro));
	}
}
