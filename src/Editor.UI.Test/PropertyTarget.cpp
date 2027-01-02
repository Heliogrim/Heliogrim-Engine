#include "pch.h"

/**/

#include <Editor.UI.Service/Property/Init/AxisValues.hpp>
#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Common/Functional/FnRef.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Input;
import Engine.Physics.Components;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;
using hg::editor::ui::service::bindField;
using hg::editor::ui::service::keyOf;

namespace service = ::hg::editor::ui::service;

namespace hg::test {
	static_assert(service::ThreeAxes<math::fvec3>);
	static_assert(not service::ThreeAxes<math::fvec2>);
	static_assert(not service::ThreeAxes<math::fvec4>);

	namespace {
		/* The axis inputs of a transform section: position, rotation and, for a component, scale. */
		struct TransformSection {
			sptr<Widget> widget;
			std::vector<sptr<uikit::InputFloat>> inputs;
		};

		/* The asset module for the lifetime of a test, for what reads the assets of the engine. */
		struct AssetModule {
			explicit AssetModule(ref<HeliogrimApi::test_engine::SpawnEngine> engine_) :
				modules(engine_.getModules()),
				assets(engine_) {
				assets.setup();
				modules.addCoreModule(assets, engine::core::AssetsDepKey);
			}

			~AssetModule() {
				modules.removeCoreModule(assets);
			}

			ref<engine::core::Modules> modules;
			engine::Assets assets;

			[[nodiscard]] AssetGuid addMaterial(const std::string_view name_) {
				const auto guid = generate_asset_guid();
				const auto name = StringView { name_.data(), name_.size() };
				auto concrete = Arci<assets::GraphicsMaterial>::create(
					AssetGuid { guid },
					StringView { name },
					assets::AssetReferenceUrl { engine::storage::ArchiveUrl {} },
					assets::AssetUrl { assets::AssetPath { "test" }, assets::AssetName { name } },
					AssetGuid {}
				);
				EXPECT_TRUE(
					assets.getRegistry()->insert(
						assets::system::AssetDescriptor { concrete->arci_from_this<assets::Asset>() }
					)
				);
				return guid;
			}
		};

		[[nodiscard]] ActorPair<PointLightComponent> spawnLit();

		[[nodiscard]] sptr<service::PropertyTarget> targetOf(ref<Signal<acs::ComponentKey>> key_);

		[[nodiscard]] sptr<Widget> buildView(
			const StringView debugName_,
			service::Property::selector_fn_arg subject_,
			ref<const sptr<service::PropertyTarget>> target_,
			const bool advanced_ = false,
			ref<const sptr<uikit::TooltipService>> tooltips_ = nullptr
		);

		/* Moves the mouse to the centre of the control and waits long enough for a tooltip */
		void hover(
			ref<FieldHost> host_,
			ref<EventRouter> router_,
			ref<uikit::TooltipService> tooltips_,
			ref<const sptr<Widget>> input_
		);

		/* Hovers the control and expects its tooltip to carry the reason */
		void expectReason(
			ref<FieldHost> host_,
			ref<EventRouter> router_,
			ref<uikit::TooltipService> tooltips_,
			ref<const sptr<Widget>> input_,
			std::string_view reason_
		);

		[[nodiscard]] TransformSection buildSection(
			const StringView debugName_,
			service::Property::selector_fn_arg subject_,
			ref<const sptr<service::PropertyTarget>> target_
		);

		/* Position, rotation, scale; three axes each. */
		[[nodiscard]] std::array<f64, 9> transformOf(ref<HierarchyComponent> component_);

		void setTransform(ref<HierarchyComponent> component_, const f32 base_);

		void expectShown(ref<const TransformSection> section_, ref<HierarchyComponent> component_);

		/* A row or a grid is a label and then its inputs. */
		/* The material rows of the static geometry section. */
		[[nodiscard]] sptr<Widget> materialRows(ref<const sptr<Widget>> view_);

		constexpr auto degreesOf = [](const f64 radians_) { return radians_ * (180. / std::numbers::pi_v<f64>); };

		constexpr auto radiansOf = [](const f64 degrees_) {
			return static_cast<f32>(degrees_ * (std::numbers::pi_v<f64> / 180.));
		};

		constexpr auto readDistance = [](ref<const PointLightComponent> light_) -> f64 {
			return static_cast<f64>(light_.getDistanceLimit());
		};

		constexpr auto writeDistance = [](ref<PointLightComponent> light_, const f64 value_) {
			light_.setDistanceLimit(static_cast<f32>(value_));
		};
	}

	class PropertyTarget : public ::testing::Test {
	protected:
		inline static uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}
	};

	TEST_F(PropertyTarget, ResolvesActorAndComponent) {
		auto& registry = *ActorModule::get()->getRegistry();

		auto created = CreateActor();
		auto* const root = &created->addComponent<HierarchyComponent>().value();
		auto* const child = &created->addComponent<HierarchyComponent>().value();
		auto* const light = &created->addComponent<PointLightComponent>().value();
		auto actor = VolatileActor<> { registry.moveActor(created.release(), registry.acquireDomain()) };

		const auto handle = registry.handleOf(*actor);
		ASSERT_NE(handle.domain(), acs::volatileDomain);
		EXPECT_EQ(registry.resolve(handle), actor.get());

		const auto keyOfComponent = [&handle](const auto* component_) {
			return acs::ComponentKey { handle.uid(), handle.location(), component_->serial() };
		};
		const auto rootKey = keyOfComponent(root);
		const auto childKey = keyOfComponent(child);
		const auto lightKey = keyOfComponent(light);
		const auto hierarchyType = refl::query_type_id<HierarchyComponent>::result {}();

		EXPECT_EQ(registry.resolveComponent(rootKey, hierarchyType), root);
		EXPECT_EQ(registry.resolveComponent(childKey, hierarchyType), child);
		EXPECT_EQ(registry.resolveComponent(lightKey, refl::query_type_id<PointLightComponent>::result {}()), light);

		actor.reset();

		EXPECT_EQ(registry.resolve(handle), nullptr);
		EXPECT_EQ(registry.resolveComponent(childKey, hierarchyType), nullptr);
		EXPECT_EQ(registry.resolveComponent(lightKey, refl::query_type_id<PointLightComponent>::result {}()), nullptr);
	}

	TEST_F(PropertyTarget, DistinguishesTwoComponentsOfOneType) {
		auto lit = spawnLit();
		auto first = Signal<acs::ComponentKey> { keyOf(lit.first) };
		auto second = Signal<acs::ComponentKey> { keyOf(lit.second) };

		EXPECT_EQ(targetOf(first)->resolve<PointLightComponent>(), lit.first);
		EXPECT_EQ(targetOf(second)->resolve<PointLightComponent>(), lit.second);
		EXPECT_FALSE(service::sameSubject(keyOf(lit.first), keyOf(lit.second)));
	}

	TEST_F(PropertyTarget, WrongTypeIsNoSubject) {
		auto lit = spawnLit();
		auto light = Signal<acs::ComponentKey> { keyOf(lit.first) };
		auto actor = Signal<acs::ComponentKey> { keyOf(lit.actor.get()) };

		EXPECT_EQ(targetOf(light)->resolve<CameraComponent>(), nullptr);
		EXPECT_EQ(targetOf(light)->resolve<Actor>(), nullptr);
		EXPECT_EQ(targetOf(actor)->resolve<PointLightComponent>(), nullptr);
		EXPECT_EQ(targetOf(actor)->resolve<Actor>(), lit.actor.get());
	}

	TEST_F(PropertyTarget, DestroyedActorIsNoSubject) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto target = targetOf(key);
		const auto input = uikit::makeInputFloat();
		bindField<PointLightComponent>(*input, target, readDistance, writeDistance);

		FieldHost host;
		host.show(input);
		ASSERT_TRUE(input->isEnabled());
		host.reflow();
		ASSERT_FALSE(input->valueText()->getText().empty());

		const auto madeFor = keyOf(lit.first);
		lit.actor.reset();
		host.tick(std::chrono::seconds { 1 });

		EXPECT_FALSE(input->isEnabled());
		host.reflow();
		EXPECT_TRUE(input->valueText()->getText().empty());

		auto written = false;
		EXPECT_FALSE(target->edit<PointLightComponent>(madeFor, [&](ref<PointLightComponent>) { written = true; }));
		EXPECT_FALSE(written);
	}

	TEST_F(PropertyTarget, NewKeyIsReadAtTheNextTick) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto target = targetOf(key);
		const auto input = uikit::makeInputFloat();
		bindSlot<attr::InputData::value>(*input, target->read<PointLightComponent>(readDistance));

		FieldHost host;
		host.show(input);
		ASSERT_EQ(input->value(), 1.0);

		key.set(keyOf(lit.second));
		host.tick();

		EXPECT_EQ(input->value(), 2.0);
	}

	TEST_F(PropertyTarget, EditGoesToTheCurrentKey) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto input = uikit::makeInputFloat();
		bindField<PointLightComponent>(*input, targetOf(key), readDistance, writeDistance);

		FieldHost host;
		host.show(input);
		key.set(keyOf(lit.second));
		host.tick();
		type(*input, "5");

		EXPECT_EQ(lit.first->getDistanceLimit(), 1.F);
		EXPECT_EQ(lit.second->getDistanceLimit(), 5.F);
	}

	TEST_F(PropertyTarget, EditAfterRetargetIsDropped) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto input = uikit::makeInputFloat();
		bindField<PointLightComponent>(*input, targetOf(key), readDistance, writeDistance);

		FieldHost host;
		host.show(input);
		input->setEditText("5");
		key.set(keyOf(lit.second));
		host.tick();
		input->updateValueAndValidity(true, true);

		EXPECT_EQ(lit.first->getDistanceLimit(), 1.F);
		EXPECT_EQ(lit.second->getDistanceLimit(), 2.F);
	}

	TEST_F(PropertyTarget, EditSurvivesADomainMove) {
		auto& registry = *ActorModule::get()->getRegistry();
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto input = uikit::makeInputFloat();
		bindField<PointLightComponent>(*input, targetOf(key), readDistance, writeDistance);

		FieldHost host;
		host.show(input);
		lit.actor = VolatileActor<> { registry.moveActor(lit.actor.release(), registry.acquireDomain()) };
		type(*input, "5");

		const auto* const light = targetOf(key)->resolve<PointLightComponent>();
		ASSERT_NE(light, nullptr);
		EXPECT_EQ(light->getDistanceLimit(), 5.F);
	}

	TEST_F(PropertyTarget, FieldWithoutWriteIsReadOnly) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto input = uikit::makeInputFloat();
		bindField<PointLightComponent>(*input, targetOf(key), readDistance);

		FieldHost host;
		host.show(input);
		EXPECT_EQ(input->value(), 1.0);
		EXPECT_TRUE(input->isEnabled());
		EXPECT_TRUE(input->isReadOnly());
		EXPECT_TRUE(input->styleStates() & InteractiveStateFlagBits::eDisable);

		key.set(acs::ComponentKey {});
		host.tick();
		EXPECT_FALSE(input->isEnabled());
		key.set(keyOf(lit.first));
		host.tick();

		EXPECT_EQ(input->value(), 1.0);
		EXPECT_TRUE(input->isEnabled());
		EXPECT_TRUE(input->isReadOnly());
		EXPECT_TRUE(input->styleStates() & InteractiveStateFlagBits::eDisable);

		input->enable();
		EXPECT_TRUE(input->isReadOnly());
		EXPECT_TRUE(input->styleStates() & InteractiveStateFlagBits::eDisable);
	}

	TEST_F(PropertyTarget, TransformFollowsTheKey) {
		auto lit = spawnLit();
		setTransform(*lit.first, 10.F);
		setTransform(*lit.second, 20.F);
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto section = buildSection("Component :: Transform", nmpt<const HierarchyComponent> { lit.first }, targetOf(key));
		ASSERT_EQ(section.inputs.size(), 9u);

		FieldHost host;
		host.show(section.widget);
		host.reflow();
		expectShown(section, *lit.first);

		key.set(keyOf(lit.second));
		host.tick();
		host.reflow();

		expectShown(section, *lit.second);
	}

	TEST_F(PropertyTarget, TransformWritesToTheCurrentComponent) {
		auto lit = spawnLit();
		setTransform(*lit.first, 10.F);
		setTransform(*lit.second, 20.F);
		const auto untouched = transformOf(*lit.first);
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto section = buildSection("Component :: Transform", nmpt<const HierarchyComponent> { lit.first }, targetOf(key));
		ASSERT_EQ(section.inputs.size(), 9u);

		FieldHost host;
		host.show(section.widget);
		host.reflow();
		key.set(keyOf(lit.second));
		host.tick();
		host.reflow();
		const std::array<StringView, 9> texts { "31", "32", "33", "34", "35", "36", "37", "38", "39" };
		for (size_t i = 0; i < texts.size(); ++i) {
			type(*section.inputs[i], texts[i]);
		}

		EXPECT_EQ(transformOf(*lit.first), untouched);
		const auto pitch = static_cast<f64>(radiansOf(34.));
		const auto yaw = static_cast<f64>(radiansOf(35.));
		const auto roll = static_cast<f64>(radiansOf(36.));
		EXPECT_EQ(transformOf(*lit.second), (std::array<f64, 9> { 31., 32., 33., pitch, yaw, roll, 37., 38., 39. }));
	}

	TEST_F(PropertyTarget, TypedTransformIsATeleport) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto section = buildSection("Component :: Transform", nmpt<const HierarchyComponent> { lit.first }, targetOf(key));
		ASSERT_EQ(section.inputs.size(), 9u);

		FieldHost host;
		host.show(section.widget);
		host.reflow();

		auto& registry = *ActorModule::get()->getRegistry();
		const auto teleported = [&registry](ref<const HierarchyComponent> component_) {
			const auto now = registry.changes().now();
			const auto seen = acs::ChangeNumber { now.value - 1uLL };
			return registry.teleports().teleportedSince(component_, seen, now);
		};

		{
			static_cast<void>(registry.closeChanges());
			setTransform(*lit.second, 20.F);
			const auto initial = transformOf(*lit.first);
			section.inputs[0]->stepBy(true, false);
			const auto stepped = transformOf(*lit.first);
			EXPECT_NE(stepped[0], initial[0]);

			section.inputs[0]->scrubBy(40.F, 0u);
			section.inputs[0]->endScrub(InputChangePhase::eCommit);
			const auto dragged = transformOf(*lit.first);
			EXPECT_NE(dragged[0], stepped[0]);

			section.inputs[0]->scrubBy(40.F, 0u);
			EXPECT_NE(transformOf(*lit.first)[0], dragged[0]);
			section.inputs[0]->endScrub(InputChangePhase::eCancel);
			EXPECT_EQ(transformOf(*lit.first)[0], dragged[0]);

			EXPECT_FALSE(teleported(*lit.first));
			EXPECT_FALSE(teleported(*lit.second));
		}

		{
			type(*section.inputs[0], "7");

			EXPECT_TRUE(teleported(*lit.first));
			EXPECT_FALSE(teleported(*lit.second));
		}

		{
			auto& root = *lit.actor->getRootComponent();
			auto actorKey = Signal<acs::ComponentKey> { keyOf(lit.actor.get()) };
			const auto rootSection =
				buildSection("Actor :: Transform", nmpt<const Actor> { lit.actor.get() }, targetOf(actorKey));
			ASSERT_EQ(rootSection.inputs.size(), 6u);

			FieldHost actorHost;
			actorHost.show(rootSection.widget);
			actorHost.reflow();

			static_cast<void>(registry.closeChanges());
			EXPECT_FALSE(teleported(root));

			type(*rootSection.inputs[0], "9");

			EXPECT_TRUE(teleported(root));
		}
	}

	TEST_F(PropertyTarget, TypedRotationIsATeleport) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto section = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { lit.first },
			targetOf(key)
		);
		ASSERT_EQ(section.inputs.size(), 9u);

		FieldHost host;
		host.show(section.widget);
		host.reflow();

		auto& registry = *ActorModule::get()->getRegistry();
		::hg::discard = registry.closeChanges();
		const auto now = registry.changes().now();
		const auto teleported = [&] {
			return registry.teleports().teleportedSince(*lit.first, acs::ChangeNumber { now.value - 1uLL }, now);
		};

		const auto before = transformOf(*lit.first);
		section.inputs[3]->stepBy(true, false);
		EXPECT_NE(transformOf(*lit.first)[3], before[3]);
		EXPECT_FALSE(teleported());

		type(*section.inputs[3], "30");
		EXPECT_EQ(transformOf(*lit.first)[3], static_cast<f64>(radiansOf(30.)));
		EXPECT_TRUE(teleported());
	}

	/* Through the model, as the panel resets a section, and through the field. */
	TEST_F(PropertyTarget, TransformResetIsATeleport) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto target = targetOf(key);
		const auto section = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { lit.first },
			target
		);
		const auto position = Cast<uikit::InputVec>(inputOf(section.widget, "Position"));
		ASSERT_NE(position, nullptr);

		FieldHost host;
		host.show(section.widget);
		host.reflow();

		auto& registry = *ActorModule::get()->getRegistry();
		const auto initial = transformOf(*lit.first);
		const auto expectTeleport = [&](const u32 axes_, const FnRef<void()> reset_) {
			::hg::discard = registry.closeChanges();
			const auto now = registry.changes().now();
			const auto teleported = [&] {
				return registry.teleports().teleportedSince(*lit.first, acs::ChangeNumber { now.value - 1uLL }, now);
			};

			auto moved = lit.first->getLocalTransform();
			for (auto i = 0u; i < axes_; ++i) {
				service::setAxis(moved.location(), i, 5.);
			}
			lit.first->setLocalTransform(moved);
			host.tick(std::chrono::seconds { 1 });
			host.reflow();
			EXPECT_NE(transformOf(*lit.first), initial);
			EXPECT_FALSE(teleported());

			reset_();
			EXPECT_EQ(transformOf(*lit.first), initial);
			EXPECT_TRUE(teleported());
		};

		const auto resetModel = [&] { EXPECT_EQ(target->resetAll(), 1u); };

		{
			SCOPED_TRACE("model, one axis");
			expectTeleport(1u, resetModel);
		}

		{
			SCOPED_TRACE("model, row");
			expectTeleport(3u, resetModel);
		}

		{
			SCOPED_TRACE("field, one axis");
			expectTeleport(1u, [&] { position->resetAxis(0u); });
		}

		{
			SCOPED_TRACE("field, row");
			expectTeleport(3u, [&] { position->reset(); });
		}
	}

	TEST_F(PropertyTarget, LinkedStepIsNoTeleport) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto section = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { lit.first },
			targetOf(key)
		);
		const auto scale = Cast<uikit::InputVec>(inputOf(section.widget, "Scale"));
		ASSERT_NE(scale, nullptr);

		FieldHost host;
		host.show(section.widget);
		host.reflow();
		scale->setLinked(true);

		auto& registry = *ActorModule::get()->getRegistry();
		::hg::discard = registry.closeChanges();
		const auto now = registry.changes().now();
		const auto teleported = [&] {
			return registry.teleports().teleportedSince(*lit.first, acs::ChangeNumber { now.value - 1uLL }, now);
		};

		const auto before = transformOf(*lit.first);
		scale->axis(0u)->stepBy(true, false);
		EXPECT_NE(transformOf(*lit.first)[7], before[7]);
		EXPECT_FALSE(teleported());

		type(*scale->axis(0u), "3");
		EXPECT_TRUE(teleported());
	}

	TEST_F(PropertyTarget, ActorRotationIsLive) {
		auto lit = spawnLit();
		auto& root = *lit.actor->getRootComponent();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.actor.get()) };
		const auto section = buildSection("Actor :: Transform", nmpt<const Actor> { lit.actor.get() }, targetOf(key));
		ASSERT_EQ(section.inputs.size(), 6u);

		FieldHost host;
		host.show(section.widget);
		host.reflow();
		ASSERT_EQ(section.inputs[3]->value(), 0.0);

		auto next = root.getLocalTransform();
		next.rotator().setPitch(4.F);
		next.rotator().setYaw(5.F);
		next.rotator().setRoll(6.F);
		next.location().setX(1.F);
		next.location().setY(2.F);
		next.location().setZ(3.F);
		root.setLocalTransform(next);
		host.tick(std::chrono::seconds { 1 });
		host.reflow();

		EXPECT_EQ(section.inputs[0]->value(), 1.0);
		EXPECT_EQ(section.inputs[1]->value(), 2.0);
		EXPECT_EQ(section.inputs[2]->value(), 3.0);

		/* A root has no parent, so its universe and local rotation are equal. */
		const auto rotation = root.getUniverseRotator().euler();
		EXPECT_EQ(section.inputs[3]->value(), degreesOf(static_cast<f64>(rotation.x)));
		EXPECT_EQ(section.inputs[4]->value(), degreesOf(static_cast<f64>(rotation.y)));
		EXPECT_EQ(section.inputs[5]->value(), degreesOf(static_cast<f64>(rotation.z)));
		EXPECT_FALSE(section.inputs[3]->isEditable());

		type(*section.inputs[0], "7");
		type(*section.inputs[1], "8");
		type(*section.inputs[2], "9");
		const auto location = root.getLocalTransform().location().into();
		EXPECT_EQ(location.x, 7.F);
		EXPECT_EQ(location.y, 8.F);
		EXPECT_EQ(location.z, 9.F);
	}

	TEST_F(PropertyTarget, NoSubjectGivesTheDefaultKey) {
		EXPECT_EQ(keyOf(nmpt<const Actor> {}), acs::ComponentKey {});
		EXPECT_EQ(keyOf(nmpt<const HierarchyComponent> {}), acs::ComponentKey {});
	}

	class GeometryFields :
		public PropertyTarget {};

	class PhysicsFields :
		public PropertyTarget {};

	TEST_F(PropertyTarget, SkyboxWithoutGeometryShowsAnEmptyDisabledField) {
		auto pair = spawnPair<SkyboxComponent>();
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Skybox Component :: Geometry",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);

		const auto owner = make_sptr<uikit::TooltipService>();
		auto& tooltips = *owner;
		const auto explained = buildView(
			"Skybox Component :: Geometry",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			false,
			owner
		);

		FieldHost host;
		host.show(explained);
		host.reflow();

		auto router = EventRouter {};
		router.addObserver(std::addressof(tooltips));
		router.registerWindow(host.window);
		for (const auto* const label : { "Mesh", "Material" }) {
			const auto input = Cast<uikit::InputText>(inputOf(explained, label));
			ASSERT_NE(input, nullptr) << label;
			EXPECT_FALSE(input->isEditable()) << label;
			EXPECT_FALSE(input->isChanged()) << label;
			EXPECT_TRUE(input->valueText()->getText().empty()) << label;
			expectReason(host, router, tooltips, input, "The sky is loaded once, a new asset would not show.");
		}
		router.removeObserver(std::addressof(tooltips));
	}

	TEST_F(PropertyTarget, ActorWithoutRootHasNoValue) {
		auto& registry = *ActorModule::get()->getRegistry();
		auto created = CreateActor();
		const auto actor = VolatileActor<> { registry.moveActor(created.release(), registry.acquireDomain()) };
		auto key = Signal<acs::ComponentKey> { keyOf(actor.get()) };
		/* The selector needs a root, so the section is built for another actor. */
		auto lit = spawnLit();
		const auto section = buildSection("Actor :: Transform", nmpt<const Actor> { lit.actor.get() }, targetOf(key));
		ASSERT_EQ(section.inputs.size(), 6u);

		ASSERT_EQ(targetOf(key)->resolve<Actor>(), actor.get());

		FieldHost host;
		host.show(section.widget);
		host.reflow();

		for (const auto& input : section.inputs) {
			EXPECT_FALSE(input->isEnabled());
			EXPECT_TRUE(input->valueText()->getText().empty());
		}

		/* A write without a root is dropped */
		section.inputs[0]->setEditText("5");
		section.inputs[0]->updateValueAndValidity(true, true);
		EXPECT_FALSE(actor->getRootComponent().has_value());

		::hg::discard = actor->addComponent<HierarchyComponent>();
		host.tick(std::chrono::seconds { 1 });
		host.reflow();

		for (size_t i = 0; i < 3; ++i) {
			EXPECT_TRUE(section.inputs[i]->isEnabled()) << "input " << i;
			EXPECT_FALSE(section.inputs[i]->valueText()->getText().empty()) << "input " << i;
		}
	}

	TEST_F(PropertyTarget, CameraFollowsTheKey) {
		auto pair = spawnPair<CameraComponent>();
		pair.first->setAspectRatio(2.F);
		pair.first->setOffset(math::vec3 { 1.F, 2.F, 3.F });
		pair.first->lockAspectRatio(false);
		pair.first->setProjectMode(graphics::CameraProjectionMode::ePerspective);
		pair.first->setViewMode(graphics::CameraViewMode::eFirstPerson);
		pair.second->setAspectRatio(4.F);
		pair.second->setOffset(math::vec3 { 4.F, 5.F, 6.F });
		pair.second->lockAspectRatio(true);
		pair.second->setProjectMode(graphics::CameraProjectionMode::eOrthographic);
		pair.second->setViewMode(graphics::CameraViewMode::eLookAt);

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Camera Component", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);
		const auto advanced = buildView(
			"Camera Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			true
		);
		const auto aspect = Cast<uikit::InputFloat>(inputOf(advanced, "Aspect"));
		const auto ratioLock = Cast<uikit::InputCheckbox>(inputOf(advanced, "Ratio Lock"));
		const auto offset = Cast<uikit::InputVec>(inputOf(advanced, "Offset"));
		const auto projection = Cast<uikit::InputSegment>(inputOf(view, "Projection"));
		const auto viewMode = Cast<uikit::InputSegment>(inputOf(view, "View Mode"));
		ASSERT_TRUE(aspect && ratioLock && offset && projection && viewMode);

		/* Both halves of the section in one window */
		const auto both = make_sptr<uikit::VerticalLayout>();
		both->addChild(clone(view));
		both->addChild(clone(advanced));

		FieldHost host;
		host.show(both);
		host.reflow();
		EXPECT_EQ(aspect->value(), 2.0);
		EXPECT_FALSE(ratioLock->value());
		EXPECT_EQ(projection->value(), 0u);
		EXPECT_EQ(viewMode->value(), 0u);

		key.set(keyOf(pair.second));
		host.tick(std::chrono::seconds { 1 });

		host.reflow();

		EXPECT_EQ(aspect->value(), 4.0);
		EXPECT_FALSE(aspect->isEditable());
		for (auto i = 0u; i < 3u; ++i) {
			EXPECT_EQ(offset->axis(i)->value(), static_cast<f64>(4u + i)) << "offset " << i;
			EXPECT_FALSE(offset->axis(i)->isEditable()) << "offset " << i;
		}
		EXPECT_TRUE(ratioLock->value());
		EXPECT_EQ(projection->value(), 1u);
		EXPECT_EQ(viewMode->value(), 1u);
		EXPECT_TRUE(ratioLock->isEnabled());
		EXPECT_TRUE(projection->isEnabled());
		EXPECT_TRUE(viewMode->isEnabled());
	}

	TEST_F(PropertyTarget, CheckboxAndSegmentsWriteToTheCurrentComponent) {
		auto pair = spawnPair<CameraComponent>();
		for (auto* const camera : { pair.first, pair.second }) {
			camera->lockAspectRatio(false);
			camera->setProjectMode(graphics::CameraProjectionMode::ePerspective);
			camera->setViewMode(graphics::CameraViewMode::eFirstPerson);
		}

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Camera Component", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);
		const auto advanced = buildView(
			"Camera Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			true
		);
		const auto ratioLock = Cast<uikit::InputCheckbox>(inputOf(advanced, "Ratio Lock"));
		const auto projection = Cast<uikit::InputSegment>(inputOf(view, "Projection"));
		const auto viewMode = Cast<uikit::InputSegment>(inputOf(view, "View Mode"));
		ASSERT_TRUE(ratioLock && projection && viewMode);

		const auto both = make_sptr<uikit::VerticalLayout>();
		both->addChild(clone(view));
		both->addChild(clone(advanced));

		TestWindowManager::install();
		{
			FieldHost host;
			host.show(both);
			host.tick();
			host.reflow();
			EXPECT_EQ(projection->value(), 0u);
			pair.second->setProjectMode(graphics::CameraProjectionMode::eOrthographic);
			key.set(keyOf(pair.second));
			host.tick();
			host.reflow();
			EXPECT_EQ(projection->value(), 1u);
			pair.second->setProjectMode(graphics::CameraProjectionMode::ePerspective);
			host.tick();
			host.reflow();
			ratioLock->onLabelClick();
			projection->setValue(1u);
			projection->updateValueAndValidity(true, true);

			/* A click on the second of the two view mode segments */
			const auto& layout = viewMode->getLayoutState();
			const auto at = math::ivec2 {
				static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x * 0.75F),
				static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y * 0.5F)
			};
			clickAt(host, at);
		}
		WindowManager::destroy();

		EXPECT_FALSE(pair.first->isAspectLocked());
		EXPECT_EQ(pair.first->getProjectMode(), graphics::CameraProjectionMode::ePerspective);
		EXPECT_EQ(pair.first->getViewMode(), graphics::CameraViewMode::eFirstPerson);
		EXPECT_TRUE(pair.second->isAspectLocked());
		EXPECT_EQ(pair.second->getProjectMode(), graphics::CameraProjectionMode::eOrthographic);
		EXPECT_EQ(pair.second->getViewMode(), graphics::CameraViewMode::eLookAt);
	}

	TEST_F(PropertyTarget, FieldOfViewKeepsItsLimits) {
		auto pair = spawnPair<CameraComponent>();
		pair.first->setFov(45.F);
		pair.second->setFov(70.F);

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Camera Component", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);
		const auto fov = Cast<uikit::SliderField>(inputOf(view, "Field of View"));
		ASSERT_NE(fov, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();
		EXPECT_EQ(fov->number()->value(), 45.0);

		key.set(keyOf(pair.second));
		host.tick(std::chrono::seconds { 1 });
		host.reflow();
		EXPECT_EQ(fov->number()->value(), 70.0);

		type(*fov->number(), "60");
		EXPECT_EQ(pair.second->getFov(), 60.F);
		EXPECT_EQ(pair.first->getFov(), 45.F);

		for (const auto& [text, limit] : { std::pair { "1", 1.F }, std::pair { "179", 179.F } }) {
			type(*fov->number(), text);
			EXPECT_EQ(pair.second->getFov(), limit) << text;
		}
		for (const auto* const text : { "0.9", "179.1", "180" }) {
			type(*fov->number(), text);
			EXPECT_EQ(pair.second->getFov(), 179.F) << text;
			EXPECT_EQ(fov->number()->value(), 179.0) << text;
		}
	}

	TEST_F(PropertyTarget, LockedRowsSayWhy) {
		auto pair = spawnPair<CameraComponent>();
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto owner = make_sptr<uikit::TooltipService>();
		auto& tooltips = *owner;
		const auto camera = buildView(
			"Camera Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			true,
			owner
		);
		const auto global = buildView(
			"Actor :: Transform",
			nmpt<const Actor> { pair.actor.get() },
			targetOf(key),
			false,
			owner
		);
		ASSERT_NE(camera, nullptr);
		ASSERT_NE(global, nullptr);

		const auto ratioLock = Cast<uikit::InputCheckbox>(inputOf(camera, "Ratio Lock"));
		ASSERT_NE(ratioLock, nullptr);

		const auto both = make_sptr<uikit::VerticalLayout>();
		both->addChild(clone(camera));
		both->addChild(clone(global));

		FieldHost host;
		host.show(both);
		host.reflow();
		EXPECT_TRUE(ratioLock->isEnabled());
		EXPECT_TRUE(ratioLock->isEditable());

		auto router = EventRouter {};
		router.addObserver(&tooltips);
		router.registerWindow(host.window);
		expectReason(host, router, tooltips, inputOf(camera, "Aspect"), "Set by the viewport.");
		expectReason(host, router, tooltips, ratioLock, "Has no effect yet.");
		expectReason(host, router, tooltips, inputOf(camera, "Offset"), "The offset does not move the view yet.");
		expectReason(
			host,
			router,
			tooltips,
			inputOf(global, "Rotation"),
			"The rotation in the world. Change it under Local Transform."
		);
		router.removeObserver(&tooltips);
	}

	class TransformFields :
		public PropertyTarget {};

	TEST_F(TransformFields, RotationIsShownInDegrees) {
		auto pair = spawnPair<PointLightComponent>();
		auto transform = pair.first->getLocalTransform();
		transform.rotator().setPitch(radiansOf(90.));
		pair.first->setLocalTransform(transform);
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto section = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_EQ(section.inputs.size(), 9u);

		FieldHost host;
		host.show(section.widget);
		host.reflow();
		EXPECT_EQ(static_cast<f32>(section.inputs[3]->value()), 90.F);

		type(*section.inputs[3], "45");
		EXPECT_EQ(pair.first->getLocalTransform().rotator().euler().x, static_cast<f32>(std::numbers::pi_v<f64> / 4.));
	}

	TEST_F(TransformFields, EditingOneAngleKeepsTheOthersBitwise) {
		auto pair = spawnPair<PointLightComponent>();
		auto transform = pair.first->getLocalTransform();
		transform.rotator().setPitch(0.1F);
		transform.rotator().setYaw(0.2F);
		transform.rotator().setRoll(0.3F);
		pair.first->setLocalTransform(transform);
		const auto before = pair.first->getLocalTransform().rotator().euler();
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto section = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_EQ(section.inputs.size(), 9u);

		FieldHost host;
		host.show(section.widget);
		host.reflow();
		type(*section.inputs[4], "30");

		const auto after = pair.first->getLocalTransform().rotator().euler();
		EXPECT_EQ(after.x, before.x);
		EXPECT_EQ(after.y, radiansOf(30.));
		EXPECT_EQ(after.z, before.z);
	}

	TEST_F(TransformFields, CancelledAngleScrubRestoresItBitwise) {
		auto pair = spawnPair<PointLightComponent>();
		auto transform = pair.first->getLocalTransform();
		transform.rotator().setPitch(0.1F);
		pair.first->setLocalTransform(transform);
		const auto before = pair.first->getLocalTransform().rotator().euler().x;
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto section = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_EQ(section.inputs.size(), 9u);

		TestWindowManager::install();
		{
			FieldHost host;
			host.show(section.widget);
			host.reflow();
			const auto& axis = section.inputs[3];
			const auto& layout = axis->getLayoutState();
			ASSERT_GT(layout.layoutSize.x, 0.F);
			const auto at = math::ivec2 {
				static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x * 0.5F),
				static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y * 0.5F)
			};

			const auto& manager = WindowManager::get();
			manager->registerWindow(host.window);
			manager->route(host.window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
			manager->route(
				host.window,
				engine::input::event::MouseMoveEvent {
					math::fvec2 { static_cast<f32>(at.x + 40), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 1u, 0u
				}
			);
			EXPECT_NE(pair.first->getLocalTransform().rotator().euler().x, before);

			::hg::discard = axis->invokeOnKeyDown(
				engine::input::event::KeyboardEvent { engine::input::key::escape, true, 0u }
			);
			manager->route(host.window, engine::input::event::MouseButtonEvent { at, 1u, false, 0u });
			manager->unregisterWindow(host.window.get());
		}
		WindowManager::destroy();

		EXPECT_EQ(pair.first->getLocalTransform().rotator().euler().x, before);
	}

	TEST_F(TransformFields, LinkedScaleWritesAllAxes) {
		auto pair = spawnPair<PointLightComponent>();
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto section = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(section.widget, nullptr);
		const auto scale = Cast<uikit::InputVec>(inputOf(section.widget, "Scale"));
		ASSERT_NE(scale, nullptr);

		FieldHost host;
		host.show(section.widget);
		host.reflow();
		scale->setLinked(true);
		/* The row consumes the change, InputVec.LinkedEditIsOneCommit counts the commits. */
		type(*scale->axis(0u), "2");

		const auto written = pair.first->getLocalTransform().scale();
		EXPECT_EQ(written.x, 2.F);
		EXPECT_EQ(written.y, 2.F);
		EXPECT_EQ(written.z, 2.F);
	}

	TEST_F(TransformFields, OnlyALocalValueOffItsDefaultCountsAsChanged) {
		auto pair = spawnPair<PointLightComponent>();
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto local = buildSection(
			"Component :: Transform",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		auto actorKey = Signal<acs::ComponentKey> { keyOf(pair.actor.get()) };
		const auto global = buildSection(
			"Actor :: Transform",
			nmpt<const Actor> { pair.actor.get() },
			targetOf(actorKey)
		);
		ASSERT_EQ(local.inputs.size(), 9u);
		ASSERT_EQ(global.inputs.size(), 6u);

		const auto both = make_sptr<uikit::VerticalLayout>();
		both->addChild(clone(local.widget));
		both->addChild(clone(global.widget));

		FieldHost host;
		host.show(both);
		host.reflow();
		for (const auto* const label : { "Position", "Rotation", "Scale" }) {
			const auto vec = Cast<uikit::InputVec>(inputOf(local.widget, label));
			ASSERT_NE(vec, nullptr) << label;
			EXPECT_FALSE(vec->isChanged()) << label;
			type(*vec->axis(0u), "3");
			EXPECT_TRUE(vec->isChanged()) << label;
		}

		/* The actor has no fresh state to compare with, whatever it shows */
		type(*global.inputs[0], "5");
		auto& root = *pair.actor->getRootComponent();
		auto turned = root.getLocalTransform();
		turned.rotator().setPitch(1.F);
		turned.rotator().setYaw(1.F);
		turned.rotator().setRoll(1.F);
		root.setLocalTransform(turned);
		host.tick(std::chrono::seconds { 1 });
		host.reflow();
		EXPECT_NE(Cast<uikit::InputVec>(inputOf(childOf(both, 1u), "Rotation"))->axis(0u)->value(), 0.0);
		for (const auto* const label : { "Position", "Rotation" }) {
			const auto vec = Cast<uikit::InputVec>(inputOf(childOf(both, 1u), label));
			ASSERT_NE(vec, nullptr) << label;
			EXPECT_FALSE(vec->isChanged()) << label;
		}
	}

	TEST_F(PropertyTarget, AspectNeverCountsAsChanged) {
		auto pair = spawnPair<CameraComponent>();
		pair.first->setAspectRatio(2.F);
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Camera Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			true
		);
		ASSERT_NE(view, nullptr);
		const auto aspect = Cast<uikit::InputFloat>(inputOf(view, "Aspect"));
		ASSERT_NE(aspect, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();
		EXPECT_EQ(aspect->value(), 2.0);
		EXPECT_FALSE(aspect->isChanged());
	}

	TEST_F(PropertyTarget, LightLuminanceKeepsItsLimits) {
		auto pair = spawnPair<DirectionalLightComponent>();
		pair.first->setLuminance(math::fvec3 { 0.125F, 0.25F, 0.5F });
		pair.second->setLuminance(math::fvec3 { 0.625F, 0.75F, 0.875F });

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Directional Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		key.set(keyOf(pair.second));
		host.tick();
		host.reflow();

		const auto luminance = Cast<uikit::InputVec>(inputOf(view, "Luminance"));
		ASSERT_NE(luminance, nullptr);
		EXPECT_EQ(luminance->letter(0u), "R");
		EXPECT_EQ(luminance->letter(1u), "G");
		EXPECT_EQ(luminance->letter(2u), "B");
		for (auto i = 0u; i < 3u; ++i) {
			const auto limits = luminance->axis(i)->getDataAttributes().valueOf<attr::InputData::limits>();
			EXPECT_EQ(limits.x, 0.F) << "channel " << i;
			EXPECT_EQ(limits.y, 1.F) << "channel " << i;
		}
		EXPECT_EQ(luminance->axis(0u)->value(), 0.625);

		type(*luminance->axis(1u), "0.375");
		EXPECT_EQ(pair.first->getLuminance().g, 0.25F);
		EXPECT_EQ(pair.second->getLuminance().r, 0.625F);
		EXPECT_EQ(pair.second->getLuminance().g, 0.375F);
		EXPECT_EQ(pair.second->getLuminance().b, 0.875F);

		pair.second->setLuminance(math::fvec3 { 2.5F, 0.375F, 0.875F });
		host.tick(std::chrono::seconds { 1 });
		host.reflow();

		EXPECT_EQ(luminance->axis(0u)->value(), 2.5);
		EXPECT_FALSE(luminance->axis(0u)->styleStates() & InteractiveStateFlagBits::eInvalid);
	}

	class LightFields :
		public PropertyTarget {
	public:
		/* The handle has no extent without a theme */
		static void showThemed(FieldHost& host_, ref<const sptr<engine::reflow::Widget>> view_) {
			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(hg::editor::ui::makeEditorTheme({}));
			host_.window->setProviderThemes(::hg::move(themes));
			host_.show(view_);
			host_.reflow();
		}

		static void button(ref<const FieldHost> host_, const math::ivec2 at_, const bool down_) {
			WindowManager::get()->route(host_.window, engine::input::event::MouseButtonEvent { at_, 1u, down_, 0u });
		}
	};

	TEST_F(LightFields, DirectionIsShownInDegrees) {
		auto pair = spawnPair<DirectionalLightComponent>();
		auto direction = pair.first->getDirection();
		direction.setPitch(radiansOf(90.));
		direction.setRoll(0.3F);
		pair.first->setDirection(direction);
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Directional Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);
		const auto input = Cast<uikit::InputVec>(inputOf(view, "Direction"));
		ASSERT_NE(input, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();
		EXPECT_EQ(static_cast<f32>(input->axis(0u)->value()), 90.F);

		type(*input->axis(1u), "45");

		auto after = pair.first->getDirection();
		EXPECT_EQ(after.pitch(), radiansOf(90.));
		EXPECT_EQ(after.yaw(), radiansOf(45.));
		EXPECT_EQ(after.roll(), 0.3F);

		type(*input->axis(0u), "30");

		after = pair.first->getDirection();
		EXPECT_EQ(after.pitch(), radiansOf(30.));
		EXPECT_EQ(after.yaw(), radiansOf(45.));
		EXPECT_EQ(after.roll(), 0.3F);

		type(*input->axis(2u), "10");

		after = pair.first->getDirection();
		EXPECT_EQ(after.pitch(), radiansOf(30.));
		EXPECT_EQ(after.yaw(), radiansOf(45.));
		EXPECT_EQ(after.roll(), radiansOf(10.));
	}

	TEST_F(LightFields, PointLightFollowsAndWrites) {
		auto lit = spawnLit();
		lit.first->setLuminance(math::fvec3 { 1.F, 2.F, 3.F });
		lit.second->setLuminance(math::fvec3 { 4.F, 5.F, 6.F });
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto view = buildView(
			"Point Light Component",
			nmpt<const HierarchyComponent> { lit.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();

		const auto luminance = Cast<uikit::InputVec>(inputOf(view, "Luminance"));
		const auto distance = Cast<uikit::SliderField>(inputOf(view, "Distance"));
		ASSERT_NE(luminance, nullptr);
		ASSERT_NE(distance, nullptr);
		for (auto i = 0u; i < 3u; ++i) {
			const auto limits = luminance->axis(i)->getDataAttributes().valueOf<attr::InputData::limits>();
			EXPECT_EQ(limits.x, 0.F) << "channel " << i;
			EXPECT_EQ(limits.y, 255.F) << "channel " << i;
			EXPECT_TRUE(luminance->axis(i)->isEditable()) << "channel " << i;
			EXPECT_EQ(luminance->axis(i)->value(), static_cast<f64>(1u + i)) << "channel " << i;
		}
		EXPECT_TRUE(distance->number()->isEditable());
		EXPECT_EQ(distance->number()->value(), 1.0);

		key.set(keyOf(lit.second));
		host.tick();
		host.reflow();

		EXPECT_EQ(distance->number()->value(), 2.0);
		for (auto i = 0u; i < 3u; ++i) {
			EXPECT_EQ(luminance->axis(i)->value(), static_cast<f64>(4u + i)) << "channel " << i;
		}

		type(*luminance->axis(1u), "12");
		type(*distance->number(), "7.5");
		EXPECT_EQ(lit.first->getLuminance().g, 2.F);
		EXPECT_EQ(lit.first->getDistanceLimit(), 1.F);
		EXPECT_EQ(lit.second->getLuminance().r, 4.F);
		EXPECT_EQ(lit.second->getLuminance().g, 12.F);
		EXPECT_EQ(lit.second->getLuminance().b, 6.F);
		EXPECT_EQ(lit.second->getDistanceLimit(), 7.5F);

		// The middle of the log span from 0.1 to 320 m
		lit.second->setDistanceLimit(5.66F);
		host.frames(10u);
		EXPECT_NEAR(distance->slider()->track()->position(0u), 0.5, 0.001);
		EXPECT_EQ(distance->number()->unitText()->getText(), "m");
	}

	TEST_F(LightFields, PointLightLuminanceAboveTheLimitStays) {
		auto pair = spawnPair<PointLightComponent>();
		pair.first->setLuminance(math::fvec3 { 300.F, 1.F, 1.F });
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Point Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();

		const auto luminance = Cast<uikit::InputVec>(inputOf(view, "Luminance"));
		ASSERT_NE(luminance, nullptr);
		EXPECT_EQ(luminance->axis(0u)->value(), 300.0);
		EXPECT_TRUE(luminance->axis(0u)->isChanged());
		EXPECT_FALSE(luminance->axis(0u)->styleStates() & InteractiveStateFlagBits::eInvalid);

		type(*luminance->axis(1u), "12");

		EXPECT_EQ(pair.first->getLuminance().r, 300.F);
		EXPECT_EQ(pair.first->getLuminance().g, 12.F);
	}

	TEST_F(LightFields, PointLightDistanceStaysAboveZero) {
		auto pair = spawnPair<PointLightComponent>();
		pair.first->setDistanceLimit(0.F);
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Point Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);
		const auto field = Cast<uikit::SliderField>(inputOf(view, "Distance"));
		ASSERT_NE(field, nullptr);
		const auto distance = field->number();

		TestWindowManager::install();
		{
			FieldHost host;
			host.show(view);
			host.reflow();
			/* A stored 0 is shown as it is, and showing it writes nothing */
			EXPECT_EQ(distance->value(), 0.0);
			EXPECT_EQ(pair.first->getDistanceLimit(), 0.F);
			EXPECT_FALSE(distance->isChanged());

			type(*distance, "5");
			EXPECT_EQ(pair.first->getDistanceLimit(), 5.F);
			EXPECT_FALSE(distance->isChanged());
			type(*distance, "0");
			EXPECT_TRUE(distance->styleStates() & InteractiveStateFlagBits::eInvalid);
			EXPECT_EQ(pair.first->getDistanceLimit(), 5.F);
			type(*distance, "5");
			host.tick();
			host.reflow();

			const auto& layout = distance->getLayoutState();
			ASSERT_GT(layout.layoutSize.x, 0.F);
			const auto at = math::ivec2 {
				static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x * 0.5F),
				static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y * 0.5F)
			};

			const auto& manager = WindowManager::get();
			manager->registerWindow(host.window);
			manager->route(host.window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
			manager->route(
				host.window,
				engine::input::event::MouseMoveEvent {
					math::fvec2 { static_cast<f32>(at.x - 100'000), static_cast<f32>(at.y) },
					math::fvec2 { 0.F },
					1u,
					0u
				}
			);
			manager->route(host.window, engine::input::event::MouseButtonEvent { at, 1u, false, 0u });
			manager->unregisterWindow(host.window.get());
		}
		WindowManager::destroy();

		EXPECT_EQ(pair.first->getDistanceLimit(), 0.1F);
	}

	TEST_F(LightFields, DistanceZeroIsShownAndKept) {
		auto pair = spawnPair<PointLightComponent>();
		pair.first->setDistanceLimit(10.F);
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Point Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);
		const auto distance = Cast<uikit::SliderField>(inputOf(view, "Distance"));
		ASSERT_NE(distance, nullptr);

		TestWindowManager::install();
		{
			FieldHost host;
			showThemed(host, view);
			/* From a distance on the slider, so the start is a place the handle has to go to */
			ASSERT_GT(distance->slider()->track()->position(0u), 0.0);

			pair.first->setDistanceLimit(0.F);
			host.frames(10u);

			EXPECT_EQ(distance->number()->value(), 0.0);
			EXPECT_EQ(distance->slider()->track()->position(0u), 0.0);
			EXPECT_EQ(pair.first->getDistanceLimit(), 0.F);

			const auto handle = distance->slider()->track()->handle(0u);
			ASSERT_GT(handle->getLayoutState().layoutSize.x, 0.F);
			const auto at = middleOf(handle);

			const auto& manager = WindowManager::get();
			manager->registerWindow(host.window);
			/* Not polled yet, so an event of any phase would write over it */
			pair.first->setDistanceLimit(600.F);
			button(host, at, true);
			button(host, at, false);
			EXPECT_EQ(pair.first->getDistanceLimit(), 600.F);
			manager->unregisterWindow(host.window.get());
		}
		WindowManager::destroy();
	}

	TEST_F(LightFields, DistanceDragGoesBackOnSelection) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto view = buildView(
			"Point Light Component",
			nmpt<const HierarchyComponent> { lit.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);
		const auto distance = Cast<uikit::SliderField>(inputOf(view, "Distance"));
		ASSERT_NE(distance, nullptr);

		TestWindowManager::install();
		{
			FieldHost host;
			showThemed(host, view);
			const auto handle = distance->slider()->track()->handle(0u);
			ASSERT_GT(handle->getLayoutState().layoutSize.x, 0.F);
			const auto at = middleOf(handle);

			const auto& manager = WindowManager::get();
			manager->registerWindow(host.window);
			button(host, at, true);
			manager->route(
				host.window,
				engine::input::event::MouseMoveEvent {
					math::fvec2 { static_cast<f32>(at.x + 40), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 1u, 0u
				}
			);
			EXPECT_GT(lit.first->getDistanceLimit(), 1.F);

			/* As the panel does on a new subject */
			settleEdits(view);
			key.set(keyOf(lit.second));
			host.tick();
			host.reflow();
			button(host, at, false);
			manager->unregisterWindow(host.window.get());
		}
		WindowManager::destroy();

		EXPECT_EQ(lit.first->getDistanceLimit(), 1.F);
		EXPECT_EQ(lit.second->getDistanceLimit(), 2.F);
	}

	TEST_F(LightFields, DistanceAboveTheSliderStays) {
		auto pair = spawnPair<PointLightComponent>();
		pair.first->setDistanceLimit(500.F);
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Point Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);
		const auto distance = Cast<uikit::SliderField>(inputOf(view, "Distance"));
		ASSERT_NE(distance, nullptr);

		TestWindowManager::install();
		{
			FieldHost host;
			showThemed(host, view);
			const auto handle = distance->slider()->track()->handle(0u);
			ASSERT_GT(handle->getLayoutState().layoutSize.x, 0.F);
			const auto at = middleOf(handle);

			const auto& manager = WindowManager::get();
			manager->registerWindow(host.window);
			/* Not polled yet, so an event of any phase would write the shown 500 over it */
			pair.first->setDistanceLimit(600.F);
			button(host, at, true);
			button(host, at, false);
			EXPECT_EQ(distance->number()->value(), 500.0);
			EXPECT_EQ(pair.first->getDistanceLimit(), 600.F);

			/* The same handle, dragged, does write */
			button(host, at, true);
			manager->route(
				host.window,
				engine::input::event::MouseMoveEvent {
					math::fvec2 { static_cast<f32>(at.x - 40), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 1u, 0u
				}
			);
			button(host, at, false);
			EXPECT_LT(pair.first->getDistanceLimit(), 500.F);
			manager->unregisterWindow(host.window.get());
		}
		WindowManager::destroy();
	}

	TEST_F(LightFields, SpotLightIsEditableWithoutAReason) {
		auto pair = spawnPair<SpotLightComponent>();
		auto& light = *pair.first;
		light.setLuminance(math::fvec3 { 1.F, 2.F, 3.F });
		light.setDistanceLimit(4.F);
		light.setInnerCone(5.F);
		light.setOuterCone(6.F);

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto owner = make_sptr<uikit::TooltipService>();
		auto& tooltips = *owner;
		const auto view = buildView(
			"Spot Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			false,
			owner
		);
		ASSERT_NE(view, nullptr);
		const auto luminance = Cast<uikit::InputVec>(inputOf(view, "Luminance"));
		ASSERT_NE(luminance, nullptr);
		const auto distance = Cast<uikit::SliderField>(inputOf(view, "Distance"));
		ASSERT_NE(distance, nullptr);
		const std::array<sptr<uikit::InputFloat>, 6> fields {
			luminance->axis(0u),
			luminance->axis(1u),
			luminance->axis(2u),
			distance->number(),
			Cast<uikit::InputFloat>(inputOf(view, "Inner Cone")),
			Cast<uikit::InputFloat>(inputOf(view, "Outer Cone"))
		};

		FieldHost host;
		host.show(view);
		host.reflow();
		for (size_t i = 0; i < fields.size(); ++i) {
			ASSERT_NE(fields[i], nullptr) << "field " << i;
			EXPECT_EQ(fields[i]->value(), static_cast<f64>(1 + i)) << "field " << i;
			EXPECT_TRUE(fields[i]->isEditable()) << "field " << i;
		}

		auto router = EventRouter {};
		router.addObserver(&tooltips);
		router.registerWindow(host.window);
		for (const auto* const label : { "Luminance", "Distance", "Inner Cone", "Outer Cone" }) {
			hover(host, router, tooltips, inputOf(view, label));
			EXPECT_FALSE(tooltips.isOpen()) << label;
		}
		/* The same hover does open a tooltip where there is one */
		tooltips.attach(inputOf(view, "Luminance"), uikit::TooltipContent { .text = "Control", .kbd = {} });
		expectReason(host, router, tooltips, inputOf(view, "Luminance"), "Control");
		router.removeObserver(&tooltips);
	}

	TEST_F(LightFields, SpotLightFieldsWrite) {
		auto pair = spawnPair<SpotLightComponent>();
		auto& light = *pair.first;

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Spot Light Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();

		const auto luminance = Cast<uikit::InputVec>(inputOf(view, "Luminance"));
		const auto distance = Cast<uikit::SliderField>(inputOf(view, "Distance"));
		const auto inner = Cast<uikit::InputFloat>(inputOf(view, "Inner Cone"));
		const auto outer = Cast<uikit::InputFloat>(inputOf(view, "Outer Cone"));
		ASSERT_TRUE(luminance && distance && inner && outer);
		for (auto i = 0u; i < 3u; ++i) {
			const auto limits = luminance->axis(i)->getDataAttributes().valueOf<attr::InputData::limits>();
			EXPECT_EQ(limits.x, 0.F) << "channel " << i;
			EXPECT_EQ(limits.y, 255.F) << "channel " << i;
		}

		// The same slider as the point light, so 5.66 m is the middle of the log span
		light.setDistanceLimit(5.66F);
		host.frames(10u);
		EXPECT_NEAR(distance->slider()->track()->position(0u), 0.5, 0.001);
		EXPECT_EQ(distance->number()->unitText()->getText(), "m");

		type(*luminance->axis(0u), "7");
		type(*luminance->axis(1u), "8");
		type(*luminance->axis(2u), "9");
		type(*distance->number(), "11");
		/* The cones do not limit each other */
		type(*inner, "80");
		type(*outer, "13");
		EXPECT_EQ(light.getLuminance().r, 7.F);
		EXPECT_EQ(light.getLuminance().g, 8.F);
		EXPECT_EQ(light.getLuminance().b, 9.F);
		EXPECT_EQ(light.getDistanceLimit(), 11.F);
		EXPECT_EQ(light.getInnerCone(), 80.F);
		EXPECT_EQ(light.getOuterCone(), 13.F);

		type(*distance->number(), "0");
		type(*inner, "91");
		type(*outer, "91");
		EXPECT_TRUE(inner->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_TRUE(outer->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_EQ(light.getDistanceLimit(), 11.F);
		EXPECT_EQ(light.getInnerCone(), 80.F);
		EXPECT_EQ(light.getOuterCone(), 13.F);

		type(*inner, "90");
		type(*outer, "90");
		EXPECT_EQ(light.getInnerCone(), 90.F);
		EXPECT_EQ(light.getOuterCone(), 90.F);

		type(*inner, "0");
		type(*outer, "0");
		EXPECT_EQ(light.getInnerCone(), 0.F);
		EXPECT_EQ(light.getOuterCone(), 0.F);

		type(*inner, "-1");
		type(*outer, "-1");
		EXPECT_TRUE(inner->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_TRUE(outer->styleStates() & InteractiveStateFlagBits::eInvalid);
		EXPECT_EQ(light.getInnerCone(), 0.F);
		EXPECT_EQ(light.getOuterCone(), 0.F);
	}

	TEST_F(PropertyTarget, BoxFollowsTheKey) {
		auto pair = spawnPair<BoxShapeCollisionComponent>();
		pair.first->extent = math::Vector3f32 { 1.F, 2.F, 3.F };
		pair.first->settings.isStatic = true;
		pair.first->settings.isTrigger = false;
		pair.second->extent = math::Vector3f32 { 4.F, 5.F, 6.F };
		pair.second->settings.isStatic = false;
		pair.second->settings.isTrigger = true;

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Box Shape Collision :: Physics",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();

		const auto extent = Cast<uikit::InputVec>(inputOf(view, "Extent"));
		const auto simulation = Cast<uikit::InputSegment>(inputOf(view, "Simulation"));
		const auto trigger = Cast<uikit::InputCheckbox>(inputOf(view, "Trigger"));
		ASSERT_TRUE(extent && simulation && trigger);

		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_EQ(extent->axis(i)->value(), static_cast<f64>(1u + i)) << "extent " << i;
		}
		EXPECT_EQ(simulation->value(), 0u);
		EXPECT_FALSE(trigger->value());

		key.set(keyOf(pair.second));
		host.tick(std::chrono::seconds { 1 });
		host.reflow();

		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_EQ(extent->axis(i)->value(), static_cast<f64>(4u + i)) << "extent " << i;
		}
		EXPECT_EQ(simulation->value(), 1u);
		EXPECT_TRUE(trigger->value());

		/* The second of these differs from the untouched first in every field. */
		auto other = spawnPair<BoxShapeCollisionComponent>();
		const auto& fresh = *other.first;
		other.second->extent = math::Vector3f32 { fresh.extent.x + 1.F, fresh.extent.y + 1.F, fresh.extent.z + 1.F };
		other.second->settings.isStatic = not fresh.settings.isStatic;
		other.second->settings.isTrigger = not fresh.settings.isTrigger;
		for (auto* const box : { other.first, other.second }) {
			key.set(keyOf(box));
			host.tick(std::chrono::seconds { 1 });
			host.reflow();

			const auto changed = box == other.second;
			EXPECT_EQ(extent->isChanged(), changed);
			EXPECT_EQ(simulation->isChanged(), changed);
			EXPECT_EQ(trigger->isChanged(), changed);
		}
	}

	TEST_F(PhysicsFields, SegmentAndCheckboxWrite) {
		auto pair = spawnPair<BoxShapeCollisionComponent>();
		for (auto* const box : { pair.first, pair.second }) {
			box->settings.isStatic = true;
			box->settings.isTrigger = false;
		}

		const auto owner = make_sptr<uikit::TooltipService>();
		auto& tooltips = *owner;
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Box Shape Collision :: Physics",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			false,
			owner
		);
		ASSERT_NE(view, nullptr);

		const auto extent = Cast<uikit::InputVec>(inputOf(view, "Extent"));
		const auto simulation = Cast<uikit::InputSegment>(inputOf(view, "Simulation"));
		const auto trigger = Cast<uikit::InputCheckbox>(inputOf(view, "Trigger"));
		ASSERT_TRUE(extent && simulation && trigger);
		EXPECT_FALSE(extent->isEditable());

		FieldHost host;
		host.show(view);
		host.reflow();

		auto router = EventRouter {};
		router.addObserver(std::addressof(tooltips));
		router.registerWindow(host.window);
		expectReason(host, router, tooltips, extent, "The collision shape keeps the size it was created with.");
		expectReason(host, router, tooltips, simulation, "Has no effect yet.");
		expectReason(host, router, tooltips, trigger, "Has no effect yet.");
		router.removeObserver(std::addressof(tooltips));

		simulation->setValue(1u);
		simulation->updateValueAndValidity(true, true);
		trigger->onLabelClick();
		EXPECT_FALSE(pair.first->settings.isStatic);
		EXPECT_TRUE(pair.first->settings.isTrigger);
		EXPECT_TRUE(pair.second->settings.isStatic);
		EXPECT_FALSE(pair.second->settings.isTrigger);

		key.set(keyOf(pair.second));
		host.tick(std::chrono::seconds { 1 });
		trigger->onLabelClick();
		EXPECT_TRUE(pair.first->settings.isTrigger);
		EXPECT_TRUE(pair.second->settings.isTrigger);
		EXPECT_TRUE(pair.second->settings.isStatic);
	}

	TEST_F(PropertyTarget, SlotCountFollowsTheKey) {
		GeometryAssets assets;
		auto two = spawnPair<StaticGeometryComponent>();
		auto none = spawnPair<StaticGeometryComponent>();
		::hg::discard = two.first->setStaticGeometry(assets.make(2u));
		::hg::discard = two.second->setStaticGeometry(assets.make(3u));

		auto key = Signal<acs::ComponentKey> { keyOf(two.first) };
		const auto view = buildView("Static Geometry Component", nmpt<const HierarchyComponent> { two.first }, targetOf(key));
		ASSERT_NE(view, nullptr);
		ASSERT_EQ(view->children()->size(), 2u);

		FieldHost host;
		host.show(view);
		EXPECT_EQ(materialRows(view)->children()->size(), 2u);

		key.set(keyOf(two.second));
		host.tick(std::chrono::seconds { 1 });
		EXPECT_EQ(materialRows(view)->children()->size(), 3u);

		key.set(keyOf(none.first));
		host.tick(std::chrono::seconds { 1 });
		EXPECT_EQ(materialRows(view)->children()->size(), 0u);
	}

	TEST_F(PropertyTarget, MaterialPickAfterASelectionChangeIsDropped) {
		AssetModule assetModule { *_engine };
		const auto material = assetModule.addMaterial("material-a");
		GeometryAssets assets;
		auto pair = spawnPair<StaticGeometryComponent>();
		::hg::discard = pair.first->setStaticGeometry(assets.make(1u));
		::hg::discard = pair.second->setStaticGeometry(assets.make(1u));

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Static Geometry Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);

		TestWindowManager::install();
		{
			FieldHost host;
			host.show(view);
			host.tick(std::chrono::seconds { 1 });
			host.reflow();
			const auto input = inputOf(view, "Material 1");
			ASSERT_NE(input, nullptr);
			const auto& manager = WindowManager::get();
			manager->registerWindow(host.window);

			const auto openAndPick = [&](const bool retarget_) {
				pressAt(host, middleOf(input));
				ASSERT_TRUE(manager->hasOpenPopup(host.window.get()));
				host.reflow();
				const auto item = findText(host.window->layers().back()->host.lock(), "material-a");
				ASSERT_NE(item, nullptr);
				if (retarget_) {
					key.set(keyOf(pair.second));
				}
				pressAt(host, middleOf(item));
			};

			openAndPick(true);
			EXPECT_FALSE(manager->hasOpenPopup(host.window.get()));
			EXPECT_TRUE(pair.first->getInstanceMaterials().empty());
			EXPECT_TRUE(pair.second->getInstanceMaterials().empty());

			/* The same clicks without a change do write, so the dropped pick was reached. */
			host.tick(std::chrono::seconds { 1 });
			host.reflow();
			openAndPick(false);
			manager->unregisterWindow(host.window.get());
		}
		WindowManager::destroy();

		EXPECT_TRUE(pair.first->getInstanceMaterials().empty());
		ASSERT_EQ(pair.second->getInstanceMaterials().size(), 1u);
		ASSERT_TRUE(pair.second->getInstanceMaterials()[0] != None);
		EXPECT_EQ(pair.second->getInstanceMaterials()[0]->getAssetGuid(), material);
	}

	TEST_F(GeometryFields, GainedSlotIsReadOnly) {
		GeometryAssets assets;
		auto pair = spawnPair<StaticGeometryComponent>();
		::hg::discard = pair.first->setStaticGeometry(assets.make(2u));

		const auto owner = make_sptr<uikit::TooltipService>();
		auto& tooltips = *owner;
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Static Geometry Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			false,
			owner
		);
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		host.tick(std::chrono::seconds { 1 });
		host.reflow();
		ASSERT_EQ(materialRows(view)->children()->size(), 2u);

		::hg::discard = pair.first->setStaticGeometry(assets.make(3u));
		host.tick(std::chrono::seconds { 1 });
		host.reflow();
		ASSERT_EQ(materialRows(view)->children()->size(), 3u);

		const auto added = Cast<uikit::InputText>(inputOf(view, "Material 3"));
		ASSERT_NE(added, nullptr);
		EXPECT_FALSE(added->isEditable());

		auto router = EventRouter {};
		router.addObserver(std::addressof(tooltips));
		router.registerWindow(host.window);
		expectReason(host, router, tooltips, added, "Only the first material can be changed for now.");
		router.removeObserver(std::addressof(tooltips));
	}

	TEST_F(PropertyTarget, SlotWithoutMaterialIsUnset) {
		GeometryAssets assets;
		auto pair = spawnPair<StaticGeometryComponent>();
		::hg::discard = pair.first->setStaticGeometry(assets.make(2u));
		ASSERT_TRUE(pair.first->getInstanceMaterials().empty());

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Static Geometry Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key)
		);
		ASSERT_NE(view, nullptr);
		ASSERT_EQ(view->children()->size(), 2u);

		FieldHost host;
		host.show(view);
		host.tick(std::chrono::seconds { 1 });
		host.reflow();

		const auto rows = materialRows(view);
		ASSERT_EQ(rows->children()->size(), 2u);
		const auto first = std::static_pointer_cast<hg::editor::ui::InputSelect>(inputOf(view, "Material 1"));
		const auto later = Cast<uikit::InputText>(inputOf(view, "Material 2"));
		ASSERT_TRUE(first && later);
		EXPECT_EQ(first->value(), "Unset");
		EXPECT_FALSE(later->isEditable());
		EXPECT_EQ(later->valueText()->getText(), "Unset");
	}

	TEST_F(GeometryFields, LaterSlotsAreReadOnly) {
		GeometryAssets assets;
		auto pair = spawnPair<StaticGeometryComponent>();
		::hg::discard = pair.first->setStaticGeometry(assets.make(3u));

		const auto owner = make_sptr<uikit::TooltipService>();
		auto& tooltips = *owner;
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView(
			"Static Geometry Component",
			nmpt<const HierarchyComponent> { pair.first },
			targetOf(key),
			false,
			owner
		);
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		host.tick(std::chrono::seconds { 1 });
		host.reflow();

		const auto mesh = std::static_pointer_cast<hg::editor::ui::InputSelect>(inputOf(view, "Mesh"));
		const auto first = std::static_pointer_cast<hg::editor::ui::InputSelect>(inputOf(view, "Material 1"));
		ASSERT_TRUE(mesh && first);
		EXPECT_TRUE(mesh->isEditable());
		EXPECT_TRUE(first->isEditable());
		EXPECT_FALSE(mesh->isChanged());
		EXPECT_FALSE(first->isChanged());

		auto router = EventRouter {};
		router.addObserver(std::addressof(tooltips));
		router.registerWindow(host.window);
		for (const auto* const label : { "Material 2", "Material 3" }) {
			const auto input = Cast<uikit::InputText>(inputOf(view, label));
			ASSERT_NE(input, nullptr) << label;
			EXPECT_FALSE(input->isEditable()) << label;
			EXPECT_FALSE(input->isChanged()) << label;
			expectReason(host, router, tooltips, input, "Only the first material can be changed for now.");
		}
		router.removeObserver(std::addressof(tooltips));
	}

	TEST_F(PropertyTarget, MaterialsBlockKeepsItsLayout) {
		GeometryAssets assets;
		auto two = spawnPair<StaticGeometryComponent>();
		::hg::discard = two.first->setStaticGeometry(assets.make(2u));

		auto key = Signal<acs::ComponentKey> { keyOf(two.first) };
		const auto view = buildView("Static Geometry Component", nmpt<const HierarchyComponent> { two.first }, targetOf(key));
		ASSERT_NE(view, nullptr);
		ASSERT_EQ(view->children()->size(), 2u);

		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(editor::ui::makeEditorTheme({}));
		const auto themed = make_sptr<uikit::ThemeProvider>();
		/* In a column the view keeps its own height. */
		const auto column = make_sptr<uikit::VerticalLayout>();
		column->addChild(view);
		themed->setChild(column);
		themed->setProviderThemes(::hg::move(themes));

		FieldHost host;
		host.show(themed);

		const auto layout = [&host]() {
			host.window->setClientSize(math::vec2 { 320.F, 400.F });
			ReflowState state;
			const LayoutContext context { math::vec2 { 0.F }, math::vec2 { 320.F, 400.F }, 1.F };
			ReflowEngine::tick(state, host.window, clone(context));
		};
		layout();

		const auto& size = editor::ui::editorTokens.size;
		const auto at = [&view](ref<const sptr<Widget>> widget_) {
			return widget_->getLayoutState().layoutOffset - view->getLayoutState().layoutOffset;
		};

		const auto rows = materialRows(view);
		ASSERT_EQ(rows->children()->size(), 2u);
		/* The first material row follows the mesh row like any other row. */
		EXPECT_FLOAT_EQ(at(childOf(rows, 0)).y, size.fieldHostHeight + size.rowGap);
		for (size_t i = 0; i < 2; ++i) {
			const auto row = Cast<uikit::FieldRow>(childOf(rows, i));
			ASSERT_NE(row, nullptr);
			const auto y = at(rows).y + (size.fieldHostHeight + size.rowGap) * static_cast<f32>(i);
			EXPECT_FLOAT_EQ(at(row).y, y) << "slot " << i;
			EXPECT_FLOAT_EQ(row->getLayoutState().layoutSize.y, size.fieldHostHeight) << "slot " << i;
			EXPECT_FLOAT_EQ(at(row->controlColumn()).x, size.fieldRowPadX + size.fieldRowLabelWidth + size.fieldRowGap)
				<< "slot " << i;
		}
		const auto height = 2.F * size.fieldHostHeight + size.rowGap;
		EXPECT_FLOAT_EQ(rows->getLayoutState().layoutSize.y, height);
		EXPECT_FLOAT_EQ(view->getLayoutState().layoutSize.y, at(rows).y + height);

		::hg::discard = two.first->setStaticGeometry(assets.make(0u));
		host.tick(std::chrono::seconds { 1 });
		layout();
		ASSERT_EQ(rows->children()->size(), 0u);
		EXPECT_FLOAT_EQ(rows->getLayoutState().layoutSize.y, 0.F);
		/* An empty list takes no gap: the mesh row is left alone. */
		EXPECT_FLOAT_EQ(view->getLayoutState().layoutSize.y, size.fieldHostHeight);
	}

	/**/

	namespace {
		ActorPair<PointLightComponent> spawnLit() {
			auto lit = spawnPair<PointLightComponent>();
			lit.first->setDistanceLimit(1.F);
			lit.second->setDistanceLimit(2.F);
			return lit;
		}

		sptr<service::PropertyTarget> targetOf(ref<Signal<acs::ComponentKey>> key_) {
			return make_sptr<service::PropertyTarget>(key_.source());
		}

		void hover(
			ref<FieldHost> host_,
			ref<EventRouter> router_,
			ref<uikit::TooltipService> tooltips_,
			ref<const sptr<Widget>> input_
		) {
			const auto& layout = input_->getLayoutState();
			router_.route(
				host_.window,
				engine::input::event::MouseMoveEvent {
					layout.layoutOffset + layout.layoutSize * 0.5F, math::fvec2 { 0.F }, 0u, 0u
				}
			);
			host_.now += std::chrono::seconds { 1 };
			tooltips_.tick(host_.now);
			host_.now += std::chrono::seconds { 1 };
			tooltips_.tick(host_.now);
		}

		void expectReason(
			ref<FieldHost> host_,
			ref<EventRouter> router_,
			ref<uikit::TooltipService> tooltips_,
			ref<const sptr<Widget>> input_,
			const std::string_view reason_
		) {
			ASSERT_NE(input_, nullptr) << reason_;
			hover(host_, router_, tooltips_, input_);
			ASSERT_TRUE(tooltips_.isOpen()) << reason_;
			EXPECT_NE(findText(host_.window->layers().back()->host.lock(), reason_), nullptr) << reason_;
		}

		sptr<Widget> buildView(
			const StringView debugName_,
			service::Property::selector_fn_arg subject_,
			ref<const sptr<service::PropertyTarget>> target_,
			const bool advanced_,
			ref<const sptr<uikit::TooltipService>> tooltips_
		) {
			auto properties = service::PropertyService {};
			service::initPropertyService(properties);

			auto found = Vector<nmpt<const service::Property>> {};
			std::visit([&](const auto subject) { properties.appendPropertiesFor(subject, found); }, subject_);
			for (const auto& property : found) {
				if (property->debugName == debugName_) {
					const auto context = service::PropertyContext { target_, tooltips_ };
					return advanced_ ? property->advanced->view(context) : property->view(context);
				}
			}
			return nullptr;
		}

		TransformSection buildSection(
			const StringView debugName_,
			service::Property::selector_fn_arg subject_,
			ref<const sptr<service::PropertyTarget>> target_
		) {
			auto section = TransformSection { .widget = buildView(debugName_, subject_, target_), .inputs = {} };
			if (section.widget == nullptr) {
				return section;
			}

			for (const auto* const label : { "Position", "Rotation", "Scale" }) {
				if (const auto vec = Cast<uikit::InputVec>(inputOf(section.widget, label)); vec != nullptr) {
					for (auto idx = 0u; idx < vec->axisCount(); ++idx) {
						section.inputs.emplace_back(vec->axis(idx));
					}
				}
			}
			return section;
		}

		std::array<f64, 9> transformOf(ref<HierarchyComponent> component_) {
			const auto location = component_.getLocalTransform().location().into();
			const auto rotation = component_.getLocalTransform().rotator().euler();
			const auto scale = component_.getLocalTransform().scale();
			return {
				static_cast<f64>(location.x), static_cast<f64>(location.y), static_cast<f64>(location.z),
				static_cast<f64>(rotation.x), static_cast<f64>(rotation.y), static_cast<f64>(rotation.z),
				static_cast<f64>(scale.x), static_cast<f64>(scale.y), static_cast<f64>(scale.z)
			};
		}

		void setTransform(ref<HierarchyComponent> component_, const f32 base_) {
			auto transform = component_.getLocalTransform();
			transform.location().setX(base_ + 1.F);
			transform.location().setY(base_ + 2.F);
			transform.location().setZ(base_ + 3.F);
			transform.rotator().setPitch(base_ + 4.F);
			transform.rotator().setYaw(base_ + 5.F);
			transform.rotator().setRoll(base_ + 6.F);
			transform.scale().setX(base_ + 7.F);
			transform.scale().setY(base_ + 8.F);
			transform.scale().setZ(base_ + 9.F);
			component_.setLocalTransform(transform);
		}

		void expectShown(ref<const TransformSection> section_, ref<HierarchyComponent> component_) {
			const auto expected = transformOf(component_);
			for (size_t i = 0; i < expected.size(); ++i) {
				const auto shown = i >= 3 && i < 6 ? degreesOf(expected[i]) : expected[i];
				EXPECT_EQ(section_.inputs[i]->value(), shown) << "input " << i;
			}
		}

		sptr<Widget> materialRows(ref<const sptr<Widget>> view_) {
			return childOf(view_, 1);
		}
	}

	TEST(AxisValues, WrongAxisStops) {
		auto rotator = math::Rotator {};
		EXPECT_DEATH(service::setAxis(rotator, 3u, 0.F), "a rotator has no such axis");

		auto vector = math::fvec3 {};
		EXPECT_DEATH(service::setAxis(vector, 3u, 0.), "a vector of three axes has no such axis");
	}
}
