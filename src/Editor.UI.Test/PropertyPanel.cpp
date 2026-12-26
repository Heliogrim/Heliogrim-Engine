#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"
#include "TestWindowManager.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace eui = ::hg::editor::ui;

namespace hg::test {
	namespace {
		using Titles = std::vector<std::string>;

		/* An actor in a volatile domain; the first component is its root. */
		template <class... Components_>
		[[nodiscard]] VolatileActor<> spawnActor() {
			auto& registry = *ActorModule::get()->getRegistry();
			auto created = CreateActor();
			((::hg::discard = created->addComponent<Components_>()), ...);

			auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
			return VolatileActor<> { std::move(moved) };
		}

		/* In serial order. */
		[[nodiscard]] std::vector<ptr<HierarchyComponent>> componentsOf(ref<const VolatileActor<>> actor_);

		void place(ptr<HierarchyComponent> component_, const f32 x_);

		[[nodiscard]] f32 placeOf(ptr<const HierarchyComponent> component_);

		/* The position x input of a transform section: header and content, the content holds the grid. */
		[[nodiscard]] sptr<uikit::InputFloat> positionX(ref<const sptr<Widget>> section_);

		[[nodiscard]] std::string titleOf(ref<const sptr<Widget>> section_);
	}

	class PropertyPanel : public ::testing::Test {
	protected:
		inline static uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}

	protected:
		eui::EditorUiModel model;
		uptr<eui::PropertyController> controller;
		std::optional<FieldHost> host;

	protected:
		void SetUp() override {
			TestWindowManager::install();

			auto properties = make_sptr<eui::service::PropertyService>();
			eui::service::initPropertyService(*properties);
			controller = eui::makeProperty({ .editorUiModel = model, .service = ::hg::move(properties) });

			host.emplace();
			host->show(controller->getView().main);
		}

		void TearDown() override {
			host.reset();
			controller.reset();
			WindowManager::destroy();
		}

		void select(ref<const VolatileActor<>> actor_) {
			model.scene.selected.next(nmpt<Actor> { actor_.get() });
			// The first tick runs the section list, the second the fields it marked.
			host->tick();
			host->tick();
		}

		[[nodiscard]] std::vector<sptr<Widget>> sections() const {
			const auto container = controller->getView().container.lock();
			auto result = std::vector<sptr<Widget>> {};
			for (const auto& child : *container->children()) {
				result.push_back(child);
			}
			return result;
		}

		[[nodiscard]] std::vector<std::string> titles() const {
			auto result = std::vector<std::string> {};
			for (const auto& section : sections()) {
				result.push_back(titleOf(section));
			}
			return result;
		}
	};

	TEST_F(PropertyPanel, SameComponentsKeepTheirWidgets) {
		const auto first = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto second = spawnActor<HierarchyComponent, PointLightComponent>();
		place(componentsOf(first)[0], 1.F);
		place(componentsOf(second)[0], 2.F);

		select(first);
		const auto before = sections();
		ASSERT_EQ(titles(), (Titles { "Global Transform", "Local Transform", "Local Transform 2", "Lighting" }));
		const auto input = positionX(before[1]);
		ASSERT_EQ(input->value(), 1.0);

		select(second);

		EXPECT_EQ(sections(), before);
		EXPECT_EQ(positionX(sections()[1]), input);
		EXPECT_EQ(input->value(), 2.0);
	}

	TEST_F(PropertyPanel, OnlyUnsharedSectionsChange) {
		const auto lit = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto unlit = spawnActor<HierarchyComponent, HierarchyComponent>();

		select(lit);
		const auto before = sections();
		ASSERT_EQ(before.size(), 4u);

		select(unlit);

		EXPECT_EQ(titles(), (Titles { "Global Transform", "Local Transform", "Local Transform 2" }));
		EXPECT_EQ(sections(), (std::vector<sptr<Widget>> { before[0], before[1], before[2] }));
	}

	TEST_F(PropertyPanel, CollapsedSectionStaysCollapsed) {
		const auto first = spawnActor<HierarchyComponent>();
		const auto second = spawnActor<HierarchyComponent>();

		select(first);
		const auto before = sections();
		ASSERT_EQ(before.size(), 2u);
		std::static_pointer_cast<eui::Collapse>(before[1])->collapse();

		select(second);

		ASSERT_EQ(sections(), before);
		EXPECT_FALSE(childOf(before[1], 1)->state().isVisible());
		EXPECT_TRUE(childOf(before[0], 1)->state().isVisible());
	}

	TEST_F(PropertyPanel, ClearedSelectionEmptiesThePanel) {
		const auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		ASSERT_EQ(sections().size(), 2u);

		model.scene.selected.next(nullptr);
		host->tick();

		EXPECT_TRUE(sections().empty());
	}

	TEST_F(PropertyPanel, ComponentSelectionShowsThatComponentOnly) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();

		model.scene.selected.next(nmpt<HierarchyComponent> { componentsOf(actor)[1] });
		host->tick();

		EXPECT_EQ(titles(), (Titles { "Local Transform", "Lighting" }));
	}

	TEST_F(PropertyPanel, TwoComponentsOfOneType) {
		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent>();
		const auto components = componentsOf(actor);
		place(components[0], 1.F);
		place(components[1], 2.F);

		select(actor);
		ASSERT_EQ(titles(), (Titles { "Global Transform", "Local Transform", "Local Transform 2" }));
		const auto shown = sections();
		EXPECT_EQ(positionX(shown[1])->value(), 1.0);
		EXPECT_EQ(positionX(shown[2])->value(), 2.0);

		type(*positionX(shown[2]), "7");

		EXPECT_EQ(placeOf(components[0]), 1.F);
		EXPECT_EQ(placeOf(components[1]), 7.F);
	}

	TEST_F(PropertyPanel, ComponentsAddedAndRemovedShowUp) {
		const auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		const auto before = sections();
		ASSERT_EQ(before.size(), 2u);

		const auto input = positionX(before[1]);
		WindowManager::get()->focus(host->window, input);
		ASSERT_EQ(host->window->getFocusTarget(), input);

		auto& light = actor->addComponent<PointLightComponent>().value();
		host->tick(std::chrono::milliseconds { 250 });

		ASSERT_EQ(titles(), (Titles { "Global Transform", "Local Transform", "Local Transform 2", "Lighting" }));
		EXPECT_EQ(sections()[0], before[0]);
		EXPECT_EQ(sections()[1], before[1]);
		EXPECT_EQ(host->window->getFocusTarget(), input);

		actor->destroyComponent(light);
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_EQ(sections(), before);
		EXPECT_EQ(host->window->getFocusTarget(), input);
	}

	TEST_F(PropertyPanel, EqualTitlesAreNumbered) {
		const auto both = spawnActor<HierarchyComponent, PointLightComponent, SpotLightComponent>();
		const auto spot = spawnActor<HierarchyComponent, SpotLightComponent>();

		select(both);
		ASSERT_EQ(
			titles(),
			(Titles { "Global Transform", "Local Transform", "Local Transform 2", "Lighting", "Local Transform 3", "Lighting 2" })
		);
		const auto spotLighting = sections()[5];

		select(spot);
		ASSERT_EQ(titles(), (Titles { "Global Transform", "Local Transform", "Local Transform 2", "Lighting" }));
		EXPECT_EQ(sections()[3], spotLighting);
	}

	TEST_F(PropertyPanel, RemovedMiddleComponentKeepsTheOrder) {
		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent, HierarchyComponent, HierarchyComponent>();
		auto components = componentsOf(actor);
		for (auto i = 0u; i < components.size(); ++i) {
			place(components[i], static_cast<f32>(i + 1u));
		}
		select(actor);
		ASSERT_EQ(sections().size(), 5u);

		/* Of four, so that the last one moves into the gap of getComponents(). */
		actor->destroyComponent(*components[1]);
		host->tick(std::chrono::milliseconds { 250 });
		host->tick();
		components = componentsOf(actor);

		const auto shown = sections();
		ASSERT_EQ(shown.size(), 4u);
		EXPECT_EQ(positionX(shown[1])->value(), 1.0);
		EXPECT_EQ(positionX(shown[2])->value(), 3.0);
		EXPECT_EQ(positionX(shown[3])->value(), 4.0);

		type(*positionX(shown[2]), "7");

		EXPECT_EQ(placeOf(components[0]), 1.F);
		EXPECT_EQ(placeOf(components[1]), 7.F);
		EXPECT_EQ(placeOf(components[2]), 4.F);
	}

	TEST_F(PropertyPanel, DeletedSubjectEmptiesThePanel) {
		auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		ASSERT_EQ(sections().size(), 2u);

		actor.reset();
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_TRUE(sections().empty());
	}

	/* The widgets may outlive the controller and its model. */
	TEST_F(PropertyPanel, WidgetsOutliveTheController) {
		const auto actor = spawnActor<HierarchyComponent>();
		place(componentsOf(actor)[0], 1.F);
		select(actor);
		const auto container = controller->getView().container.lock();
		const auto input = positionX(sections()[1]);

		controller.reset();
		place(componentsOf(actor)[0], 3.F);
		model.scene.selected.next(nullptr);
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_EQ(container->children()->size(), 2u);
		EXPECT_EQ(input->value(), 3.0);
	}

	TEST_F(PropertyPanel, SteadyPanelAllocatesNothing) {
		#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
		#endif

		const auto allocations = []() -> u64 {
			#if defined(HG_ALLOC_GATE)
			return ::hg::engine::memory::gate::thisThread().totalAllocs;
			#else
			return 0u;
			#endif
		};

		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();
		select(actor);
		ASSERT_EQ(sections().size(), 4u);
		for (auto i = 0; i < 4; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}

		const auto before = allocations();
		for (auto i = 0; i < 20; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}

		EXPECT_EQ(allocations() - before, 0u);
	}

	/**/

	namespace {
		std::vector<ptr<HierarchyComponent>> componentsOf(ref<const VolatileActor<>> actor_) {
			auto components = std::vector<ptr<HierarchyComponent>> {};
			::hg::CopyTo(actor_->getComponents(), std::back_inserter(components));
			std::ranges::sort(components, {}, [](const auto* const component_) { return component_->serial(); });
			return components;
		}

		void place(ptr<HierarchyComponent> component_, const f32 x_) {
			auto next = component_->getLocalTransform();
			next.location().setX(x_);
			component_->setLocalTransform(next);
		}

		f32 placeOf(ptr<const HierarchyComponent> component_) {
			return component_->getLocalTransform().location().into().x;
		}

		sptr<uikit::InputFloat> positionX(ref<const sptr<Widget>> section_) {
			return std::static_pointer_cast<uikit::InputFloat>(childOf(childOf(childOf(section_, 1), 0), 1));
		}

		std::string titleOf(ref<const sptr<Widget>> section_) {
			return std::string { std::static_pointer_cast<uikit::Text>(childOf(childOf(section_, 0), 1))->getText() };
		}
	}
}
