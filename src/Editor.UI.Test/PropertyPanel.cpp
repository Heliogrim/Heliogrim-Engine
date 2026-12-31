#include "pch.h"

/**/

#include <Editor.UI/Widget/Collapse.hpp>
#include <Editor.UI/Widget/FoldHeader.hpp>
#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Components;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace eui = ::hg::editor::ui;
using Names = ::hg::editor::ui::EditorUiComponentNames;

namespace hg::test {
	namespace {
		using Titles = std::vector<std::string>;

		/* In serial order. */
		[[nodiscard]] std::vector<ptr<HierarchyComponent>> componentsOf(ref<const VolatileActor<>> actor_);

		void place(ptr<HierarchyComponent> component_, const f32 x_);

		[[nodiscard]] f32 placeOf(ptr<const HierarchyComponent> component_);

		/* The position x input of a transform section. */
		[[nodiscard]] sptr<uikit::InputFloat> positionX(ref<const sptr<Widget>> section_);

		[[nodiscard]] std::string titleOf(ref<const sptr<Widget>> section_);

		[[nodiscard]] math::ivec2 centerOf(ref<const sptr<Widget>> widget_);

		/* The first text with the class at or below root_, null without one. */
		[[nodiscard]] sptr<uikit::Text> textOf(ref<const sptr<Widget>> root_, const StringView class_);

		[[nodiscard]] sptr<Widget> emptyView(ref<const eui::service::PropertyContext> context_);

		[[nodiscard]] bool isLocalLight(eui::service::Property::selector_fn_arg data_);

		/* The first widget below root_ whose tag starts with tag_. */
		[[nodiscard]] sptr<Widget> findByTag(ref<const sptr<Widget>> root_, const std::string_view tag_);

		/* Two actors, told apart by the local position x. */
		struct PlacedActors {
			PlacedActors() {
				place(componentsOf(first)[0], 1.F);
				place(componentsOf(second)[0], 2.F);
			}

			VolatileActor<> first = spawnActor<HierarchyComponent>();
			VolatileActor<> second = spawnActor<HierarchyComponent>();

			[[nodiscard]] f32 firstX() const {
				return placeOf(componentsOf(first)[0]);
			}

			[[nodiscard]] f32 secondX() const {
				return placeOf(componentsOf(second)[0]);
			}
		};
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
		sptr<eui::service::PropertyService> properties;

	protected:
		void SetUp() override {
			TestWindowManager::install();

			properties = make_sptr<eui::service::PropertyService>();
			eui::service::initPropertyService(*properties);
			controller = eui::makeProperty({ .editorUiModel = model, .service = properties });

			host.emplace();
			host->show(controller->getView().main);
		}

		void TearDown() override {
			host.reset();
			controller.reset();
			WindowManager::destroy();
		}

		void select(ref<const VolatileActor<>> actor_) {
			model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actor_.get() }));
			// The first tick runs the watch, the second the section list, the third the fields it marked.
			host->tick();
			host->tick();
			host->tick();
			// Vector axes show what the bindings wrote
			host->reflow();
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

		/* Null while the head is hidden. */
		[[nodiscard]] sptr<uikit::Text> headText(const StringView class_) const {
			return textOf(controller->getView().main, class_);
		}

		/* Name and type as the head shows them, empty while hidden. */
		[[nodiscard]] std::pair<std::string, std::string> head() const {
			const auto name = headText(Names::propertyHeadName);
			const auto type = headText(Names::propertyHeadType);
			if (name == nullptr || type == nullptr) {
				return {};
			}

			return { std::string { name->getText() }, std::string { type->getText() } };
		}
	};

	class PropertyHead :
		public PropertyPanel {};

	using Head = std::pair<std::string, std::string>;

	class CameraFields :
		public PropertyPanel {
	protected:
		[[nodiscard]] sptr<Widget> cameraSection() const {
			for (const auto& section : sections()) {
				if (inputOf(section, "Projection") != nullptr) {
					return section;
				}
			}
			return nullptr;
		}
	};

	TEST_F(CameraFields, AdvancedIsClosedAtFirst) {
		const auto actor = spawnActor<HierarchyComponent, CameraComponent>();
		select(actor);
		const auto section = cameraSection();
		ASSERT_NE(section, nullptr);

		/* The content holds the rows and below them the fold */
		const auto advanced = Cast<eui::Collapse>(childOf(childOf(section, 1), 1));
		ASSERT_NE(advanced, nullptr);
		EXPECT_TRUE(advanced->isCollapsed());
		EXPECT_EQ(titleOf(advanced), "Advanced · 3 more");
		EXPECT_NE(inputOf(advanced, "Offset"), nullptr);
	}

	TEST_F(PropertyPanel, SameComponentsKeepTheirWidgets) {
		const auto first = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto second = spawnActor<HierarchyComponent, PointLightComponent>();
		place(componentsOf(first)[0], 1.F);
		place(componentsOf(second)[0], 2.F);

		select(first);
		const auto before = sections();
		ASSERT_EQ(
			titles(),
			(Titles {
				"Global Transform", "Local Transform · Hierarchy", "Local Transform · Point Light", "Point Light"
			})
		);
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

		EXPECT_EQ(
			titles(),
			(Titles { "Global Transform", "Local Transform · Hierarchy", "Local Transform · Hierarchy 2" })
		);
		EXPECT_EQ(sections(), (std::vector<sptr<Widget>> { before[0], before[1], before[2] }));
	}

	TEST_F(PropertyPanel, CollapsedSectionStaysCollapsed) {
		const auto first = spawnActor<HierarchyComponent>();
		const auto second = spawnActor<HierarchyComponent>();

		select(first);
		const auto before = sections();
		ASSERT_EQ(before.size(), 2u);
		Cast<eui::Collapse>(before[1])->collapse();

		select(second);

		ASSERT_EQ(sections(), before);
		EXPECT_FALSE(childOf(before[1], 1)->state().isVisible());
		EXPECT_TRUE(childOf(before[0], 1)->state().isVisible());
	}

	class FoldMemory :
		public CameraFields {
	protected:
		void SetUp() override {
			CameraFields::SetUp();
			/* Tall enough that every header can be clicked. */
			host->resize(math::vec2 { 320.F, 2000.F });
			host->show(controller->getView().main);
		}

		/* A click of the user on the header of the fold. */
		void click(ref<const sptr<Widget>> fold_) {
			host->reflow();
			clickAt(*host, middleOf(childOf(fold_, 0)));
		}

		[[nodiscard]] std::vector<bool> closed() const {
			auto result = std::vector<bool> {};
			for (const auto& section : sections()) {
				result.emplace_back(isClosed(section));
			}
			return result;
		}

		[[nodiscard]] static bool isClosed(ref<const sptr<Widget>> fold_) {
			return Cast<eui::Collapse>(fold_)->isCollapsed();
		}

		[[nodiscard]] static sptr<Widget> advancedOf(ref<const sptr<Widget>> section_) {
			return childOf(childOf(section_, 1), 1);
		}

		void clearSelection() {
			model.scene.selected.set({});
			host->tick();
			host->tick();
		}
	};

	TEST_F(FoldMemory, ClosedSectionStaysClosedForTheSameType) {
		const auto first = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto bare = spawnActor<HierarchyComponent>();
		const auto second = spawnActor<HierarchyComponent, PointLightComponent>();
		select(first);
		ASSERT_EQ(sections().size(), 4u);
		click(sections()[3]);
		ASSERT_EQ(closed(), (std::vector { false, false, false, true }));

		select(bare);
		EXPECT_EQ(closed(), (std::vector { false, false }));
		select(second);

		EXPECT_EQ(closed(), (std::vector { false, false, false, true }));

		click(sections()[3]);
		select(bare);
		select(first);

		EXPECT_EQ(closed(), (std::vector { false, false, false, false }));
	}

	TEST_F(FoldMemory, OtherTypesKeepTheirOwnState) {
		const auto point = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto bare = spawnActor<HierarchyComponent>();
		const auto spot = spawnActor<HierarchyComponent, SpotLightComponent>();
		select(point);
		click(sections()[2]);
		ASSERT_TRUE(isClosed(sections()[2]));

		/* Through an actor without the third section, so that it is made anew. */
		select(bare);
		select(spot);

		EXPECT_EQ(closed(), (std::vector { false, false, false, false }));
	}

	TEST_F(FoldMemory, AdvancedIsRemembered) {
		const auto first = spawnActor<HierarchyComponent, CameraComponent>();
		const auto second = spawnActor<HierarchyComponent, CameraComponent>();
		select(first);
		click(advancedOf(cameraSection()));
		ASSERT_FALSE(isClosed(advancedOf(cameraSection())));

		clearSelection();
		select(second);

		EXPECT_FALSE(isClosed(advancedOf(cameraSection())));
		EXPECT_FALSE(isClosed(cameraSection()));

		click(advancedOf(cameraSection()));
		clearSelection();
		select(first);

		EXPECT_TRUE(isClosed(advancedOf(cameraSection())));
	}

	TEST_F(FoldMemory, ClearingTheSelectionKeepsIt) {
		const auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		click(sections()[0]);
		ASSERT_EQ(closed(), (std::vector { true, false }));

		clearSelection();
		ASSERT_TRUE(sections().empty());
		select(actor);

		EXPECT_EQ(closed(), (std::vector { true, false }));
	}

	TEST_F(FoldMemory, ARemovedOtherTypeDoesNotShiftIt) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent, SpotLightComponent>();
		select(actor);
		click(sections()[4]);
		ASSERT_EQ(closed(), (std::vector { false, false, false, false, true, false }));

		actor->destroyComponent(*componentsOf(actor)[1]);
		host->tick(std::chrono::milliseconds { 250 });
		host->tick();

		ASSERT_EQ(
			titles(),
			(Titles { "Global Transform", "Local Transform · Hierarchy", "Local Transform · Spot Light", "Spot Light" })
		);
		EXPECT_EQ(closed(), (std::vector { false, false, true, false }));
	}

	TEST_F(FoldMemory, AKeptSectionTakesTheStateOfItsNewType) {
		properties->registerProperty({
			.debugName = "glow",
			.section = "Glow",
			.selector = eui::service::Property::selector_fn { &isLocalLight },
			.view = &emptyView,
			.advanced = eui::service::AdvancedProperty { .count = 1u, .hint = "hint", .view = &emptyView }
		});
		const auto point = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto spot = spawnActor<HierarchyComponent, SpotLightComponent>();
		const auto glow = [&] {
			const auto shown = sections();
			return *std::ranges::find_if(shown, [](const auto& s_) { return titleOf(s_) == "Glow"; });
		};

		select(point);
		const auto kept = sections()[2];
		const auto keptGlow = glow();
		click(kept);
		click(advancedOf(keptGlow));
		ASSERT_TRUE(isClosed(kept));
		ASSERT_FALSE(isClosed(advancedOf(keptGlow)));

		select(spot);

		ASSERT_EQ(sections()[2], kept);
		ASSERT_EQ(glow(), keptGlow);
		EXPECT_FALSE(isClosed(kept));
		EXPECT_TRUE(isClosed(advancedOf(keptGlow)));

		select(point);

		ASSERT_EQ(sections()[2], kept);
		EXPECT_TRUE(isClosed(kept));
		EXPECT_FALSE(isClosed(advancedOf(keptGlow)));
	}

	TEST_F(FoldMemory, APendingEditIsNotWrittenWhenAKeptSectionCloses) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent, SpotLightComponent>();
		auto components = componentsOf(actor);
		for (auto i = 0u; i < components.size(); ++i) {
			place(components[i], static_cast<f32>(i + 1u));
		}
		select(actor);
		click(sections()[4]);
		ASSERT_TRUE(isClosed(sections()[4]));
		const auto kept = sections()[2];
		ASSERT_FALSE(isClosed(kept));
		const auto input = positionX(kept);
		input->setEditText("7");
		ASSERT_TRUE(input->isDirty());

		actor->destroyComponent(*components[1]);
		host->tick(std::chrono::milliseconds { 250 });
		host->tick();
		host->tick();
		input->updateValueAndValidity(true, true);

		ASSERT_EQ(sections()[2], kept);
		EXPECT_TRUE(isClosed(kept));
		components = componentsOf(actor);
		ASSERT_EQ(components.size(), 2u);
		EXPECT_EQ(placeOf(components[0]), 1.F);
		EXPECT_EQ(placeOf(components[1]), 3.F);
	}

	TEST_F(FoldMemory, AClickBeforeTheNewStateShowsIsStoredForTheShownType) {
		const auto point = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto spots = spawnActor<HierarchyComponent, SpotLightComponent, SpotLightComponent>();
		select(point);
		const auto kept = sections()[2];

		model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { spots.get() }));
		for (auto i = 0u; i < 3u && sections().size() != 6u; ++i) {
			host->tick();
		}
		/* The list is the new one, the kept section still shows the old type. */
		ASSERT_EQ(sections().size(), 6u);
		ASSERT_EQ(sections()[2], kept);
		ASSERT_EQ(titleOf(kept), "Local Transform · Point Light");

		click(kept);
		ASSERT_TRUE(isClosed(kept));
		host->tick();
		host->tick();

		ASSERT_EQ(titleOf(kept), "Local Transform · Spot Light");
		EXPECT_FALSE(isClosed(kept));
		select(point);
		EXPECT_TRUE(isClosed(sections()[2]));
	}

	TEST_F(FoldMemory, ARemovedTypeBetweenTwoEqualOnesDoesNotShiftTheSecond) {
		const auto actor =
			spawnActor<HierarchyComponent, PointLightComponent, SpotLightComponent, PointLightComponent>();
		select(actor);
		click(sections()[6]);
		ASSERT_EQ(closed(), (std::vector { false, false, false, false, false, false, true, false }));

		actor->destroyComponent(*componentsOf(actor)[2]);
		host->tick(std::chrono::milliseconds { 250 });
		host->tick();
		host->tick();

		ASSERT_EQ(sections().size(), 6u);
		EXPECT_EQ(closed(), (std::vector { false, false, false, false, true, false }));
	}

	TEST_F(PropertyPanel, ClearedSelectionEmptiesThePanel) {
		const auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		ASSERT_EQ(sections().size(), 2u);

		model.scene.selected.set({});
		host->tick();
		host->tick();

		EXPECT_TRUE(sections().empty());
	}

	TEST_F(PropertyPanel, ComponentSelectionShowsThatComponentOnly) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();

		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { componentsOf(actor)[1] }));
		host->tick();
		host->tick();

		EXPECT_EQ(titles(), (Titles { "Local Transform", "Point Light" }));
	}

	TEST_F(PropertyPanel, TwoComponentsOfOneType) {
		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent>();
		const auto components = componentsOf(actor);
		place(components[0], 1.F);
		place(components[1], 2.F);

		select(actor);
		ASSERT_EQ(
			titles(),
			(Titles { "Global Transform", "Local Transform · Hierarchy", "Local Transform · Hierarchy 2" })
		);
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
		/* The title of a kept section follows one tick after the list. */
		host->tick();

		ASSERT_EQ(
			titles(),
			(Titles {
				"Global Transform", "Local Transform · Hierarchy", "Local Transform · Point Light", "Point Light"
			})
		);
		EXPECT_EQ(sections()[0], before[0]);
		EXPECT_EQ(sections()[1], before[1]);
		EXPECT_EQ(host->window->getFocusTarget(), input);

		actor->destroyComponent(light);
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_EQ(sections(), before);
		EXPECT_EQ(host->window->getFocusTarget(), input);
	}

	TEST_F(PropertyPanel, EqualTitlesNameTheirComponent) {
		const auto both = spawnActor<HierarchyComponent, PointLightComponent, SpotLightComponent>();
		const auto spot = spawnActor<HierarchyComponent, SpotLightComponent>();

		select(both);
		ASSERT_EQ(
			titles(),
			(Titles {
				"Global Transform", "Local Transform · Hierarchy", "Local Transform · Point Light", "Point Light",
				"Local Transform · Spot Light", "Spot Light"
			})
		);
		const auto spotLighting = sections()[5];

		select(spot);

		ASSERT_EQ(
			titles(),
			(Titles { "Global Transform", "Local Transform · Hierarchy", "Local Transform · Spot Light", "Spot Light" })
		);
		EXPECT_EQ(sections()[3], spotLighting);
	}

	TEST_F(PropertyPanel, EqualComponentsAreNumbered) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent, PointLightComponent>();

		select(actor);

		EXPECT_EQ(
			titles(),
			(Titles {
				"Global Transform", "Local Transform · Hierarchy", "Local Transform · Point Light", "Point Light",
				"Local Transform · Point Light 2", "Point Light 2"
			})
		);
	}

	/* Two properties of one component type with the same section. */
	TEST_F(PropertyPanel, EqualTitlesOfTwoPropertiesAreNumbered) {
		for (const auto* const name : { "first", "second" }) {
			properties->registerProperty({
				.debugName = name,
				.section = "Shadows",
				.selector = ComponentTypeId { PointLightComponent::typeId },
				.view = &emptyView
			});
		}
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();

		select(actor);

		const auto shown = titles();
		EXPECT_EQ(std::ranges::count(shown, "Shadows · Point Light"), 1);
		EXPECT_EQ(std::ranges::count(shown, "Shadows · Point Light 2"), 1);
	}

	TEST(SubjectName, NamesEveryComponentType) {
		using eui::service::componentTypeName;
		for (const auto& [typeId, name] : std::initializer_list<std::pair<ComponentTypeId, std::string_view>> {
			{ HierarchyComponent::typeId, "Hierarchy" },
			{ CameraComponent::typeId, "Camera" },
			{ StaticGeometryComponent::typeId, "Mesh" },
			{ SkyboxComponent::typeId, "Skybox" },
			{ DirectionalLightComponent::typeId, "Directional Light" },
			{ PointLightComponent::typeId, "Point Light" },
			{ SpotLightComponent::typeId, "Spot Light" },
			{ BoxShapeCollisionComponent::typeId, "Box Collision" },
			{ SphereShapeCollisionComponent::typeId, "Sphere Collision" },
			{ BoxShapeGeometryComponent::typeId, "Box Geometry" },
			{ SphereShapeGeometryComponent::typeId, "Sphere Geometry" },
			{ SkeletalGeometryComponent::typeId, "Skeletal Mesh" },
			{ SkinnedGeometryComponent::typeId, "Skinned Mesh" },
			{ UIComponent::typeId, "UI" },
			{ ComponentTypeId {}, "Component" }
		}) {
			EXPECT_EQ(std::string_view { componentTypeName(typeId) }, name);
		}
	}

	TEST(SubjectName, AnActorSectionSharingItsTitleHasNoSuffix) {
		const auto property = eui::service::Property { .section = "Transform" };
		auto section = eui::PropertySection {
			.property = std::addressof(property),
			.componentType = CameraComponent::typeId,
			.sameTitleTotal = 2u
		};

		section.target.serial = engine::acs::invalidSerial;
		EXPECT_TRUE(eui::titleSuffixOf(section).empty());

		section.target.serial = engine::acs::ComponentSerial { 1u };
		EXPECT_EQ(std::string_view { eui::titleSuffixOf(section) }, "Camera");
	}

	TEST_F(PropertyHead, ShowsNameAndType) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();
		actor->setLabel(ActorLabel { .text = "Lamp" });
		const auto component = componentsOf(actor)[1];
		component->setLabel(ComponentLabel { .text = "Bulb" });

		select(actor);
		EXPECT_EQ(head(), (Head { "Lamp", "Actor" }));

		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { component }));
		host->tick();
		host->tick();
		host->tick();

		EXPECT_EQ(head(), (Head { "Bulb", "Point Light" }));
	}

	TEST_F(PropertyHead, FollowsARename) {
		const auto actor = spawnActor<HierarchyComponent>();
		actor->setLabel(ActorLabel { .text = "Before" });
		select(actor);
		const auto shown = sections();
		ASSERT_EQ(head(), (Head { "Before", "Actor" }));

		actor->setLabel(ActorLabel { .text = "After" });
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_EQ(head(), (Head { "After", "Actor" }));
		EXPECT_EQ(sections(), shown);
	}

	TEST_F(PropertyHead, UnnamedSubjects) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();
		actor->setLabel(ActorLabel {});
		const auto component = componentsOf(actor)[1];
		component->setLabel(ComponentLabel {});

		select(actor);
		EXPECT_EQ(head(), (Head { "Unnamed actor", "Actor" }));

		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { component }));
		host->tick();
		host->tick();
		host->tick();

		EXPECT_EQ(head(), (Head { "Point Light", "Component" }));
	}

	TEST_F(PropertyHead, GoesAwayWithTheSelection) {
		auto actor = spawnActor<HierarchyComponent>();
		EXPECT_EQ(headText(Names::propertyHeadName), nullptr);
		select(actor);
		ASSERT_NE(headText(Names::propertyHeadName), nullptr);

		model.scene.selected.set({});
		host->tick();
		host->tick();
		EXPECT_EQ(headText(Names::propertyHeadName), nullptr);

		select(actor);
		ASSERT_NE(headText(Names::propertyHeadName), nullptr);
		actor.reset();
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_EQ(headText(Names::propertyHeadName), nullptr);
	}

	TEST_F(PropertyHead, ComesBackWithTheNewSubject) {
		const auto first = spawnActor<HierarchyComponent>();
		first->setLabel(ActorLabel { .text = "First" });
		const auto second = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto component = componentsOf(second)[1];
		component->setLabel(ComponentLabel { .text = "Second" });
		select(first);
		ASSERT_EQ(head(), (Head { "First", "Actor" }));
		model.scene.selected.set({});
		host->tick();
		host->tick();
		ASSERT_EQ(headText(Names::propertyHeadName), nullptr);

		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { component }));
		for (auto i = 0; i < 4 && headText(Names::propertyHeadName) == nullptr; ++i) {
			host->tick();
		}

		EXPECT_EQ(head(), (Head { "Second", "Point Light" }));
	}

	TEST_F(PropertyHead, LongNameStaysOneLine) {
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(eui::makeEditorTheme({}));
		auto provider = make_sptr<uikit::ThemeProvider>();
		/* The window releases main first, else showing the provider detaches it again. */
		host->show(provider);
		provider->setChild(controller->getView().main);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);

		/* More sections than fit, so that the box scrolls. */
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent, SpotLightComponent, CameraComponent>();
		actor->setLabel(ActorLabel { .text = "Lamp" });
		select(actor);
		host->reflow();
		ASSERT_NE(headText(Names::propertyHeadName), nullptr);
		const auto oneLine = headText(Names::propertyHeadName)->getLayoutState().layoutSize.y;

		actor->setLabel(ActorLabel { .text = String(200uz, 'W') });
		host->tick(std::chrono::milliseconds { 250 });
		host->reflow();

		const auto& t = eui::editorTokens;
		const auto name = headText(Names::propertyHeadName);
		const auto type = headText(Names::propertyHeadType);
		const auto& nameLayout = name->getLayoutState();
		const auto& typeLayout = type->getLayoutState();
		EXPECT_EQ(name->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
		EXPECT_EQ(name->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), attr::TextEllipse::end);
		EXPECT_FLOAT_EQ(name->getStyleAttributes().valueOf<attr::TextStyle::fontSize>(), t.type.base);
		EXPECT_FLOAT_EQ(type->getStyleAttributes().valueOf<attr::TextStyle::fontSize>(), t.type.secondary);
		EXPECT_FLOAT_EQ(nameLayout.layoutSize.y, oneLine);
		EXPECT_FLOAT_EQ(nameLayout.layoutOffset.x, t.size.headPadX);
		EXPECT_FLOAT_EQ(nameLayout.layoutOffset.y, t.size.headPadTop);
		EXPECT_GT(typeLayout.layoutSize.x, 0.F);
		EXPECT_FLOAT_EQ(
			typeLayout.layoutOffset.x,
			nameLayout.layoutOffset.x + nameLayout.layoutSize.x + t.size.headGap
		);
		EXPECT_LE(typeLayout.layoutOffset.x + typeLayout.layoutSize.x, 320.F - t.size.headPadX);

		const auto container = controller->getView().container.lock();
		const auto& head = name->parent()->parent()->getLayoutState();
		const auto& panel = controller->getView().main->getLayoutState();
		const auto& box = container->getLayoutState();
		const auto boxBottom = box.layoutOffset.y + box.layoutSize.y;
		EXPECT_FLOAT_EQ(head.layoutSize.y, t.size.headPadTop + oneLine + t.size.headPadBottom);
		EXPECT_FLOAT_EQ(box.layoutOffset.y, head.layoutOffset.y + head.layoutSize.y);
		EXPECT_FLOAT_EQ(boxBottom, panel.layoutOffset.y + panel.layoutSize.y);

		const auto last = sections().back();
		const auto lastBottom = [&] {
			return last->getLayoutState().layoutOffset.y + last->getLayoutState().layoutSize.y;
		};
		ASSERT_GT(lastBottom(), boxBottom);

		container->invokeOnWheel(WheelEvent { math::ivec2 { 5, 5 }, math::vec2 { 0.F, -1000.F } });
		host->reflow();

		EXPECT_LE(lastBottom(), boxBottom);
		EXPECT_GT(lastBottom(), box.layoutOffset.y);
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
		host->reflow();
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
		model.scene.selected.set({});
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_EQ(container->children()->size(), 2u);
		host->reflow();
		EXPECT_EQ(input->value(), 3.0);
	}

	TEST_F(PropertyPanel, SteadyPanelAllocatesNothing) {
		#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
		#endif

		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();
		actor->setLabel(ActorLabel { .text = String(40uz, 'n') });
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

	TEST_F(PropertyPanel, TypedTextGoesToThePreviousActor) {
		const auto actors = PlacedActors {};
		select(actors.first);
		const auto input = positionX(sections()[1]);
		input->setEditText("7");

		select(actors.second);

		EXPECT_EQ(actors.firstX(), 7.F);
		EXPECT_EQ(actors.secondX(), 2.F);
		EXPECT_EQ(input->value(), 2.0);
		EXPECT_FALSE(input->isDirty());
	}

	/* The collapsed section is settled too. */
	TEST_F(PropertyPanel, TypedTextSurvivesClearing) {
		const auto actors = PlacedActors {};
		select(actors.first);
		positionX(sections()[1])->setEditText("7");
		Cast<eui::Collapse>(sections()[1])->collapse();

		model.scene.selected.set({});
		host->tick();

		EXPECT_EQ(actors.firstX(), 7.F);
	}

	TEST_F(PropertyPanel, RejectedTextIsDropped) {
		const auto actors = PlacedActors {};
		select(actors.first);
		const auto input = positionX(sections()[1]);
		input->setEditText("-");

		select(actors.second);

		EXPECT_EQ(input->value(), 2.0);
		EXPECT_FALSE(input->isDirty());
		EXPECT_FALSE(input->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_EQ(actors.firstX(), 1.F);
		EXPECT_EQ(actors.secondX(), 2.F);
	}

	TEST_F(PropertyPanel, ScrubIsCancelled) {
		const auto actors = PlacedActors {};
		select(actors.first);
		/* Lays out the fields which arrived with the selection. */
		host->show(controller->getView().main);
		const auto input = positionX(sections()[1]);
		ASSERT_GT(input->getLayoutState().layoutSize.x, 0.F);

		const auto& manager = WindowManager::get();
		manager->registerWindow(host->window);
		const auto at = centerOf(input);
		manager->route(host->window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
		manager->route(
			host->window,
			engine::input::event::MouseMoveEvent {
				math::fvec2 { static_cast<f32>(at.x + 40), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 1u, 0u
			}
		);
		ASSERT_NE(actors.firstX(), 1.F);

		select(actors.second);
		manager->route(host->window, engine::input::event::MouseButtonEvent { at, 1u, false, 0u });
		host->tick();
		manager->unregisterWindow(host->window.get());

		EXPECT_EQ(actors.firstX(), 1.F);
		EXPECT_EQ(actors.secondX(), 2.F);
		EXPECT_EQ(input->value(), 2.0);
	}

	TEST_F(PropertyPanel, OpenMenuClosesWithoutAWrite) {
		const auto first = spawnActor<HierarchyComponent, StaticGeometryComponent>();
		const auto second = spawnActor<HierarchyComponent, StaticGeometryComponent>();
		select(first);
		host->show(controller->getView().main);
		host->window->setClientSize(math::vec2 { 320.F, 2000.F });
		ReflowState state;
		ReflowEngine::tick(
			state,
			host->window,
			clone(LayoutContext { math::vec2 { 0.F }, math::vec2 { 320.F, 2000.F }, 1.F })
		);
		const auto input = findByTag(controller->getView().main, "InputSelect");
		ASSERT_NE(input, nullptr);
		ASSERT_GT(input->getLayoutState().layoutSize.y, 0.F);

		/* The asset list needs the asset module. The empty menu here has no items, so only the closing is proven. */
		const auto select_ = std::static_pointer_cast<eui::InputSelect>(input);
		const auto stub = select_->onSelectMenu(
			[](const auto&) {
				return EventResponse::eHandled;
			}
		);
		/* Handles count up and listeners run in that order, so all added before the stub are below it. */
		for (auto earlier = decltype(stub) {}; earlier < stub; ++earlier) {
			::hg::discard = select_->dropOnSelectMenu(earlier);
		}

		const auto& manager = WindowManager::get();
		manager->registerWindow(host->window);
		const auto at = centerOf(input);
		manager->route(host->window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
		manager->route(host->window, engine::input::event::MouseButtonEvent { at, 1u, false, 0u });
		ASSERT_TRUE(manager->hasOpenPopup(host->window.get()));

		select(second);
		EXPECT_FALSE(manager->hasOpenPopup(host->window.get()));
		manager->unregisterWindow(host->window.get());
	}

	TEST_F(PropertyPanel, ReselectingKeepsTheOpenEdit) {
		const auto actors = PlacedActors {};
		select(actors.first);
		const auto input = positionX(sections()[1]);
		input->setEditText("7");

		select(actors.first);

		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(actors.firstX(), 1.F);
		input->updateValueAndValidity(true, true);
		EXPECT_EQ(actors.firstX(), 7.F);
	}

	TEST_F(PropertyPanel, BackAndForthBeforeATick) {
		const auto actors = PlacedActors {};
		select(actors.first);
		const auto before = sections();
		const auto input = positionX(before[1]);
		input->setEditText("7");

		model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actors.second.get() }));
		model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actors.first.get() }));
		host->tick();

		EXPECT_EQ(sections(), before);
		EXPECT_EQ(positionX(sections()[1]), input);
		EXPECT_TRUE(input->isDirty());
		EXPECT_EQ(actors.firstX(), 1.F);
		EXPECT_EQ(actors.secondX(), 2.F);
	}

	TEST_F(PropertyPanel, SelectionChangeSettlesInTheTick) {
		const auto actors = PlacedActors {};
		select(actors.first);
		const auto input = positionX(sections()[1]);
		input->setEditText("7");

		model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actors.second.get() }));
		EXPECT_EQ(actors.firstX(), 1.F);
		host->tick();

		EXPECT_EQ(actors.firstX(), 7.F);
		EXPECT_EQ(actors.secondX(), 2.F);
	}

	/* A commit runs listeners, which may select again. */
	TEST_F(PropertyPanel, SelectionChangedByACommitWins) {
		const auto actors = PlacedActors {};
		const auto third = spawnActor<HierarchyComponent>();
		place(componentsOf(third)[0], 3.F);
		select(actors.first);
		const auto input = positionX(sections()[1]);
		input->setEditText("7");
		/* The writer consumes the event, so a second field, settled after it, stands in for the listener. */
		const auto extra = engine::reflow::uikit::makeInputFloat();
		controller->getView().main->addChild(extra);
		extra->setEditText("5");
		::hg::discard = extra->onInputChange(
			[this, &third](const auto&) {
				model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { third.get() }));
				return EventResponse::eConsumed;
			}
		);

		model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actors.second.get() }));
		host->tick();
		/* A further tick settles only if the subject missed the selection of the commit. */
		extra->setEditText("6");
		host->tick();
		EXPECT_TRUE(extra->isDirty());
		/* The last tick fills the fields. */
		host->tick();

		host->reflow();
		EXPECT_EQ(input->value(), 3.0);
		EXPECT_EQ(actors.firstX(), 7.F);
		EXPECT_EQ(actors.secondX(), 2.F);
	}

	TEST_F(PropertyPanel, ReselectedSubjectInACommitWins) {
		const auto actors = PlacedActors {};
		select(actors.first);
		const auto input = positionX(sections()[1]);
		input->setEditText("7");
		/* The writer consumes the event, so a second field, settled after it, stands in for the listener. */
		const auto extra = engine::reflow::uikit::makeInputFloat();
		controller->getView().main->addChild(extra);
		extra->setEditText("5");
		::hg::discard = extra->onInputChange(
			[this, &actors](const auto&) {
				model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actors.first.get() }));
				return EventResponse::eConsumed;
			}
		);

		model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actors.second.get() }));
		host->tick();
		/* A further tick settles only if the subject missed the selection of the commit. */
		extra->setEditText("6");
		host->tick();
		EXPECT_TRUE(extra->isDirty());
		/* The last tick fills the fields. */
		host->tick();

		EXPECT_EQ(input->value(), 7.0);
		EXPECT_EQ(actors.firstX(), 7.F);
		EXPECT_EQ(actors.secondX(), 2.F);
	}

	TEST_F(PropertyPanel, DeletedActorIsNeverWritten) {
		auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		const auto input = positionX(sections()[1]);
		const auto other = positionX(sections()[0]);
		WindowManager::get()->focus(host->window, input);
		input->setEditText("7");

		actor.reset();
		ASSERT_TRUE(input->isDirty());
		WindowManager::get()->focus(host->window, other);
		/* The blur committed; the writer consumes the event, so no later listener can count it. */
		EXPECT_FALSE(input->isDirty());
		EXPECT_EQ(input->value(), 7.0);
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_TRUE(sections().empty());
	}

	TEST_F(PropertyPanel, RemovedComponentDoesNotRedirectAnEdit) {
		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent, HierarchyComponent, HierarchyComponent>();
		auto components = componentsOf(actor);
		for (auto i = 0u; i < components.size(); ++i) {
			place(components[i], static_cast<f32>(i + 1u));
		}
		select(actor);
		const auto input = positionX(sections()[3]);
		input->setEditText("7");

		/* The root stays, the first of the three below it goes. */
		actor->destroyComponent(*components[1]);
		host->tick(std::chrono::milliseconds { 250 });
		host->tick();
		input->updateValueAndValidity(true, true);

		components = componentsOf(actor);
		ASSERT_EQ(components.size(), 3u);
		EXPECT_EQ(placeOf(components[0]), 1.F);
		EXPECT_EQ(placeOf(components[2]), 4.F);
		EXPECT_EQ(placeOf(components[1]), 3.F);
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
			const auto position = Cast<uikit::InputVec>(inputOf(section_, "Position"));
			EXPECT_NE(position, nullptr) << "no Position row";
			// A detached input lets the caller go on to its own failing check
			return position != nullptr ? position->axis(0u) : uikit::makeInputFloat();
		}

		std::string titleOf(ref<const sptr<Widget>> section_) {
			const auto header = Cast<eui::FoldHeader>(childOf(section_, 0));
			return std::string { header->titleText()->getText() };
		}

		math::ivec2 centerOf(ref<const sptr<Widget>> widget_) {
			const auto& layout = widget_->getLayoutState();
			return math::ivec2 {
				static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x * 0.5F),
				static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y * 0.5F)
			};
		}

		sptr<uikit::Text> textOf(ref<const sptr<Widget>> root_, const StringView class_) {
			if (auto text = Cast<uikit::Text>(root_); text != nullptr && root_->getStaticClassList().contains(class_)) {
				return text;
			}

			for (const auto& child : *root_->children()) {
				if (auto found = textOf(child, class_); found != nullptr) {
					return found;
				}
			}
			return nullptr;
		}

		sptr<Widget> emptyView(ref<const eui::service::PropertyContext>) {
			return make_sptr<uikit::VerticalLayout>();
		}

		bool isLocalLight(eui::service::Property::selector_fn_arg data_) {
			if (not data_.is<nmpt<const HierarchyComponent>>()) {
				return false;
			}

			const auto component = data_.as<nmpt<const HierarchyComponent>>();
			return Cast<PointLightComponent>(component.get()) != nullptr ||
				Cast<SpotLightComponent>(component.get()) != nullptr;
		}

		sptr<Widget> findByTag(ref<const sptr<Widget>> root_, const std::string_view tag_) {
			if (std::string_view { root_->getTag() }.starts_with(tag_)) {
				return root_;
			}

			for (const auto& child : *root_->children()) {
				if (auto found = findByTag(child, tag_); found != nullptr) {
					return found;
				}
			}
			return nullptr;
		}
	}
}
