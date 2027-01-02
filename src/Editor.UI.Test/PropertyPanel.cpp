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
#include "WidgetLookup.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Input;
import Engine.Level;
import Engine.Physics.Components;
import Engine.Reflow;
import Engine.Reflow.Components;
import Engine.Reflow.Uikit;
import Engine.Scene;
import Heliogrim.Actors;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using Titles = std::vector<std::string>;

		/* In serial order. */
		[[nodiscard]] std::vector<ptr<HierarchyComponent>> componentsOf(ref<const VolatileActor<>> actor_);

		[[nodiscard]] f32 placeOf(ptr<const HierarchyComponent> component_);

		/* Visible focusable widgets at or below root_, in child order. */

		[[nodiscard]] std::vector<sptr<Widget>> widgetsOf(ref<const sptr<Widget>> root_);

		[[nodiscard]] std::vector<sptr<Widget>> focusablesOf(ref<const sptr<Widget>> root_);

		/* Visible field rows and fold headers at or below root_. */

		[[nodiscard]] std::vector<sptr<Widget>> rowsOf(ref<const sptr<Widget>> root_);

		[[nodiscard]] std::vector<math::vec4> rectsOf(ref<const std::vector<sptr<Widget>>> widgets_);

		/* The widget which draws the focus ring of target_, a fold header draws it around its surface. */

		[[nodiscard]] sptr<Widget> ringedOf(ref<const sptr<Widget>> target_);

		/* The position x input of a transform section. */
		[[nodiscard]] sptr<uikit::InputFloat> positionX(ref<const sptr<Widget>> section_);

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

	class PropertySubject :
		public PropertyPanel {};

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

	TEST_F(FoldMemory, AllSetAtOnceAreRememberedForTheSameType) {
		const auto first = spawnActor<HierarchyComponent, CameraComponent>();
		const auto second = spawnActor<HierarchyComponent, CameraComponent>();
		select(first);
		const auto& registry = controller->getView().sections;

		registry->setAllCollapsed(true);
		EXPECT_EQ(closed(), std::vector<bool>(sections().size(), true));
		EXPECT_TRUE(isClosed(advancedOf(cameraSection())));

		clearSelection();
		select(second);
		EXPECT_EQ(closed(), std::vector<bool>(sections().size(), true));
		EXPECT_TRUE(isClosed(advancedOf(cameraSection())));

		registry->setAllCollapsed(false);
		EXPECT_EQ(closed(), std::vector<bool>(sections().size(), false));
		EXPECT_FALSE(isClosed(advancedOf(cameraSection())));

		clearSelection();
		select(first);
		EXPECT_EQ(closed(), std::vector<bool>(sections().size(), false));
		EXPECT_FALSE(isClosed(advancedOf(cameraSection())));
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

	TEST_F(PropertyPanel, EveryRowCentresItsControl) {
		showThemed();
		const auto actor = spawnActor<HierarchyComponent, CameraComponent, PointLightComponent, SpotLightComponent,
			DirectionalLightComponent, StaticGeometryComponent, SkeletalGeometryComponent, BoxShapeGeometryComponent,
			SphereShapeGeometryComponent, BoxShapeCollisionComponent, SphereShapeCollisionComponent, SkyboxComponent>();
		select(actor);
		for (const auto& header : allOf<eui::FoldHeader>(controller->getView().main)) {
			Cast<eui::Collapse>(header->parent())->setCollapsed(false);
		}
		host->tick();
		host->reflow();

		const auto rows = allOf<uikit::FieldRow>(controller->getView().main);

		auto measured = 0uz;
		EXPECT_EQ(offCentreRows(rows, measured), std::vector<std::string> {});
		EXPECT_GT(measured, 20uz);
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

		EXPECT_EQ(head(), (Head { "Lamp", "Actor" }));
	}

	class PropertyResets :
		public CameraFields {
	protected:
		/* A field over a value of the test, outside the panel. */
		VolatileActor<> owner = spawnActor<HierarchyComponent, CameraComponent>();
		Signal<acs::ComponentKey> key {
			eui::service::keyOf(static_cast<ptr<CameraComponent>>(componentsOf(owner)[1]))
		};
		const sptr<eui::service::PropertyTarget> target = make_sptr<eui::service::PropertyTarget>(key.source());
		sptr<uikit::InputFloat> input = uikit::makeInputFloat();
		Opt<f64> value = 1.;
		u32 writes = 0u;

		void bindValue() {
			eui::service::bindField<CameraComponent>(
				*input,
				target,
				[this](ref<const CameraComponent>) { return value; },
				[this](ref<CameraComponent>, const f64 next_) {
					value = next_;
					++writes;
				}
			);
		}

		[[nodiscard]] u32 resetAll() const {
			auto shown = engine::acs::ComponentKey {};
			EXPECT_TRUE(controller->getModel().shown().read(shown));
			return controller->getView().sections->resetAll(shown);
		}
	};

	/* The Advanced fold is closed, its fields never ran. */
	TEST_F(PropertyResets, ReachesAFieldThatNeverRan) {
		const auto actor = spawnActor<HierarchyComponent, CameraComponent>();
		const auto camera = static_cast<ptr<CameraComponent>>(componentsOf(actor)[1]);
		const auto locked = camera->isAspectLocked();
		select(actor);
		camera->lockAspectRatio(not locked);

		EXPECT_EQ(resetAll(), 1u);
		EXPECT_EQ(camera->isAspectLocked(), locked);
	}

	TEST_F(PropertyResets, VectorIsOneWrite) {
		const auto actor = spawnActor<HierarchyComponent>();
		const auto component = componentsOf(actor)[0];
		auto next = component->getLocalTransform();
		next.scale().setX(2.F);
		next.scale().setY(3.F);
		component->setLocalTransform(next);
		select(actor);

		EXPECT_EQ(resetAll(), 1u);
		EXPECT_EQ(component->getLocalTransform().scale().x, 1.F);
		EXPECT_EQ(component->getLocalTransform().scale().y, 1.F);
		EXPECT_EQ(component->getLocalTransform().scale().z, 1.F);
	}

	/* Every edit asks for the key, so as many reads for one axis as for three is one edit. */
	TEST_F(PropertyResets, VectorIsOneEdit) {
		struct CountedKey final :
			public engine::reflow::SourceNode<acs::ComponentKey> {
			acs::ComponentKey key;
			u32 reads = 0u;

			bool read(ref<acs::ComponentKey> into_) override {
				++reads;
				into_ = key;
				return true;
			}

			Opt<engine::reflow::PollRate> rate(const engine::reflow::PollRate) const noexcept override {
				return None;
			}

			void subscribe(ref<const sptr<engine::reflow::BindingBase>>) override {}
		};

		const auto node = make_sptr<CountedKey>();
		node->key = eui::service::keyOf(static_cast<ptr<CameraComponent>>(componentsOf(owner)[1]));
		const auto counted = make_sptr<eui::service::PropertyTarget>(
			engine::reflow::Source<acs::ComponentKey> { node }
		);
		auto current = math::dvec3 { 1. };
		const auto vector = uikit::makeInputVec(3u, "m", nullptr);
		eui::service::bindVector<CameraComponent>(
			*vector,
			counted,
			[&current](ref<const CameraComponent>) { return current; },
			[this](ref<CameraComponent>, u32, f64) { ++writes; }
		);

		const auto readsOfAReset = [&] {
			node->reads = 0u;
			EXPECT_EQ(counted->resetAll(), 1u);
			return node->reads;
		};
		current = math::dvec3 { 2., 1., 1. };
		const auto one = readsOfAReset();
		EXPECT_EQ(writes, 1u);

		current = math::dvec3 { 2., 3., 4. };
		EXPECT_EQ(readsOfAReset(), one);
		EXPECT_EQ(writes, 4u);
	}

	TEST_F(PropertyResets, SkipsReadOnlyAndNoDefault) {
		const auto actor = spawnActor<HierarchyComponent, CameraComponent, PointLightComponent>();
		const auto camera = static_cast<ptr<CameraComponent>>(componentsOf(actor)[1]);
		const auto light = static_cast<ptr<PointLightComponent>>(componentsOf(actor)[2]);
		camera->setAspectRatio(2.5F);
		light->setDistanceLimit(7.F);
		select(actor);

		EXPECT_EQ(resetAll(), 0u);
		EXPECT_EQ(camera->getAspectRatio(), 2.5F);
		EXPECT_EQ(light->getDistanceLimit(), 7.F);
	}

	TEST_F(PropertyResets, DefaultsWriteNothing) {
		const auto actor = spawnActor<HierarchyComponent, CameraComponent, PointLightComponent>();
		select(actor);
		EXPECT_EQ(resetAll(), 0u);

		value = std::numeric_limits<f64>::quiet_NaN();
		bindValue();
		const auto vector = uikit::makeInputVec(3u, "m", nullptr);
		eui::service::bindVector<CameraComponent>(
			*vector,
			target,
			[](ref<const CameraComponent>) { return math::dvec3 { std::numeric_limits<f64>::quiet_NaN() }; },
			[this](ref<CameraComponent>, u32, f64) { ++writes; }
		);

		EXPECT_EQ(target->resetAll(), 0u);
		EXPECT_EQ(writes, 0u);
	}

	TEST_F(PropertyResets, DestroyedRowIsSkipped) {
		bindValue();
		value = 3.;
		const auto weak = wptr<uikit::InputFloat> { input };
		input.reset();
		ASSERT_TRUE(weak.expired());

		EXPECT_EQ(target->resetAll(), 0u);
		EXPECT_EQ(writes, 0u);
	}

	TEST_F(PropertyResets, OldMissingValueDoesNotSkip) {
		bindValue();
		value = None;
		host->show(input);
		host->tick();
		ASSERT_FALSE(input->isEditable());

		value = 3.;

		EXPECT_EQ(target->resetAll(), 1u);
		ASSERT_TRUE(value != None);
		EXPECT_EQ(*value, 1.);
	}

	TEST_F(PropertyResets, SkipsAFieldMadeReadOnlyAfterTheBinding) {
		bindValue();
		value = 3.;
		input->setReadOnly(true);

		EXPECT_EQ(target->resetAll(), 0u);
		EXPECT_EQ(writes, 0u);
	}

	TEST_F(PropertyResets, TakesTheDefaultOfTheTimeOfTheReset) {
		bindValue();
		input->setDefaultValue(5.);

		EXPECT_EQ(target->resetAll(), 1u);
		ASSERT_TRUE(value != None);
		EXPECT_EQ(*value, 5.);
	}

	TEST_F(PropertyResets, KnowsWhetherATransformIsShown) {
		const auto& registry = controller->getView().sections;
		EXPECT_FALSE(registry->hasTransform());

		select(spawnActor<HierarchyComponent>());
		EXPECT_TRUE(registry->hasTransform());
	}

	/* Every actor of the registered properties shows a transform, so this panel has one of its own. */
	TEST_F(PropertyResets, ASectionWhichIsNoTransformDoesNotCount) {
		properties = make_sptr<eui::service::PropertyService>();
		properties->registerProperty({
			.debugName = "camera",
			.section = "Camera",
			.selector = CameraComponent::typeId,
			.view = &emptyView
		});
		host.reset();
		controller = eui::makeProperty({ .editorUiModel = model, .service = properties });
		host.emplace();
		host->show(controller->getView().main);

		select(spawnActor<HierarchyComponent, CameraComponent>());
		ASSERT_EQ(sections().size(), 1u);
		EXPECT_FALSE(controller->getView().sections->hasTransform());
	}

	class PropertyLock :
		public PropertyPanel {
	protected:
		void lock() {
			controller->getModel().setLocked(true, model.scene.selected, controller->getView().main);
			host->tick();
		}

		void unlock() {
			controller->getModel().setLocked(false, model.scene.selected, controller->getView().main);
			host->tick();
		}

		[[nodiscard]] bool locked() const {
			auto value = false;
			return controller->getModel().locked().read(value) && value;
		}

		/* Empty while there is no bar. */
		[[nodiscard]] std::string bar() const {
			const auto text = headText(Names::lockBarText);
			return text == nullptr ? std::string {} : std::string { text->getText() };
		}
	};

	TEST_F(PropertyLock, SelectionChangesNothing) {
		const auto actors = PlacedActors {};
		actors.first->setLabel(ActorLabel { .text = "First" });
		select(actors.first);
		lock();
		const auto before = sections();

		select(actors.second);

		EXPECT_EQ(head().first, "First");
		EXPECT_EQ(sections(), before);
		EXPECT_EQ(positionX(sections()[1])->value(), 1.0);
		EXPECT_EQ(bar(), "Locked to First \u00B7 selection in the scene no longer changes this panel");
	}

	TEST_F(PropertyLock, UnlockAppliesTheSelection) {
		const auto actors = PlacedActors {};
		actors.first->setLabel(ActorLabel { .text = "First" });
		actors.second->setLabel(ActorLabel { .text = "Second" });
		select(actors.first);
		lock();
		select(actors.second);
		EXPECT_TRUE(locked());
		EXPECT_EQ(head().first, "First");

		unlock();

		EXPECT_EQ(head().first, "Second");
		EXPECT_EQ(bar(), "");
	}

	TEST_F(PropertyLock, BarFollowsARename) {
		const auto actor = spawnActor<HierarchyComponent>();
		actor->setLabel(ActorLabel { .text = "Old" });
		select(actor);
		lock();

		actor->setLabel(ActorLabel { .text = "New" });
		host->tick(std::chrono::milliseconds { 300 });
		host->tick();

		EXPECT_EQ(bar(), "Locked to New \u00B7 selection in the scene no longer changes this panel");
	}

	/* Test programs have no font, so the height of the wrapped lines cannot be measured. */
	TEST_F(PropertyLock, BarTextWrapsInsideThePanel) {
		showThemed();
		const auto actor = spawnActor<HierarchyComponent>();
		actor->setLabel(ActorLabel { .text = String(200uz, 'W') });
		select(actor);
		lock();
		host->reflow();

		const auto text = headText(Names::lockBarText);
		ASSERT_NE(text, nullptr);
		EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eWrap);
		EXPECT_LE(text->getLayoutState().layoutSize.x, 320.F);

		/* A fixed height is a maximum too; none of the bar's widgets may cut a second line. */
		const auto expectUncut = [](const auto& widget_) {
			ASSERT_NE(widget_, nullptr);
			const auto& box = widget_->getLayoutAttributes();
			/* Some attribute sets hand out the unit itself, others the attribute that wraps it. */
			decltype(auto) read = box.template get<attr::BoxLayout::maxHeight>();
			auto unit = ReflowUnitType {};
			if constexpr (requires { read.type; }) {
				unit = read.type;

			} else {
				unit = read.value().type;
			}
			EXPECT_NE(unit, ReflowUnitType::eAbsolute);
			EXPECT_NE(unit, ReflowUnitType::eRelative);
		};
		const auto row = Cast<uikit::HorizontalLayout>(text->parent());
		ASSERT_NE(row, nullptr);
		const auto surface = Cast<uikit::Stack>(row->parent());
		ASSERT_NE(surface, nullptr);
		expectUncut(text);
		expectUncut(row);
		expectUncut(surface);
		expectUncut(Cast<uikit::Stack>(surface->parent()));
	}

	TEST_F(PropertyLock, BarTextHasRoomForDescenders) {
		showThemed();
		const auto actor = spawnActor<HierarchyComponent>();
		actor->setLabel(ActorLabel { .text = "Lamp" });
		select(actor);
		lock();
		host->reflow();

		const auto text = headText(Names::lockBarText);
		ASSERT_NE(text, nullptr);
		const auto surface = Cast<uikit::Stack>(text->parent()->parent());
		const auto& box = text->getLayoutState();
		const auto& bar = surface->getLayoutState();

		/* Without a font the lines are 0 high, so the box is what lies around them. */
		constexpr auto room = 5.F;
		const auto padding = text->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		EXPECT_GE(padding.y, room);
		EXPECT_GE(padding.w, room);
		EXPECT_GE(box.layoutSize.y, 2.F * room);
		EXPECT_GE(box.layoutOffset.y, bar.layoutOffset.y);
		EXPECT_LE(box.layoutOffset.y + box.layoutSize.y, bar.layoutOffset.y + bar.layoutSize.y);

		/* One line is as high as the icon and 5 around it; more lines add to the same 5 above and below. */
		EXPECT_FLOAT_EQ(bar.layoutSize.y, eui::editorTokens.size.lockIcon + 2.F * room);
		const auto barPadding = surface->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		EXPECT_FLOAT_EQ(barPadding.y + padding.y, room);
		EXPECT_FLOAT_EQ(barPadding.w + padding.w, room);
	}

	TEST_F(PropertyLock, DeletedActorEndsTheLock) {
		auto first = spawnActor<HierarchyComponent>();
		const auto second = spawnActor<HierarchyComponent>();
		second->setLabel(ActorLabel { .text = "Second" });
		first->setLabel(ActorLabel { .text = "First" });
		select(first);
		lock();
		select(second);
		EXPECT_TRUE(locked());
		EXPECT_EQ(head().first, "First");

		first.reset();
		host->tick(std::chrono::milliseconds { 300 });
		host->tick();
		host->tick();

		EXPECT_FALSE(locked());
		EXPECT_EQ(head().first, "Second");
		EXPECT_EQ(bar(), "");
	}

	TEST_F(PropertyLock, DeletedActorDropsItsOpenText) {
		auto actors = PlacedActors {};
		actors.second->setLabel(ActorLabel { .text = "Second" });
		select(actors.first);
		lock();
		const auto input = positionX(sections()[1]);
		ASSERT_NE(input, nullptr);
		WindowManager::get()->focus(host->window, input);
		input->setEditText("7");
		select(actors.second);
		EXPECT_TRUE(locked());
		EXPECT_EQ(actors.firstX(), 1.F);

		actors.first.reset();
		host->tick(std::chrono::milliseconds { 300 });
		host->tick();
		host->tick();
		WindowManager::get()->route(
			host->window,
			engine::input::event::KeyboardEvent { engine::input::key::enter, true, 0u }
		);
		host->tick();
		// The axes show what the bindings wrote
		host->reflow();

		EXPECT_FALSE(locked());
		EXPECT_EQ(head().first, "Second");
		EXPECT_EQ(positionX(sections()[1])->value(), 2.0);
		EXPECT_EQ(actors.secondX(), 2.F);
	}

	TEST_F(PropertyLock, DeadActorCannotBeLocked) {
		auto actor = spawnActor<HierarchyComponent>();
		select(actor);

		actor.reset();
		lock();

		EXPECT_FALSE(locked());
		host->tick(std::chrono::milliseconds { 300 });
		host->tick();
		EXPECT_TRUE(sections().empty());
	}

	TEST_F(PropertyLock, TypedTextStaysWithTheLockedActor) {
		const auto actors = PlacedActors {};
		select(actors.first);
		lock();
		const auto input = positionX(sections()[1]);
		WindowManager::get()->focus(host->window, input);
		input->setEditText("7");

		select(actors.second);
		EXPECT_EQ(actors.firstX(), 1.F);
		WindowManager::get()->route(
			host->window,
			engine::input::event::KeyboardEvent { engine::input::key::enter, true, 0u }
		);

		EXPECT_EQ(actors.firstX(), 7.F);
		EXPECT_EQ(actors.secondX(), 2.F);
	}

	TEST_F(PropertyHead, LockByKeyboard) {
		const auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		host->reflow();
		const auto buttons = headButtons();
		ASSERT_EQ(buttons.size(), 3uz);
		const auto button = buttons[1];
		const auto press = [this](const auto key_) {
			WindowManager::get()->route(host->window, engine::input::event::KeyboardEvent { key_, true, 0u });
			host->tick();
		};
		for (auto i = 0; i < 16 && host->window->getFocusTarget() != button; ++i) {
			press(engine::input::key::tab);
		}
		ASSERT_EQ(host->window->getFocusTarget(), button);
		const auto locked = [this] {
			auto value = false;
			return controller->getModel().locked().read(value) && value;
		};

		press(engine::input::key::space);
		EXPECT_TRUE(locked());
		press(engine::input::key::space);
		EXPECT_FALSE(locked());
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

		EXPECT_EQ(head(), (Head { "Unnamed actor", "Actor" }));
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
		second->setLabel(ActorLabel { .text = "Second" });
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

		EXPECT_EQ(head(), (Head { "Second", "Actor" }));
	}

	TEST_F(PropertyHead, LongNameStaysOneLine) {
		showThemed();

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
		EXPECT_FLOAT_EQ(nameLayout.layoutOffset.x, t.size.headPadX + t.size.icon + t.size.headGap);
		EXPECT_NEAR(nameLayout.layoutOffset.y + oneLine * 0.5F, t.size.islandHeader * 0.5F, 0.5F);
		EXPECT_GT(typeLayout.layoutSize.x, 0.F);
		EXPECT_FLOAT_EQ(
			typeLayout.layoutOffset.x,
			nameLayout.layoutOffset.x + nameLayout.layoutSize.x + t.size.headGap
		);
		const auto& ide = ideButton()->getLayoutState();
		EXPECT_LE(typeLayout.layoutOffset.x + typeLayout.layoutSize.x, ide.layoutOffset.x);
		/* The lock button and then the "more" button end the row. */
		EXPECT_FLOAT_EQ(
			ide.layoutOffset.x + ide.layoutSize.x,
			320.F - t.size.headPadRight - 2.F * (t.size.iconButton + t.size.headButtonGap)
		);

		const auto container = controller->getView().container.lock();
		const auto& head = name->parent()->parent()->getLayoutState();
		const auto& panel = controller->getView().main->getLayoutState();
		const auto& box = container->getLayoutState();
		const auto boxBottom = box.layoutOffset.y + box.layoutSize.y;
		EXPECT_FLOAT_EQ(head.layoutSize.y, t.size.islandHeader);
		const auto chipRow = t.size.chipHeight + t.size.chipRowPadBottom;
		const auto searchRow = t.size.fieldHostHeight + t.size.searchPadBottom - t.size.fieldRingSpace;
		EXPECT_FLOAT_EQ(
			box.layoutOffset.y,
			head.layoutOffset.y + head.layoutSize.y + t.size.border + t.size.headPadBottom + chipRow + searchRow
		);
		EXPECT_FLOAT_EQ(boxBottom, panel.layoutOffset.y + panel.layoutSize.y);
		/* The head icon lies as far above the chips as it lies below the text of the panel's tab, which is a tab slot high. */
		const auto iconBottom = head.layoutOffset.y + (t.size.islandHeader + t.size.icon) * 0.5F;
		EXPECT_FLOAT_EQ(
			box.layoutOffset.y - searchRow - chipRow - iconBottom,
			(t.size.islandHeader - t.size.tabSlot) * 0.5F + (t.size.islandHeader - t.size.icon) * 0.5F
		);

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

	TEST_F(PropertyHead, SpaceBelowTheLine) {
		showThemed();
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();
		actor->setLabel(ActorLabel { .text = "Lamp" });
		select(actor);
		host->reflow();

		/* One more under the line than between the blocks, so that the head icon lies in the middle, see above. */
		constexpr auto underLine = 9.F;
		constexpr auto gap = 8.F;
		const auto lineBottom = [this] {
			const auto& head = headText(Names::propertyHeadName)->parent()->parent()->getLayoutState();
			return head.layoutOffset.y + head.layoutSize.y + eui::editorTokens.size.border;
		};
		const auto chipTop = [this] { return chipsOf(controller->getView().main).front()->getLayoutState().layoutOffset.y; };
		EXPECT_FLOAT_EQ(chipTop(), lineBottom() + underLine);

		controller->getModel().setLocked(true, model.scene.selected, controller->getView().main);
		host->tick();
		host->reflow();

		const auto& bar = headText(Names::lockBarText)->parent()->parent()->getLayoutState();
		EXPECT_FLOAT_EQ(bar.layoutOffset.y, lineBottom() + underLine);
		EXPECT_FLOAT_EQ(chipTop(), bar.layoutOffset.y + bar.layoutSize.y + gap);
	}

	TEST_F(PropertyHead, NamesTheActorOfASelectedComponent) {
		const auto actor = spawnActor<HierarchyComponent, PointLightComponent>();
		actor->setLabel(ActorLabel { .text = "Lamp" });

		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { componentsOf(actor)[1] }));
		host->tick();
		host->tick();
		host->tick();

		EXPECT_EQ(head(), (Head { "Lamp", "Actor" }));
	}

	TEST_F(PropertyHead, IdeButtonSaysWhy) {
		using namespace std::chrono_literals;
		auto tooltips = make_sptr<uikit::TooltipService>();
		controller = eui::makeProperty(
			{ .editorUiModel = model, .service = properties, .tooltips = tooltips }
		);
		showThemed();
		select(spawnActor<HierarchyComponent>());
		host->reflow();
		const auto button = ideButton();
		ASSERT_NE(button, nullptr);
		EXPECT_FALSE(button->isEnabled());

		auto router = EventRouter {};
		router.registerWindow(host->window);
		router.addObserver(tooltips.get());
		const auto& layout = button->getLayoutState();
		router.route(
			host->window,
			engine::input::event::MouseMoveEvent {
				layout.layoutOffset + layout.layoutSize * 0.5F,
				math::fvec2 { 0.F },
				0u,
				0u
			}
		);
		auto now = std::chrono::steady_clock::time_point {} + 1000s;
		tooltips->tick(now);
		tooltips->tick(now + 500ms);

		ASSERT_TRUE(tooltips->isOpen());
		auto text = std::string {};
		const auto collect = [&](const auto& self_, ref<const sptr<Widget>> root_) -> void {
			if (const auto part = Cast<uikit::Text>(root_); part != nullptr) {
				text += part->getText();
			}
			for (const auto& child : *root_->children()) {
				self_(self_, child);
			}
		};
		collect(collect, host->window->layers().back()->host.lock());
		EXPECT_EQ(text, "Opening source files is not available yet.");

		tooltips->clear();
		router.removeObserver(tooltips.get());
	}

	TEST_F(PropertySubject, RemovedComponentShowsTheActor) {
		/* The twin has what the actor keeps, so its sections are those of the whole actor. */
		const auto twin = spawnActor<HierarchyComponent, HierarchyComponent>();
		select(twin);
		const auto whole = sections().size();

		const auto actor = spawnActor<HierarchyComponent, PointLightComponent, HierarchyComponent>();
		const auto component = componentsOf(actor)[1];
		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { component }));
		host->tick();
		host->tick();
		host->tick();
		ASSERT_NE(sections().size(), whole);

		actor->destroyComponent(*component);
		host->tick(std::chrono::milliseconds { 300 });
		host->tick();
		host->tick();

		auto shown = engine::acs::ComponentKey {};
		ASSERT_TRUE(controller->getModel().shown().read(shown));
		EXPECT_TRUE(eui::service::sameSubject(shown, eui::service::keyOf(nmpt<Actor> { actor.get() })));
		EXPECT_EQ(sections().size(), whole);
	}

	TEST_F(PropertySubject, ComponentRemovedBeforeThePollShowsTheActor) {
		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent, HierarchyComponent>();
		const auto components = componentsOf(actor);
		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { components[1] }));
		host->tick();
		host->tick();
		host->tick();

		actor->destroyComponent(*components[1]);
		host->tick(std::chrono::milliseconds { 300 });
		auto shown = engine::acs::ComponentKey {};
		ASSERT_TRUE(controller->getModel().shown().read(shown));
		const auto actorKey = eui::service::keyOf(nmpt<Actor> { actor.get() });
		ASSERT_TRUE(eui::service::sameSubject(shown, actorKey));

		/* The state was not polled since the fallback, so it still names the removed component. */
		const auto other = eui::service::keyOf(nmpt<HierarchyComponent> { components[2] });
		controller->getModel().show(other, controller->getView().main);
		actor->destroyComponent(*components[2]);
		host->tick(std::chrono::milliseconds { 300 });
		host->tick();
		host->tick();

		ASSERT_TRUE(controller->getModel().shown().read(shown));
		EXPECT_TRUE(eui::service::sameSubject(shown, actorKey));
	}

	TEST_F(PropertySubject, TypedTextOfARemovedComponentIsWrittenNowhere) {
		const auto twin = spawnActor<HierarchyComponent, HierarchyComponent>();
		select(twin);
		const auto whole = sections().size();

		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent, HierarchyComponent>();
		const auto components = componentsOf(actor);
		place(components[0], 1.F);
		place(components[1], 2.F);
		place(components[2], 3.F);
		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { components[1] }));
		host->tick();
		host->tick();
		host->tick();
		host->reflow();
		const auto input = positionX(sections()[0]);
		ASSERT_EQ(input->value(), 2.0);
		input->setEditText("7");

		actor->destroyComponent(*components[1]);
		host->tick(std::chrono::milliseconds { 300 });
		host->tick();
		host->tick();

		EXPECT_EQ(placeOf(components[0]), 1.F);
		EXPECT_EQ(placeOf(components[2]), 3.F);
		EXPECT_EQ(sections().size(), whole);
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
		/* The list of the sections. */
		const auto list = childOf(childOf(controller->getView().container.lock(), 0uz), 0uz);
		const auto input = positionX(sections()[1]);

		controller.reset();
		place(componentsOf(actor)[0], 3.F);
		model.scene.selected.set({});
		host->tick(std::chrono::milliseconds { 250 });

		EXPECT_EQ(list->children()->size(), 2u);
		host->reflow();
		EXPECT_EQ(input->value(), 3.0);
	}

	TEST_F(PropertyPanel, SteadyPanelAllocatesNothing) {
		#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
		#endif

		const auto actor = spawnActor<HierarchyComponent, PointLightComponent, CameraComponent>();
		actor->setLabel(ActorLabel { .text = String(40uz, 'n') });
		select(actor);
		ASSERT_EQ(sections().size(), 6u);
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

	TEST_F(PropertySubject, ShowKeepsTheSelection) {
		const auto actors = PlacedActors {};
		select(actors.first);
		const auto selected = model.scene.selected.value();
		const auto input = positionX(sections()[1]);
		input->setEditText("7");

		const auto component = eui::service::keyOf(nmpt<HierarchyComponent> { componentsOf(actors.second)[0] });
		controller->getModel().show(component, controller->getView().main);

		auto shown = engine::acs::ComponentKey {};
		ASSERT_TRUE(controller->getModel().shown().read(shown));
		EXPECT_TRUE(eui::service::sameSubject(shown, component));
		EXPECT_EQ(actors.firstX(), 7.F);
		EXPECT_EQ(actors.secondX(), 2.F);
		EXPECT_TRUE(eui::service::sameSubject(model.scene.selected.value(), selected));
	}

	/* The hierarchy and the properties in one window, so the press takes the path of the mouse. */
	TEST_F(PropertyPanel, PressOnAnotherRowSendsTypedTextToThePreviousActor) {
		auto level = core::make_root_like_level();
		const auto placed = [&level](ref<const String> label_, const f32 x_) {
			auto spawned = spawnActor<HierarchyComponent>();
			const auto component = componentsOf(spawned).front();
			place(component, x_);
			level->addActor(std::move(spawned))->setLabel(ActorLabel { .text = label_ });
			return component;
		};
		const auto* const first = placed("first", 1.F);
		const auto* const second = placed("second", 2.F);
		model.scene.instance.set(nmpt<core::Level> { level.get() });

		const auto hierarchy = eui::makeSceneHierarchy(
			{
				.editorUiModel = model,
				.claim = [](std::uintptr_t, auto read_) {
					read_();
					return true;
				}
			}
		);
		const auto column = make_sptr<uikit::VerticalLayout>();
		// The window of the set up still parents the properties
		host.reset();
		host.emplace();
		host->resize(math::vec2 { 400.F, 1200.F });
		column->addChild(hierarchy->getView().main);
		column->addChild(controller->getView().main);
		host->show(column);

		const auto& manager = WindowManager::get();
		manager->registerWindow(host->window);
		const auto settle = [this] {
			host->tick(std::chrono::milliseconds { 300 });
			host->tick();
			host->tick();
			host->reflow();
		};
		const auto press = [this](ref<const sptr<Widget>> widget_) {
			pressAt(*host, middleOf(widget_), 1u);
		};
		const auto pressRow = [&](const std::string_view label_) {
			for (const auto& child : *hierarchy->getView().list->children()) {
				const auto row = (*child->children())[0];
				if (findText(row, label_) != nullptr) {
					press(row);
					settle();
					return;
				}
			}
			FAIL() << "no row " << label_;
		};

		settle();
		ASSERT_NO_FATAL_FAILURE(pressRow("first"));
		const auto input = positionX(sections()[1]);
		ASSERT_EQ(input->value(), 1.0);
		press(input);
		settle();
		input->setEditText("7");

		ASSERT_NO_FATAL_FAILURE(pressRow("second"));

		EXPECT_EQ(placeOf(first), 7.F);
		EXPECT_EQ(placeOf(second), 2.F);
		EXPECT_EQ(positionX(sections()[1])->value(), 2.0);

		ASSERT_NO_FATAL_FAILURE(pressRow("first"));
		EXPECT_EQ(positionX(sections()[1])->value(), 7.0);
		manager->unregisterWindow(host->window.get());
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
		const auto at = middleOf(input);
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
		const auto at = middleOf(input);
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

	TEST_F(PropertyPanel, KeptSectionSettlesForItsNextComponent) {
		const auto pair = spawnPair<HierarchyComponent>();
		place(pair.first, 2.F);
		place(pair.second, 3.F);
		select(pair.actor);
		/* The actor, the root, then the pair. */
		const auto input = positionX(sections()[2]);
		type(*input, "abc");
		ASSERT_FALSE(input->message().empty());

		pair.actor->destroyComponent(*pair.first);
		host->tick(std::chrono::milliseconds { 250 });
		host->tick();
		/* The section has settled; the field reads its component at the next poll. */
		host->tick(std::chrono::milliseconds { 250 });
		host->reflow();

		EXPECT_EQ(input, positionX(sections()[2]));
		EXPECT_TRUE(input->message().empty());
		EXPECT_EQ(input->value(), 3.0);
		type(*input, "8");
		EXPECT_EQ(placeOf(pair.second), 8.F);
	}

	class MoreMenu :
		public FoldMemory {
	protected:
		void SetUp() override {
			FoldMemory::SetUp();
			showThemed();
			WindowManager::get()->registerWindow(host->window);
		}

		void TearDown() override {
			WindowManager::get()->unregisterWindow(host->window.get());
			FoldMemory::TearDown();
		}

		void settle() {
			host->tick(std::chrono::milliseconds { 300 });
			host->tick();
			host->tick();
			host->reflow();
		}

		void press(ref<const sptr<Widget>> widget_) {
			ASSERT_NE(widget_, nullptr);
			host->reflow();
			pressAt(*host, middleOf(widget_));
			settle();
		}

		void key(const u32 key_) {
			WindowManager::get()->route(host->window, engine::input::event::KeyboardEvent { key_, true, 0u });
			settle();
		}

		/* The last button of the head. */
		[[nodiscard]] sptr<uikit::ActionButton> more() const {
			const auto buttons = headButtons();
			return buttons.empty() ? nullptr : buttons.back();
		}

		void pick(const std::string_view title_) {
			press(more());
			press(rowOf(findText(host->window, title_)));
		}

		/* The label of a button of the dialog, the menu is closed by then. */
		[[nodiscard]] sptr<Widget> dialogButton(const u32 idx_) const {
			return findText(host->window, idx_ == 0u ? "Cancel" : "Reset all");
		}

		void confirm() {
			press(dialogButton(1u));
		}

		/* The click of the base unregisters the window, which this fixture keeps registered. */
		void click(ref<const sptr<Widget>> fold_) {
			press(childOf(fold_, 0));
		}

		[[nodiscard]] static bool hasDialog() {
			return WindowManager::get()->activeModal().has_value();
		}

		[[nodiscard]] bool hasMenu() const {
			return WindowManager::get()->hasOpenPopup(host->window.get());
		}

		[[nodiscard]] static VolatileActor<> scaledActor(const f32 scale_) {
			auto actor = spawnActor<HierarchyComponent, CameraComponent>();
			const auto component = componentsOf(actor)[0];
			auto next = component->getLocalTransform();
			next.scale().setX(scale_);
			component->setLocalTransform(next);
			return actor;
		}

		/* Types into the search field, which is empty. */
		void search(const StringView text_) {
			typeSearch(*host, controller->getView().main, text_);
			settle();
		}

		/* A panel which only shows the camera, which has no transform. */
		[[nodiscard]] auto showCameraOnly() {
			properties = make_sptr<eui::service::PropertyService>();
			properties->registerProperty(
				{ .debugName = "camera", .section = "Camera", .selector = CameraComponent::typeId, .view = &emptyView }
			);
			WindowManager::get()->unregisterWindow(host->window.get());
			host.reset();
			controller = eui::makeProperty({ .editorUiModel = model, .service = properties });
			host.emplace();
			host->resize(math::vec2 { 320.F, 2000.F });
			showThemed();
			WindowManager::get()->registerWindow(host->window);

			auto actor = spawnActor<HierarchyComponent, CameraComponent>();
			model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { componentsOf(actor)[1] }));
			settle();

			return actor;
		}

		[[nodiscard]] static math::vec3 scaleOf(ref<const VolatileActor<>> actor_) {
			return componentsOf(actor_)[0]->getLocalTransform().scale();
		}

		[[nodiscard]] static std::string resetText(const std::string_view name_, const std::string_view tail_) {
			return std::format(
				"Every property of \"{}\" that has a default returns to it{}. This cannot be undone.",
				name_,
				tail_
			);
		}
	};

	TEST_F(MoreMenu, OpensBelowItsButton) {
		const auto actor = spawnActor<HierarchyComponent>();
		select(actor);
		ASSERT_NE(more(), nullptr);
		press(more());
		ASSERT_TRUE(hasMenu());

		auto titles = Titles {};
		auto destructive = std::vector<bool> {};
		auto top = 0.F;
		for (const auto& widget : widgetsOf(host->window)) {
			if (Cast<eui::MenuItem>(widget) == nullptr) {
				continue;
			}

			const auto normal = textOf(widget, "[MenuItem] > title");
			const auto danger = textOf(widget, "[MenuItem] > title-danger");
			const auto title = normal != nullptr ? normal : danger;
			ASSERT_NE(title, nullptr);
			titles.emplace_back(title->getText());
			destructive.push_back(danger != nullptr);
			top = top == 0.F ? widget->getLayoutState().layoutOffset.y : top;
		}
		EXPECT_EQ(titles, (Titles { "Expand all", "Collapse all", "Reset all" }));
		EXPECT_EQ(destructive, (std::vector { false, false, true }));
		const auto& button = more()->getLayoutState();
		EXPECT_GE(top, button.layoutOffset.y + button.layoutSize.y);

		key(engine::input::key::escape);
		EXPECT_FALSE(hasMenu());
		EXPECT_EQ(host->window->getFocusTarget(), more());

		/* A second click closes it. */
		press(more());
		ASSERT_TRUE(hasMenu());
		press(more());
		EXPECT_FALSE(hasMenu());
	}

	TEST_F(MoreMenu, CollapseAllIsRemembered) {
		const auto first = spawnActor<HierarchyComponent, PointLightComponent>();
		const auto second = spawnActor<HierarchyComponent, PointLightComponent>();
		select(first);

		pick("Collapse all");
		EXPECT_FALSE(hasMenu());
		select(second);

		EXPECT_EQ(closed(), (std::vector { true, true, true, true }));
	}

	TEST_F(MoreMenu, ExpandAllOpensAdvanced) {
		const auto actor = spawnActor<HierarchyComponent, CameraComponent>();
		select(actor);
		click(cameraSection());
		ASSERT_TRUE(isClosed(cameraSection()));

		pick("Expand all");

		EXPECT_FALSE(isClosed(cameraSection()));
		EXPECT_FALSE(isClosed(advancedOf(cameraSection())));
	}

	TEST_F(MoreMenu, ResetAllAsksFirst) {
		const auto actor = scaledActor(2.F);
		actor->setLabel(ActorLabel { .text = "Lamp" });
		select(actor);

		pick("Reset all");

		EXPECT_TRUE(hasDialog());
		EXPECT_FALSE(hasMenu());
		EXPECT_NE(findText(host->window, "Reset all?"), nullptr);
		EXPECT_NE(findText(host->window, resetText("Lamp", ", including its transform")), nullptr);
		EXPECT_EQ(scaleOf(actor).x, 2.F);
		EXPECT_NE(findText(host->window->getFocusTarget(), "Cancel"), nullptr);
	}

	TEST_F(MoreMenu, ResetAllSaysThatHiddenRowsAreIncluded) {
		const auto actor = scaledActor(2.F);
		actor->setLabel(ActorLabel { .text = "Lamp" });
		select(actor);
		search("scale");

		pick("Reset all");

		EXPECT_NE(
			findText(host->window, resetText("Lamp", ", including its transform and those the search hides")),
			nullptr
		);
		press(dialogButton(0u));

		const auto camera = showCameraOnly();
		search("scale");

		pick("Reset all");

		EXPECT_NE(findText(host->window, resetText("Camera", ", including those the search hides")), nullptr);
	}

	TEST_F(MoreMenu, ResetAllKeepsTheText) {
		const auto actor = scaledActor(2.F);
		auto camera = ptr<CameraComponent> { nullptr };
		for (auto* const component : actor->getComponents()) {
			if (auto* const found = Cast<CameraComponent>(component)) {
				camera = found;
			}
		}
		ASSERT_NE(camera, nullptr);
		const auto fov = camera->getFov();
		camera->setFov(123.F);
		select(actor);
		const auto fields = allOf<uikit::SearchField>(controller->getView().main);
		ASSERT_EQ(fields.size(), 1uz);
		const auto shownScales = [this]() {
			auto result = 0u;
			for (const auto& row : allOf<uikit::FieldRow>(controller->getView().main)) {
				if (row->label() == nullptr || StringView { row->label()->labelText()->getText() } != "Scale") {
					continue;
				}

				result += isShown(row) ? 1u : 0u;
			}
			return result;
		};
		/* Only the scale of the hierarchy component is 2. */
		search("2");
		ASSERT_NE(shownScales(), 0u);
		const auto before = shownScales();

		pick("Reset all");
		confirm();
		for (auto i = 0; i < 2; ++i) {
			settle();
		}

		EXPECT_EQ(scaleOf(actor).x, 1.F);
		EXPECT_EQ(camera->getFov(), fov);
		EXPECT_EQ(fields.front()->edit().text(), "2");
		EXPECT_EQ(shownScales(), before - 1u);
	}

	TEST_F(MoreMenu, ResetAllNamesANamedComponent) {
		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent>();
		componentsOf(actor)[1]->setLabel(ComponentLabel { .text = "Bulb" });
		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { componentsOf(actor)[1] }));
		settle();

		pick("Reset all");

		EXPECT_NE(findText(host->window, resetText("Bulb \u00B7 Hierarchy", ", including its transform")), nullptr);
	}

	TEST_F(MoreMenu, ResetAllNamesAComponentWithoutTransform) {
		const auto actor = showCameraOnly();

		pick("Reset all");

		EXPECT_NE(findText(host->window, resetText("Camera", "")), nullptr);
	}

	TEST_F(MoreMenu, ResetAllResetsOnlyTheShownComponent) {
		const auto actor = spawnActor<HierarchyComponent, HierarchyComponent>();
		for (const auto& component : componentsOf(actor)) {
			auto next = component->getLocalTransform();
			next.scale().setX(2.F);
			component->setLocalTransform(next);
		}
		model.scene.selected.set(eui::service::keyOf(nmpt<HierarchyComponent> { componentsOf(actor)[1] }));
		settle();

		pick("Reset all");
		confirm();

		EXPECT_EQ(componentsOf(actor)[1]->getLocalTransform().scale().x, 1.F);
		EXPECT_EQ(scaleOf(actor).x, 2.F);
	}

	TEST_F(MoreMenu, CancelChangesNothing) {
		const auto actor = scaledActor(2.F);
		select(actor);
		pick("Reset all");
		ASSERT_TRUE(hasDialog());

		press(dialogButton(0u));

		EXPECT_FALSE(hasDialog());
		EXPECT_EQ(scaleOf(actor).x, 2.F);
		EXPECT_EQ(host->window->getFocusTarget(), more());
	}

	TEST_F(MoreMenu, EnterChangesNothing) {
		const auto actor = scaledActor(2.F);
		select(actor);
		pick("Reset all");
		ASSERT_TRUE(hasDialog());

		key(engine::input::key::enter);

		EXPECT_FALSE(hasDialog());
		EXPECT_EQ(scaleOf(actor).x, 2.F);
		EXPECT_EQ(host->window->getFocusTarget(), more());
	}

	TEST_F(MoreMenu, ResetIsForTheAskedObject) {
		const auto asked = scaledActor(2.F);
		const auto other = scaledActor(3.F);
		select(asked);
		pick("Reset all");
		ASSERT_TRUE(hasDialog());

		select(other);
		confirm();

		EXPECT_FALSE(hasDialog());
		EXPECT_EQ(scaleOf(asked).x, 2.F);
		EXPECT_EQ(scaleOf(other).x, 3.F);
	}

	/* The sections follow the subject a tick later, until then they still write to the one before. */
	TEST_F(MoreMenu, ResetReachesNoSectionOfAnotherObject) {
		const auto asked = scaledActor(2.F);
		const auto other = scaledActor(3.F);
		select(asked);
		pick("Reset all");
		ASSERT_TRUE(hasDialog());

		select(other);
		controller->getModel().show(eui::service::keyOf(nmpt<Actor> { asked.get() }), controller->getView().main);
		confirm();

		EXPECT_EQ(scaleOf(other).x, 3.F);
	}

	TEST_F(MoreMenu, ConfirmReachesClosedFolds) {
		const auto actor = scaledActor(2.F);
		const auto camera = static_cast<ptr<CameraComponent>>(componentsOf(actor)[1]);
		const auto locked = camera->isAspectLocked();
		select(actor);
		click(cameraSection());
		camera->lockAspectRatio(not locked);

		pick("Reset all");
		confirm();

		EXPECT_EQ(scaleOf(actor).x, 1.F);
		EXPECT_EQ(camera->isAspectLocked(), locked);
		EXPECT_TRUE(isClosed(cameraSection()));
		EXPECT_TRUE(isClosed(advancedOf(cameraSection())));
	}

	TEST_F(MoreMenu, TypedTextIsResetToo) {
		const auto actor = scaledActor(2.F);
		select(actor);
		const auto scale = Cast<uikit::InputVec>(inputOf(sections()[1], "Scale"));
		ASSERT_NE(scale, nullptr);
		press(scale->axis(0u));
		scale->axis(0u)->setEditText("5");

		pick("Reset all");
		ASSERT_TRUE(hasDialog());
		EXPECT_EQ(scaleOf(actor).x, 5.F);
		confirm();

		EXPECT_EQ(scaleOf(actor).x, 1.F);
		EXPECT_EQ(scaleOf(actor).y, 1.F);
		EXPECT_EQ(scaleOf(actor).z, 1.F);
	}

	TEST_F(MoreMenu, ResetOfADeletedActorWritesNothing) {
		const auto other = scaledActor(3.F);

		{
			const auto asked = scaledActor(2.F);
			select(asked);
			pick("Reset all");
			ASSERT_TRUE(hasDialog());
		}
		confirm();

		EXPECT_FALSE(hasDialog());
		EXPECT_EQ(scaleOf(other).x, 3.F);
	}

	TEST_F(MoreMenu, ResetAllOfAGoneActorAsksNothing) {
		auto asked = std::optional<VolatileActor<>> {};
		asked.emplace(scaledActor(2.F));
		select(*asked);
		press(more());
		ASSERT_TRUE(hasMenu());

		/* Deleted while the menu is open, the panel has not followed yet. */
		asked.reset();
		press(rowOf(findText(host->window, "Reset all")));

		EXPECT_FALSE(hasDialog());
		EXPECT_FALSE(hasMenu());
	}

	TEST_F(MoreMenu, FocusReturnsToTheButtonAfterAReset) {
		const auto actor = scaledActor(2.F);
		select(actor);
		pick("Reset all");
		confirm();

		EXPECT_EQ(host->window->getFocusTarget(), more());
	}

	TEST_F(MoreMenu, ResetReachesTheLockedActorNotTheSelectedOne) {
		const auto locked = scaledActor(2.F);
		const auto selected = scaledActor(3.F);
		select(locked);
		controller->getModel().setLocked(true, model.scene.selected, controller->getView().main);
		select(selected);

		pick("Reset all");
		confirm();

		EXPECT_EQ(scaleOf(locked).x, 1.F);
		EXPECT_EQ(scaleOf(selected).x, 3.F);
	}

	TEST_F(MoreMenu, ResetByKeyboardAlone) {
		const auto actor = scaledActor(2.F);
		select(actor);

		for (auto i = 0; i < 64 && host->window->getFocusTarget() != more(); ++i) {
			key(engine::input::key::tab);
		}
		ASSERT_EQ(host->window->getFocusTarget(), more());
		key(engine::input::key::enter);
		ASSERT_TRUE(hasMenu());

		/* The menu keeps the focus, the arrows move its highlight. */
		const auto row = Cast<eui::MenuItem>(rowOf(findText(host->window, "Reset all")));
		ASSERT_NE(row, nullptr);
		for (auto i = 0; i < 8 && not row->isHighlighted(); ++i) {
			key(engine::input::key::down);
		}
		ASSERT_TRUE(row->isHighlighted());
		key(engine::input::key::enter);
		ASSERT_TRUE(hasDialog());

		auto button = dialogButton(1u);
		while (button != nullptr && Cast<uikit::ActionButton>(button) == nullptr) {
			button = button->parent();
		}
		ASSERT_NE(button, nullptr);
		for (auto i = 0; i < 8 && host->window->getFocusTarget() != button; ++i) {
			key(engine::input::key::tab);
		}
		ASSERT_EQ(host->window->getFocusTarget(), button);
		key(engine::input::key::enter);

		EXPECT_FALSE(hasDialog());
		EXPECT_EQ(scaleOf(actor).x, 1.F);
	}

	TEST_F(MoreMenu, ClosingThePanelClosesMenuAndDialog) {
		const auto actor = scaledActor(2.F);
		select(actor);
		press(more());
		ASSERT_TRUE(hasMenu());

		controller.reset();
		settle();
		EXPECT_FALSE(hasMenu());

		controller = eui::makeProperty({ .editorUiModel = model, .service = properties });
		showThemed();
		select(actor);
		pick("Reset all");
		ASSERT_TRUE(hasDialog());

		controller.reset();
		settle();

		EXPECT_FALSE(hasDialog());
		EXPECT_EQ(scaleOf(actor).x, 2.F);
	}

	/**/

	namespace {
		/* Twelve components, all names 40 characters long. */
		[[nodiscard]] VolatileActor<> spawnHeaderActor() {
			auto actor = spawnActor<HierarchyComponent, CameraComponent, CameraComponent, PointLightComponent,
				StaticGeometryComponent, BoxShapeCollisionComponent, SkyboxComponent, HierarchyComponent,
				HierarchyComponent, HierarchyComponent, HierarchyComponent, HierarchyComponent>();
			actor->setLabel(ActorLabel { .text = String(40uz, 'n') });
			for (auto* const component : componentsOf(actor)) {
				component->setLabel(ComponentLabel { .text = String(40uz, 'c') });
			}
			return actor;
		}

		/* A panel over a whole actor, 400 wide. Routes input like the editor window. */
		class WholePanel :
			public PropertyPanel {
		private:
			/* Two cameras give two Advanced folds. */
			VolatileActor<> _actor = spawnActor<HierarchyComponent, CameraComponent, CameraComponent,
				PointLightComponent, StaticGeometryComponent, BoxShapeCollisionComponent, SkyboxComponent>();

		protected:
			void TearDown() override {
				WindowManager::get()->unregisterWindow(host->window.get());
				PropertyPanel::TearDown();
			}

			/* The skybox adds read only fields. */
			void showWholeActor(const f32 height_) {
				host->resize(math::vec2 { 400.F, height_ });
				showThemed();
				WindowManager::get()->registerWindow(host->window);

				select(_actor);
			}

			[[nodiscard]] std::vector<sptr<Widget>> focusables() const {
				return focusablesOf(controller->getView().main);
			}

			/* The Advanced fold of the first section which has one, from the section at from_ on. */
			[[nodiscard]] std::pair<size_t, sptr<eui::Collapse>> advancedFrom(const size_t from_) const {
				const auto all = sections();
				for (auto i = from_; i < all.size(); ++i) {
					const auto content = childOf(all[i], 1);
					if (content->children()->size() > 1uz) {
						return { i, Cast<eui::Collapse>(childOf(content, 1)) };
					}
				}
				return { all.size(), nullptr };
			}

			void settle() {
				host->tick();
				host->reflow();
			}

			/* The chips which are not folded, "+N" last. */
			[[nodiscard]] std::vector<sptr<eui::ClickChip>> shownChips() const {
				auto result = chipsOf(controller->getView().main);
				std::erase_if(result, [](const auto& it_) { return it_->getLayoutState().layoutSize.x <= 0.F; });
				return result;
			}

			/* Head, lock bar and chip row, each widget with a name. */
			[[nodiscard]] std::vector<std::pair<std::string, sptr<Widget>>> headerParts() const {
				auto result = std::vector<std::pair<std::string, sptr<Widget>>> {};
				const auto name = headText(Names::propertyHeadName);
				const auto bar = headText(Names::lockBarText);
				const auto buttons = headButtons();
				const auto chips = shownChips();
				if (name == nullptr || bar == nullptr || buttons.size() != 3uz || chips.size() < 3uz) {
					return result;
				}

				result.emplace_back("head row", name->parent());
				result.emplace_back("name", name);
				result.emplace_back("type", headText(Names::propertyHeadType));
				result.emplace_back("IDE", buttons[0]);
				result.emplace_back("lock", buttons[1]);
				result.emplace_back("more", buttons[2]);
				result.emplace_back("lock bar", bar->parent()->parent());
				result.emplace_back("lock bar text", bar);
				result.emplace_back("chip row", chips[0]->parent());
				for (auto i = 0uz; i < chips.size(); ++i) {
					result.emplace_back(std::format("chip {}", i), chips[i]);
				}
				return result;
			}

			/* The focus on the widget, then its outline within every box around it. */
			void expectUncut(ref<const sptr<Widget>> focusable_, const bool ringed_) {
				const auto target = ringedOf(focusable_);
				ASSERT_NE(target, nullptr);
				const auto rect = rectsOf({ target })[0];
				/* The width of the ring as it is drawn, known only with the focus. */
				WindowManager::get()->focus(host->window, focusable_);
				settle();
				const auto surface = Cast<uikit::Surface>(target);
				ASSERT_NE(surface, nullptr);
				const auto width = surface->getStyleAttributes().valueOf<attr::PaintStyle::ringWidth>();
				if (ringed_) {
					ASSERT_GT(width, 0.F) << target->getTag();
				}
				ASSERT_GT(rect.z, 0.F) << target->getTag();

				for (auto parent = target->parent(); parent != nullptr; parent = parent->parent()) {
					auto clip = rectsOf({ parent })[0];
					/* The scroll box clips at its content, inside the padding. */
					if (parent == sptr<Widget> { controller->getView().container.lock() }) {
						const auto padding = controller->getView().container.lock()->get<attr::BoxLayout::padding>();
						clip = {
							clip.x + padding.x, clip.y + padding.y,
							clip.z - padding.x - padding.z, clip.w - padding.y - padding.w
						};

					} else if (Cast<uikit::VerticalLayout>(parent) == nullptr &&
						Cast<uikit::HorizontalLayout>(parent) == nullptr && Cast<uikit::BoxLayout>(parent) == nullptr &&
						not parent->getStaticClassList().contains(Names::propertySearch)) {

						continue;
					}

					EXPECT_GE(rect.x - width, clip.x) << parent->getTag();
					EXPECT_GE(rect.y - width, clip.y) << parent->getTag();
					EXPECT_LE(rect.x + rect.z + width, clip.x + clip.z) << parent->getTag();
					EXPECT_LE(rect.y + rect.w + width, clip.y + clip.w) << parent->getTag();
				}
			}
		};
	}

	class PanelLayout :
		public WholePanel {};

	class PanelFocus :
		public WholePanel {};

	TEST_F(PanelLayout, RingsAreNotCut) {
		showWholeActor(400.F);
		for (auto next = advancedFrom(0uz); next.second != nullptr; next = advancedFrom(next.first + 1uz)) {
			next.second->expand();
		}
		settle();

		const auto box = controller->getView().container.lock();
		ASSERT_NE(box, nullptr);
		/* Those of the sections, which draw a ring; the header is covered below. */
		const auto all = focusablesOf(box);
		ASSERT_FALSE(all.empty());
		expectUncut(all.front(), true);

		box->invokeOnWheel(WheelEvent { math::ivec2 { 5, 200 }, math::vec2 { 0.F, -100000.F } });
		settle();
		expectUncut(all.back(), true);
	}

	TEST_F(PanelLayout, RingsOfTheHeaderAreNotCut) {
		const auto actor = spawnHeaderActor();
		showLockedHeader(actor, 400.F);
		const auto buttons = headButtons();
		ASSERT_EQ(buttons.size(), 3uz);
		const auto chips = shownChips();
		ASSERT_GE(chips.size(), 3uz);

		/* These draw a border on focus, so the ring may have no width. */
		expectUncut(buttons[1], false);
		expectUncut(chips.front(), false);
		expectUncut(chips.back(), false);
	}

	TEST_F(PanelLayout, SearchRowSitsBelowTheChips) {
		showThemed();
		const auto unselected = allOf<uikit::SearchField>(controller->getView().main);
		ASSERT_EQ(unselected.size(), 1uz);

		showWholeActor(400.F);
		const auto fields = allOf<uikit::SearchField>(controller->getView().main);
		ASSERT_EQ(fields, unselected);
		const auto box = controller->getView().container.lock();
		ASSERT_NE(box, nullptr);
		const auto chips = shownChips();
		ASSERT_FALSE(chips.empty());

		const auto& t = eui::editorTokens;
		const auto rects = rectsOf({ ringedOf(fields[0]), controller->getView().main, box, chips.back() });
		EXPECT_FLOAT_EQ(rects[0].w, t.size.control);
		EXPECT_FLOAT_EQ(rects[0].x, rects[1].x + t.size.headPadX);
		EXPECT_FLOAT_EQ(rects[0].x + rects[0].z, rects[1].x + rects[1].z - t.size.headPadX);
		EXPECT_GE(rects[0].y, rects[3].y + rects[3].w);
		EXPECT_FLOAT_EQ(rects[2].y, rects[0].y + rects[0].w + t.size.searchPadBottom);

		const auto top = rectsOf({ sections()[0] })[0].y;
		box->invokeOnWheel(WheelEvent { math::ivec2 { 5, 200 }, math::vec2 { 0.F, -100000.F } });
		settle();
		ASSERT_LT(rectsOf({ sections()[0] })[0].y, top);
		EXPECT_EQ(rectsOf({ ringedOf(fields[0]) })[0].y, rects[0].y);
	}

	TEST_F(PanelLayout, SectionsKeepTheirPlaces) {
		showWholeActor(400.F);
		const auto box = controller->getView().container.lock();
		ASSERT_NE(box, nullptr);
		const auto body = childOf(box, 0uz);
		ASSERT_EQ(body->children()->size(), 2uz);
		const auto message = Cast<uikit::Text>(childOf(body, 1uz));
		ASSERT_NE(message, nullptr);
		EXPECT_EQ(message->getText(), "No property matches.");
		EXPECT_EQ(message->getLayoutState().layoutSize.y, 0.F);

		const auto all = sections();
		ASSERT_GT(all.size(), 1uz);
		auto sum = 0.F;
		for (const auto& section : all) {
			sum += section->getLayoutState().layoutSize.y;
		}
		EXPECT_FLOAT_EQ(body->getLayoutState().layoutSize.y, sum);
		/* Not pressed into the box, or it would not scroll. */
		EXPECT_GT(sum, box->getLayoutState().layoutSize.y);
	}

	TEST_F(PanelLayout, RingOfTheSearchFieldIsNotCut) {
		showWholeActor(400.F);
		const auto fields = allOf<uikit::SearchField>(controller->getView().main);
		ASSERT_EQ(fields.size(), 1uz);
		expectUncut(fields[0], true);
	}

	TEST_F(PropertyPanel, EscapeClearsThenLeaves) {
		showThemed();
		const auto& manager = WindowManager::get();
		manager->registerWindow(host->window);

		const auto fields = allOf<uikit::SearchField>(controller->getView().main);
		EXPECT_EQ(fields.size(), 1uz);
		if (fields.size() == 1uz) {
			const auto& field = fields[0];
			const auto escape = engine::input::event::KeyboardEvent { engine::input::key::escape, true, 0u };
			manager->focus(host->window, field);
			::hg::discard = manager->route(
				host->window,
				engine::input::event::TextInputEvent { String { "ab" }, false }
			);
			EXPECT_EQ(field->edit().text(), "ab");

			manager->route(host->window, escape);
			EXPECT_EQ(field->edit().text(), "");
			EXPECT_EQ(host->window->getFocusTarget(), field);

			manager->route(host->window, escape);
			EXPECT_NE(host->window->getFocusTarget(), field);
		}

		manager->unregisterWindow(host->window.get());
	}

	TEST_F(PanelLayout, HeaderMovesNothing) {
		const auto actor = spawnHeaderActor();
		showLockedHeader(actor, 3000.F);
		const auto parts = headerParts();
		ASSERT_FALSE(parts.empty());
		auto before = std::vector<math::vec4> {};
		for (const auto& [name, widget] : parts) {
			before.push_back(rectsOf({ widget })[0]);
		}

		const auto expectUnmoved = [&](const std::string_view after_) {
			for (auto i = 0uz; i < parts.size(); ++i) {
				const auto rect = rectsOf({ parts[i].second })[0];
				EXPECT_EQ(rect.x, before[i].x) << parts[i].first << " x after " << after_;
				EXPECT_EQ(rect.y, before[i].y) << parts[i].first << " y after " << after_;
				EXPECT_EQ(rect.z, before[i].z) << parts[i].first << " width after " << after_;
				EXPECT_EQ(rect.w, before[i].w) << parts[i].first << " height after " << after_;
			}
		};

		const auto& manager = WindowManager::get();
		for (const auto& [name, widget] : parts) {
			const auto at = middleOf(widget);
			manager->route(
				host->window,
				engine::input::event::MouseMoveEvent {
					math::fvec2 { static_cast<f32>(at.x), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 0u, 0u
				}
			);
			settle();
			/* The text of the lock bar takes no pointer, the bar does. */
			const auto hovered = widgetsOf(name == "lock bar text" ? widget->parent() : widget);
			EXPECT_TRUE(std::ranges::any_of(hovered, [](const auto& it_) { return it_->state().isHover(); })) << name;
			expectUnmoved("hover of " + name);

			if (widget->isFocusable()) {
				manager->focus(host->window, widget);
				settle();
				EXPECT_EQ(host->window->getFocusTarget(), widget) << name;
				expectUnmoved("focus of " + name);
			}
		}

		const auto chip = shownChips()[2];
		pressAt(*host, middleOf(chip));
		host->tick(std::chrono::milliseconds { 250 });
		settle();
		ASSERT_TRUE(static_cast<bool>(chip->styleStates() & InteractiveStateFlagBits::eSelected));
		expectUnmoved("a chip click");
	}

	TEST_F(PanelLayout, SteadyHeaderAllocatesNothing) {
		#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
		#endif

		const auto actor = spawnHeaderActor();
		showLockedHeader(actor, 1200.F);
		ASSERT_FALSE(headerParts().empty());
		for (auto i = 0; i < 4; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}

		const auto before = allocations();
		for (auto i = 0; i < 20; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}

		EXPECT_EQ(allocations() - before, 0u);
	}

	TEST_F(PanelLayout, HoverAndFocusMoveNothing) {
		showWholeActor(3000.F);
		for (auto next = advancedFrom(0uz); next.second != nullptr; next = advancedFrom(next.first + 1uz)) {
			next.second->expand();
		}
		settle();

		const auto& manager = WindowManager::get();
		const auto rows = rowsOf(controller->getView().main);
		ASSERT_GT(rows.size(), 10uz);
		auto widgets = widgetsOf(controller->getView().main);
		/* The stand-in for empty content is one widget shared by all, so its place says nothing. */
		std::erase_if(widgets, [](const auto& it_) {
			return it_ == NullWidget::instance();
		});
		const auto before = rectsOf(widgets);

		for (const auto& row : rows) {
			const auto at = middleOf(row);
			manager->route(
				host->window,
				engine::input::event::MouseMoveEvent {
					math::fvec2 { static_cast<f32>(at.x), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 0u, 0u
				}
			);
			settle();
			EXPECT_TRUE(std::ranges::any_of(widgetsOf(row), [](const auto& it_) { return it_->state().isHover(); }));
			EXPECT_EQ(rectsOf(widgets), before) << "hover";

			const auto inside = focusablesOf(row);
			ASSERT_FALSE(inside.empty());
			for (const auto& focusable : inside) {
				manager->focus(host->window, focusable);
				settle();
				ASSERT_EQ(host->window->getFocusTarget(), focusable);
				EXPECT_EQ(rectsOf(widgets), before) << "focus";
			}
		}
	}

	TEST_F(PanelLayout, SpacingFollowsTheKit) {
		showWholeActor(3000.F);
		for (auto next = advancedFrom(0uz); next.second != nullptr; next = advancedFrom(next.first + 1uz)) {
			next.second->expand();
		}
		settle();

		const auto& size = eui::editorTokens.size;
		/* The mesh has no materials here, so the gap of their list is read from it. */
		const auto all = sections();
		const auto mesh = std::ranges::find_if(all, [](const auto& it_) { return inputOf(it_, "Mesh") != nullptr; });
		ASSERT_NE(mesh, all.end());
		const auto slots = Cast<uikit::VerticalLayout>(childOf(childOf(childOf(*mesh, 1), 0), 1));
		ASSERT_NE(slots, nullptr);
		EXPECT_EQ(slots->get<attr::FlexLayout::rowGap>(), size.rowGap);

		const auto panel = rectsOf({ controller->getView().main })[0];
		for (const auto& section : sections()) {
			const auto outer = rectsOf({ section })[0];
			const auto head = rectsOf({ ringedOf(childOf(section, 0)) })[0];
			EXPECT_EQ(head.y - outer.y, size.sectionMarginTop);

			const auto rows = rowsOf(childOf(section, 1));
			const auto rects = rectsOf(rows);
			for (auto i = 0uz; i < rows.size(); ++i) {
				if (Cast<uikit::FieldRow>(rows[i]) == nullptr) {
					continue;
				}

				const auto label = childOf(rows[i], 1);
				EXPECT_EQ(rectsOf({ label })[0].x - panel.x, size.fieldRowPadX);
				if (i > 0uz && Cast<uikit::FieldRow>(rows[i - 1uz]) != nullptr) {
					EXPECT_EQ(rects[i].y - rects[i - 1uz].y - rects[i - 1uz].w, size.rowGap) << "row " << i;
				}
			}
		}

		/* Between the sections and before an Advanced fold nothing adds to the margins. */
		for (auto i = 1uz; i < all.size(); ++i) {
			const auto last = rectsOf({ all[i - 1uz] })[0];
			const auto head = rectsOf({ ringedOf(childOf(all[i], 0)) })[0];
			EXPECT_EQ(head.y - last.y - last.w, size.sectionMarginTop) << "section " << i;
		}
		for (auto next = advancedFrom(0uz); next.second != nullptr; next = advancedFrom(next.first + 1uz)) {
			const auto rows = rectsOf({ childOf(childOf(all[next.first], 1), 0) })[0];
			const auto head = rectsOf({ ringedOf(childOf(next.second, 0)) })[0];
			EXPECT_EQ(head.y - rows.y - rows.w, size.advancedMarginTop) << "section " << next.first;
		}
	}

	TEST_F(PanelFocus, TabFollowsReadingOrder) {
		/* Tall enough that nothing scrolls, so positions compare across steps. */
		showWholeActor(3000.F);
		const auto all = sections();
		const auto [opened, openFold] = advancedFrom(0uz);
		const auto [shut, shutFold] = advancedFrom(opened + 1uz);
		ASSERT_NE(openFold, nullptr);
		ASSERT_NE(shutFold, nullptr);
		openFold->expand();
		const auto mesh = std::ranges::find_if(all, [](const auto& it_) { return inputOf(it_, "Mesh") != nullptr; });
		ASSERT_NE(mesh, all.end());
		const auto box = std::ranges::find_if(all, [](const auto& it_) { return inputOf(it_, "Extent") != nullptr; });
		ASSERT_NE(box, all.end());
		const auto closed = Cast<eui::Collapse>(*box);
		closed->collapse();
		settle();

		const auto expected = focusables();
		ASSERT_FALSE(expected.empty());
		const auto& manager = WindowManager::get();
		manager->focus(host->window, expected.front());

		auto visited = std::vector<sptr<Widget>> {};
		do {
			visited.emplace_back(host->window->getFocusTarget());
			manager->route(host->window, engine::input::event::KeyboardEvent { '\t', true, 0u });
			settle();
		} while (host->window->getFocusTarget() != expected.front() && visited.size() <= expected.size());

		EXPECT_EQ(visited, expected);

		/* Top to bottom, within a line left to right. */
		const auto rects = rectsOf(visited);
		for (auto i = 1uz; i < rects.size(); ++i) {
			const auto& last = rects[i - 1uz];
			const auto& next = rects[i];
			const auto below = next.y >= last.y + last.w;
			const auto beside = next.y < last.y + last.w && next.x >= last.x + last.z;
			EXPECT_TRUE(below || beside) << "step " << i << " " << visited[i]->getTag();
		}

		const auto reached = [&](ref<const sptr<Widget>> widget_) {
			return std::ranges::find(visited, widget_) != visited.end();
		};

		const auto position = Cast<uikit::InputVec>(inputOf(all[0], "Position"));
		ASSERT_NE(position, nullptr);
		const auto x = std::ranges::find(visited, sptr<Widget> { position->axis(0u) });
		ASSERT_GE(std::distance(x, visited.end()), 3);
		EXPECT_EQ(x[1], sptr<Widget> { position->axis(1u) });
		EXPECT_EQ(x[2], sptr<Widget> { position->axis(2u) });

		/* Open Advanced is reached, closed Advanced and closed section are not. */
		const auto inOpen = childOf(openFold, 1);
		const auto inShut = childOf(shutFold, 1);
		const auto inClosed = childOf(closed, 1);
		const auto holds = [](ref<const sptr<Widget>> root_, sptr<Widget> widget_) {
			for (; widget_ != nullptr; widget_ = widget_->parent()) {
				if (widget_ == root_) {
					return true;
				}
			}
			return false;
		};
		EXPECT_TRUE(std::ranges::any_of(visited, [&](const auto& it_) { return holds(inOpen, it_); }));
		EXPECT_TRUE(std::ranges::none_of(visited, [&](const auto& it_) { return holds(inShut, it_); }));
		EXPECT_TRUE(std::ranges::none_of(visited, [&](const auto& it_) { return holds(inClosed, it_); }));
		EXPECT_TRUE(reached(childOf(closed, 0)));

		const auto readOnly = std::ranges::find_if(visited, [](const auto& it_) {
			const auto text = Cast<uikit::InputText>(it_);
			return text != nullptr && text->isReadOnly();
		});
		EXPECT_NE(readOnly, visited.end());

		/* Read only numbers take the focus too, so their value can be copied. */
		const auto aspect = inputOf(openFold, "Aspect");
		ASSERT_NE(aspect, nullptr);
		EXPECT_TRUE(reached(aspect));
		const auto offset = Cast<uikit::InputVec>(inputOf(openFold, "Offset"));
		ASSERT_NE(offset, nullptr);
		EXPECT_TRUE(reached(offset->axis(0u)));

		/* One of each kind by name: the walk and the expected list would drop a field together. */
		const auto heldBy = [&](ref<const sptr<Widget>> root_) {
			return std::ranges::any_of(visited, [&](const auto& it_) { return holds(root_, it_); });
		};
		const auto fov = Cast<uikit::SliderField>(inputOf(all[opened], "Field of View"));
		ASSERT_NE(fov, nullptr);
		EXPECT_TRUE(heldBy(fov->number())) << "number";
		EXPECT_TRUE(heldBy(fov->slider())) << "handle";
		EXPECT_TRUE(heldBy(inputOf(all[opened], "Projection"))) << "segments";
		EXPECT_TRUE(heldBy(inputOf(openFold, "Ratio Lock"))) << "checkbox";
		EXPECT_TRUE(heldBy(inputOf(*mesh, "Mesh"))) << "dropdown";
		EXPECT_TRUE(reached(childOf(all[opened], 0))) << "section header";
		EXPECT_TRUE(reached(childOf(openFold, 0))) << "Advanced header";
	}

	TEST_F(PanelFocus, TabSkipsHiddenRows) {
		showWholeActor(3000.F);
		const auto fields = allOf<uikit::SearchField>(controller->getView().main);
		ASSERT_EQ(fields.size(), 1uz);
		fields[0]->onSearch("scale");
		for (auto i = 0; i < 3; ++i) {
			settle();
		}

		const auto all = sections();
		const auto first = std::ranges::find_if(all, [](const auto& it_) { return it_->state().isVisible(); });
		ASSERT_NE(first, all.end());
		/* Global Transform comes first and has no hit. */
		ASSERT_NE(first, all.begin());
		const auto scale = Cast<uikit::InputVec>(inputOf(*first, "Scale"));
		ASSERT_NE(scale, nullptr);

		const auto& manager = WindowManager::get();
		manager->focus(host->window, fields[0]);
		const auto tab = [&] {
			manager->route(host->window, engine::input::event::KeyboardEvent { '\t', true, 0u });
			settle();
			return host->window->getFocusTarget();
		};

		EXPECT_EQ(tab(), childOf(*first, 0));
		EXPECT_EQ(tab(), sptr<Widget> { scale->axis(0u) });
	}

	/* Without a font marks and totals are 0 wide, so this shows rows and folds only. */
	TEST_F(PanelLayout, HighlightMovesNothing) {
		const auto actor = spawnActor<HierarchyComponent>();
		auto* const component = componentsOf(actor)[0];
		auto transform = component->getLocalTransform();
		transform.scale().setX(10.F);
		component->setLocalTransform(transform);
		showWholeActor(3000.F);
		select(actor);

		const auto fields = allOf<uikit::SearchField>(controller->getView().main);
		ASSERT_EQ(fields.size(), 1uz);
		const auto rows = rowsOf(controller->getView().main);
		auto widgets = widgetsOf(controller->getView().main);
		/* The stand-in for empty content is one widget shared by all, so its place says nothing. */
		std::erase_if(widgets, [](const auto& it_) { return it_ == NullWidget::instance(); });
		const auto before = rectsOf(widgets);

		/* Every row has a value with a 0. */
		fields[0]->onSearch("0");
		for (auto i = 0; i < 3; ++i) {
			settle();
		}

		ASSERT_EQ(rowsOf(controller->getView().main), rows);
		const auto label = findText(controller->getView().main, "Scale");
		ASSERT_NE(label, nullptr);
		const auto scaleLabel = Cast<uikit::Text>(label);
		ASSERT_NE(scaleLabel, nullptr);
		ASSERT_EQ(StringView { scaleLabel->highlighted() }, "0");
		EXPECT_EQ(rectsOf(widgets), before);
	}

	TEST_F(PanelFocus, TabReachesTheHeaderInReadingOrder) {
		const auto actor = spawnHeaderActor();
		showLockedHeader(actor, 3000.F);
		const auto buttons = headButtons();
		ASSERT_EQ(buttons.size(), 3uz);
		const auto shown = shownChips();
		/* The actor, some of the twelve components and "+N". */
		ASSERT_GT(shown.size(), 2uz);
		ASSERT_LT(shown.size(), 14uz);
		ASSERT_EQ(chipsOf(controller->getView().main).size(), 14uz);

		auto expected = std::vector<sptr<Widget>> { buttons[1], buttons[2] };
		expected.append_range(shown);
		expected.append_range(allOf<uikit::SearchField>(controller->getView().main));
		const auto header = expected.size();
		expected.append_range(focusablesOf(controller->getView().container.lock()));
		ASSERT_GT(expected.size(), header);
		EXPECT_EQ(expected[header], childOf(sections()[0], 0));

		const auto& manager = WindowManager::get();
		manager->focus(host->window, expected.front());
		auto visited = std::vector<sptr<Widget>> {};
		do {
			visited.emplace_back(host->window->getFocusTarget());
			manager->route(host->window, engine::input::event::KeyboardEvent { '\t', true, 0u });
			settle();
		} while (host->window->getFocusTarget() != expected.front() && visited.size() <= expected.size());

		EXPECT_EQ(visited, expected);

		const auto rects = rectsOf(expected);
		for (auto i = 1uz; i <= header; ++i) {
			const auto& last = rects[i - 1uz];
			const auto& next = rects[i];
			const auto below = next.y >= last.y + last.w;
			const auto beside = next.y < last.y + last.w && next.x >= last.x + last.z;
			EXPECT_TRUE(below || beside) << "step " << i << " " << expected[i]->getTag();
		}
	}

	TEST_F(PropertyPanel, OutlivesItsController) {
		const auto actor = spawnHeaderActor();
		const auto other = spawnActor<HierarchyComponent>();
		const auto component = componentsOf(actor)[0];
		auto transform = component->getLocalTransform();
		transform.scale().setX(2.F);
		component->setLocalTransform(transform);

		const auto settle = [&]() {
			host->tick(std::chrono::milliseconds { 300 });
			host->tick();
			host->tick();
			host->reflow();
		};
		const auto press = [&](ref<const sptr<Widget>> widget_) {
			ASSERT_NE(widget_, nullptr);
			host->reflow();
			pressAt(*host, middleOf(widget_));
			settle();
		};
		const auto& manager = WindowManager::get();

		{
			showLockedHeader(actor, 1200.F);
			const auto view = controller->getView().main;
			const auto buttons = headButtons();
			ASSERT_EQ(buttons.size(), 3uz);
			const auto chips = chipsOf(view);
			const auto name = textOf(view, Names::propertyHeadName);
			const auto isOn = [](ref<const sptr<Widget>> widget_) {
				return static_cast<bool>(widget_->styleStates() & InteractiveStateFlagBits::eSelected);
			};
			ASSERT_TRUE(isOn(buttons[1]));
			ASSERT_FALSE(isOn(chips[2]));

			/* While the controller lives both clicks hit. */
			press(buttons[1]);
			ASSERT_FALSE(isOn(buttons[1]));
			press(chips[2]);
			ASSERT_TRUE(isOn(chips[2]));
			press(chips[0]);
			ASSERT_FALSE(isOn(chips[2]));
			const auto unlockedName = std::string { name->getText() };

			controller.reset();

			for (const auto& widget : { sptr<Widget> { buttons[1] }, sptr<Widget> { chips[2] } }) {
				const auto at = middleOf(widget);
				manager->route(
					host->window,
					engine::input::event::MouseMoveEvent {
						math::fvec2 { static_cast<f32>(at.x), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 0u, 0u
					}
				);
				press(widget);
			}
			model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { other.get() }));
			for (auto i = 0; i < 4; ++i) {
				host->tick(std::chrono::milliseconds { 250 });
			}

			/* Unlocked, so a living model would follow the selection. */
			EXPECT_FALSE(isOn(buttons[1]));
			EXPECT_FALSE(isOn(chips[2]));
			EXPECT_EQ(std::string_view { name->getText() }, std::string_view { unlockedName });
			manager->unregisterWindow(host->window.get());
		}

		/* Menu and dialog are covered by ClosingThePanelClosesMenuAndDialog, the tree is not. */
		controller = eui::makeProperty({ .editorUiModel = model, .service = properties });
		showLockedHeader(actor, 1200.F);
		press(chipsOf(controller->getView().main).back());
		EXPECT_TRUE(manager->hasOpenPopup(host->window.get()));

		controller.reset();
		settle();

		EXPECT_FALSE(manager->hasOpenPopup(host->window.get()));
		EXPECT_EQ(component->getLocalTransform().scale().x, 2.F);
	}

	namespace {
		std::vector<ptr<HierarchyComponent>> componentsOf(ref<const VolatileActor<>> actor_) {
			auto components = std::vector<ptr<HierarchyComponent>> {};
			::hg::CopyTo(actor_->getComponents(), std::back_inserter(components));
			std::ranges::sort(components, {}, [](const auto* const component_) { return component_->serial(); });
			return components;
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

		std::vector<sptr<Widget>> widgetsOf(ref<const sptr<Widget>> root_) {
			auto result = std::vector<sptr<Widget>> { root_ };
			if (const auto children = root_->children(); children != nullptr) {
				for (const auto& child : *children) {
					result.append_range(widgetsOf(child));
				}
			}
			return result;
		}

		std::vector<sptr<Widget>> focusablesOf(ref<const sptr<Widget>> root_) {
			auto result = std::vector<sptr<Widget>> {};
			if (not root_->state().isVisible()) {
				return result;
			}

			if (root_->isFocusable()) {
				result.emplace_back(root_);
			}

			for (const auto& child : *root_->children()) {
				result.append_range(focusablesOf(child));
			}
			return result;
		}

		std::vector<sptr<Widget>> rowsOf(ref<const sptr<Widget>> root_) {
			auto result = std::vector<sptr<Widget>> {};
			if (not root_->state().isVisible()) {
				return result;
			}

			if (Cast<uikit::FieldRow>(root_) != nullptr || Cast<eui::FoldHeader>(root_) != nullptr) {
				result.emplace_back(root_);
			}

			for (const auto& child : *root_->children()) {
				result.append_range(rowsOf(child));
			}
			return result;
		}

		std::vector<math::vec4> rectsOf(ref<const std::vector<sptr<Widget>>> widgets_) {
			auto result = std::vector<math::vec4> {};
			for (const auto& widget : widgets_) {
				const auto& layout = widget->getLayoutState();
				result.emplace_back(
					layout.layoutOffset.x, layout.layoutOffset.y,
					layout.layoutSize.x, layout.layoutSize.y
				);
			}
			return result;
		}

		sptr<Widget> ringedOf(ref<const sptr<Widget>> target_) {
			if (Cast<eui::FoldHeader>(target_) != nullptr) {
				return surfaceOf(target_, Names::foldSurface);
			}

			/* The ring is drawn around the outermost surface, inside the room of its host. */
			if (Cast<uikit::Surface>(target_) != nullptr) {
				return target_;
			}

			if (const auto children = target_->children(); children != nullptr) {
				for (const auto& child : *children) {
					if (auto hit = ringedOf(child)) {
						return hit;
					}
				}
			}
			return nullptr;
		}

		sptr<Widget> emptyView(ref<const eui::service::PropertyContext>) {
			return eui::service::makeRows();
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
