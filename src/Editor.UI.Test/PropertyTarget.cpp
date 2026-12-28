#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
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
	namespace {
		/* An actor in a volatile domain with two components of one type. */
		template <class Component_>
		struct ActorPair {
			VolatileActor<> actor;
			ptr<Component_> first;
			ptr<Component_> second;
		};

		template <class Component_>
		[[nodiscard]] ActorPair<Component_> spawnPair() {
			auto& registry = *ActorModule::get()->getRegistry();
			auto created = CreateActor();
			::hg::discard = created->addComponent<HierarchyComponent>();
			auto* const first = &created->addComponent<Component_>().value();
			auto* const second = &created->addComponent<Component_>().value();

			auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
			return { VolatileActor<> { std::move(moved) }, first, second };
		}

		/* The inputs of a transform section, in grid order. */
		struct TransformSection {
			sptr<Widget> widget;
			std::vector<sptr<uikit::InputFloat>> inputs;
		};

		/* A registry of its own; the test engine has no asset module. */
		struct GeometryAssets {
			GeometryAssets() {
				registry.setup();
			}

			assets::AssetRegistry registry {};
			size_t made = 0u;

			[[nodiscard]] StaticGeometryAssetHandle make(const size_t materialCount_) {
				const auto guid = generate_asset_guid();
				// The registry refuses a second asset at the same url
				const auto name = std::format("geometry-{}", ++made);
				auto materials = AutoArray<AssetGuid> {};
				for (auto idx = size_t { 0u }; idx < materialCount_; ++idx) {
					materials.push_back(AssetGuid {});
				}

				auto concrete = Arci<assets::StaticGeometry>::create(
					AssetGuid { guid },
					StringView { name.c_str() },
					assets::AssetReferenceUrl { engine::storage::ArchiveUrl {} },
					assets::AssetUrl { assets::AssetPath { "test" }, assets::AssetName { name.c_str() } },
					Vector<fs::Url> {},
					std::move(materials)
				);
				EXPECT_TRUE(registry.insert(assets::system::AssetDescriptor { concrete->arci_from_this<assets::Asset>() }));

				auto database = AssetDatabase { nmpt<assets::IAssetRegistry> { &registry } };
				return database.find<StaticGeometryAssetHandle>(guid).value;
			}
		};

		[[nodiscard]] ActorPair<PointLightComponent> spawnLit();

		[[nodiscard]] sptr<service::PropertyTarget> targetOf(ref<Signal<acs::ComponentKey>> key_);

		[[nodiscard]] sptr<Widget> buildView(
			const StringView debugName_,
			service::Property::selector_fn_arg subject_,
			ref<const sptr<service::PropertyTarget>> target_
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
		[[nodiscard]] sptr<uikit::InputFloat> floatAt(
			ref<const sptr<Widget>> view_,
			const size_t line_,
			const size_t column_
		);

		/* A toggle row is a label and a box around the toggle. */
		[[nodiscard]] sptr<uikit::InputToggle> toggleAt(ref<const sptr<Widget>> view_, const size_t line_);

		void toggle(ref<uikit::InputToggle> input_, const bool value_);

		/* A click on the content the toggle shows. */
		void click(ref<uikit::InputToggle> input_);

		/* The material rows of the static geometry section. */
		[[nodiscard]] sptr<Widget> materialRows(ref<const sptr<Widget>> view_);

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
		expectShown(section, *lit.first);

		key.set(keyOf(lit.second));
		host.tick();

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
		key.set(keyOf(lit.second));
		host.tick();
		const std::array<StringView, 9> texts { "31", "32", "33", "34", "35", "36", "37", "38", "39" };
		for (size_t i = 0; i < texts.size(); ++i) {
			type(*section.inputs[i], texts[i]);
		}

		EXPECT_EQ(transformOf(*lit.first), untouched);
		EXPECT_EQ(transformOf(*lit.second), (std::array<f64, 9> { 31., 32., 33., 34., 35., 36., 37., 38., 39. }));
	}

	TEST_F(PropertyTarget, TypedTransformIsATeleport) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto section = buildSection("Component :: Transform", nmpt<const HierarchyComponent> { lit.first }, targetOf(key));
		ASSERT_EQ(section.inputs.size(), 9u);

		FieldHost host;
		host.show(section.widget);

		auto& registry = *ActorModule::get()->getRegistry();
		const auto teleported = [&registry](ref<const HierarchyComponent> component_) {
			const auto now = registry.changes().now();
			const auto seen = acs::ChangeNumber { now.value - 1uLL };
			return registry.teleports().teleportedSince(component_, seen, now);
		};

		{
			static_cast<void>(registry.changes().advance());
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

			static_cast<void>(registry.changes().advance());
			EXPECT_FALSE(teleported(root));

			type(*rootSection.inputs[0], "9");

			EXPECT_TRUE(teleported(root));
		}
	}

	TEST_F(PropertyTarget, ActorRotationIsLive) {
		auto lit = spawnLit();
		auto& root = *lit.actor->getRootComponent();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.actor.get()) };
		const auto section = buildSection("Actor :: Transform", nmpt<const Actor> { lit.actor.get() }, targetOf(key));
		ASSERT_EQ(section.inputs.size(), 6u);

		FieldHost host;
		host.show(section.widget);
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

		EXPECT_EQ(section.inputs[0]->value(), 1.0);
		EXPECT_EQ(section.inputs[1]->value(), 2.0);
		EXPECT_EQ(section.inputs[2]->value(), 3.0);

		/* A root has no parent, so its universe and local rotation are equal. */
		const auto rotation = root.getUniverseRotator().euler();
		EXPECT_EQ(section.inputs[3]->value(), static_cast<f64>(rotation.x));
		EXPECT_EQ(section.inputs[4]->value(), static_cast<f64>(rotation.y));
		EXPECT_EQ(section.inputs[5]->value(), static_cast<f64>(rotation.z));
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

	TEST_F(PropertyTarget, SkyboxWithoutGeometryShowsAnEmptyDisabledField) {
		auto pair = spawnPair<SkyboxComponent>();
		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Skybox Component :: Geometry", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		host.reflow();

		const auto input = std::static_pointer_cast<uikit::InputText>(childOf(childOf(view, 0), 1));
		EXPECT_FALSE(input->isEnabled());
		EXPECT_TRUE(input->valueText()->getText().empty());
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

		FieldHost host;
		host.show(view);
		EXPECT_EQ(floatAt(view, 0, 1)->value(), 2.0);
		EXPECT_FALSE(toggleAt(view, 1)->value());

		key.set(keyOf(pair.second));
		host.tick(std::chrono::seconds { 1 });

		EXPECT_EQ(floatAt(view, 0, 1)->value(), 4.0);
		EXPECT_FALSE(floatAt(view, 0, 1)->isEditable());
		for (size_t i = 1; i <= 3; ++i) {
			EXPECT_EQ(floatAt(view, 2, i)->value(), static_cast<f64>(3 + i)) << "offset " << i;
			EXPECT_FALSE(floatAt(view, 2, i)->isEditable()) << "offset " << i;
		}
		EXPECT_TRUE(toggleAt(view, 1)->value());
		EXPECT_TRUE(toggleAt(view, 3)->value());
		EXPECT_TRUE(toggleAt(view, 4)->value());
		EXPECT_TRUE(toggleAt(view, 1)->isEnabled());
		EXPECT_TRUE(toggleAt(view, 3)->isEnabled());
		EXPECT_TRUE(toggleAt(view, 4)->isEnabled());
	}

	TEST_F(PropertyTarget, ToggleWritesToTheCurrentComponent) {
		auto pair = spawnPair<CameraComponent>();
		for (auto* const camera : { pair.first, pair.second }) {
			camera->lockAspectRatio(false);
			camera->setProjectMode(graphics::CameraProjectionMode::ePerspective);
			camera->setViewMode(graphics::CameraViewMode::eFirstPerson);
		}

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Camera Component", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		key.set(keyOf(pair.second));
		host.tick();
		click(*toggleAt(view, 1));
		toggle(*toggleAt(view, 3), true);
		toggle(*toggleAt(view, 4), true);

		EXPECT_FALSE(pair.first->isAspectLocked());
		EXPECT_EQ(pair.first->getProjectMode(), graphics::CameraProjectionMode::ePerspective);
		EXPECT_EQ(pair.first->getViewMode(), graphics::CameraViewMode::eFirstPerson);
		EXPECT_TRUE(pair.second->isAspectLocked());
		EXPECT_EQ(pair.second->getProjectMode(), graphics::CameraProjectionMode::eOrthographic);
		EXPECT_EQ(pair.second->getViewMode(), graphics::CameraViewMode::eLookAt);
	}

	TEST_F(PropertyTarget, LightLuminanceKeepsItsLimits) {
		auto pair = spawnPair<DirectionalLightComponent>();
		pair.first->setLuminance(math::fvec3 { 0.125F, 0.25F, 0.5F });
		pair.second->setLuminance(math::fvec3 { 0.625F, 0.75F, 0.875F });

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Directional Light Component :: Lighting", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);
		key.set(keyOf(pair.second));
		host.tick();

		for (size_t i = 1; i <= 3; ++i) {
			const auto limits = floatAt(view, 0, i)->getDataAttributes().valueOf<attr::InputData::limits>();
			EXPECT_EQ(limits.x, 0.F) << "channel " << i;
			EXPECT_EQ(limits.y, 1.F) << "channel " << i;
		}
		EXPECT_EQ(floatAt(view, 0, 1)->value(), 0.625);

		type(*floatAt(view, 0, 2), "0.375");
		EXPECT_EQ(pair.first->getLuminance().g, 0.25F);
		EXPECT_EQ(pair.second->getLuminance().r, 0.625F);
		EXPECT_EQ(pair.second->getLuminance().g, 0.375F);
		EXPECT_EQ(pair.second->getLuminance().b, 0.875F);

		pair.second->setLuminance(math::fvec3 { 2.5F, 0.375F, 0.875F });
		host.tick(std::chrono::seconds { 1 });

		EXPECT_EQ(floatAt(view, 0, 1)->value(), 2.5);
		EXPECT_FALSE(floatAt(view, 0, 1)->styleStates() & InteractiveStateFlagBits::eInvalid);
	}

	TEST_F(PropertyTarget, PointLightFieldsAreDisabled) {
		auto lit = spawnLit();
		lit.first->setLuminance(math::fvec3 { 1.F, 2.F, 3.F });
		lit.second->setLuminance(math::fvec3 { 4.F, 5.F, 6.F });
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto view = buildView("Point Light Component :: Lighting", nmpt<const HierarchyComponent> { lit.first }, targetOf(key));
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);

		for (size_t i = 1; i <= 3; ++i) {
			const auto limits = floatAt(view, 0, i)->getDataAttributes().valueOf<attr::InputData::limits>();
			EXPECT_EQ(limits.y, 255.F) << "channel " << i;
			EXPECT_FALSE(floatAt(view, 0, i)->isEditable()) << "channel " << i;
			EXPECT_EQ(floatAt(view, 0, i)->value(), static_cast<f64>(i)) << "channel " << i;
		}
		EXPECT_FALSE(floatAt(view, 1, 1)->isEditable());
		EXPECT_EQ(floatAt(view, 1, 1)->value(), 1.0);

		key.set(keyOf(lit.second));
		host.tick();

		EXPECT_EQ(floatAt(view, 1, 1)->value(), 2.0);
		for (size_t i = 1; i <= 3; ++i) {
			EXPECT_EQ(floatAt(view, 0, i)->value(), static_cast<f64>(3 + i)) << "channel " << i;
		}
	}

	TEST_F(PropertyTarget, SpotLightFieldsAreReadOnly) {
		auto pair = spawnPair<SpotLightComponent>();
		auto& light = *pair.first;
		light.setLuminance(math::fvec3 { 1.F, 2.F, 3.F });
		light.setDistanceLimit(4.F);
		light.setInnerCone(5.F);
		light.setOuterCone(6.F);

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Spot Light Component :: Lighting", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);

		const std::array<std::pair<size_t, size_t>, 6> fields { { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 1 }, { 2, 1 }, { 3, 1 } } };
		for (size_t i = 0; i < fields.size(); ++i) {
			const auto input = floatAt(view, fields[i].first, fields[i].second);
			EXPECT_EQ(input->value(), static_cast<f64>(1 + i)) << "field " << i;
			EXPECT_FALSE(input->isEditable()) << "field " << i;
		}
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
		const auto view = buildView("Box Shape Collision :: Physics", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);

		FieldHost host;
		host.show(view);

		for (size_t i = 1; i <= 3; ++i) {
			EXPECT_EQ(floatAt(view, 0, i)->value(), static_cast<f64>(i)) << "extent " << i;
		}
		EXPECT_TRUE(toggleAt(view, 1)->value());
		EXPECT_FALSE(toggleAt(view, 2)->value());

		key.set(keyOf(pair.second));
		host.tick(std::chrono::seconds { 1 });

		for (size_t i = 1; i <= 3; ++i) {
			EXPECT_EQ(floatAt(view, 0, i)->value(), static_cast<f64>(3 + i)) << "extent " << i;
		}
		EXPECT_FALSE(toggleAt(view, 1)->value());
		EXPECT_TRUE(toggleAt(view, 2)->value());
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
		ASSERT_EQ(childOf(view, 1)->children()->size(), 2u);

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

	TEST_F(PropertyTarget, SlotWithoutMaterialIsUnset) {
		GeometryAssets assets;
		auto pair = spawnPair<StaticGeometryComponent>();
		::hg::discard = pair.first->setStaticGeometry(assets.make(2u));
		ASSERT_TRUE(pair.first->getInstanceMaterials().empty());

		auto key = Signal<acs::ComponentKey> { keyOf(pair.first) };
		const auto view = buildView("Static Geometry Component", nmpt<const HierarchyComponent> { pair.first }, targetOf(key));
		ASSERT_NE(view, nullptr);
		ASSERT_EQ(childOf(view, 1)->children()->size(), 2u);

		FieldHost host;
		host.show(view);
		host.tick(std::chrono::seconds { 1 });

		const auto rows = materialRows(view);
		ASSERT_EQ(rows->children()->size(), 2u);
		EXPECT_EQ(std::static_pointer_cast<hg::editor::ui::InputSelect>(childOf(childOf(rows, 0), 1))->value(), "Unset");
		EXPECT_EQ(std::static_pointer_cast<uikit::Text>(childOf(childOf(rows, 1), 1))->getText(), "Unset");
	}

	TEST_F(PropertyTarget, MaterialsBlockKeepsItsLayout) {
		GeometryAssets assets;
		auto two = spawnPair<StaticGeometryComponent>();
		::hg::discard = two.first->setStaticGeometry(assets.make(2u));

		auto key = Signal<acs::ComponentKey> { keyOf(two.first) };
		const auto view = buildView("Static Geometry Component", nmpt<const HierarchyComponent> { two.first }, targetOf(key));
		ASSERT_NE(view, nullptr);
		ASSERT_EQ(childOf(view, 1)->children()->size(), 2u);

		FieldHost host;
		host.show(view);

		/*
		 * Three columns of 100, rows of 40, padding and gap of 4: 3 * 100 + 2 * 4 + 2 * 4
		 * The first column is a third next to one gap instead of two, which shifts the other two by 4/3 and 2/3
		 */
		const auto layout = [&host]() {
			host.window->setClientSize(math::vec2 { 316.F, 400.F });
			ReflowState state;
			const LayoutContext context { math::vec2 { 0.F }, math::vec2 { 316.F, 400.F }, 1.F };
			ReflowEngine::tick(state, host.window, clone(context));
		};
		layout();

		const auto block = childOf(view, 1);
		const auto at = [&block](ref<const sptr<Widget>> widget_) {
			return widget_->getLayoutState().layoutOffset - block->getLayoutState().layoutOffset;
		};

		const auto materials = childOf(childOf(block, 0), 0);
		EXPECT_FLOAT_EQ(at(materials).x, 4.F);
		EXPECT_FLOAT_EQ(at(materials).y + materials->getLayoutState().layoutSize.y * 0.5F, 24.F);

		const auto rows = materialRows(view);
		ASSERT_EQ(rows->children()->size(), 2u);
		for (size_t i = 0; i < 2; ++i) {
			const auto label = childOf(childOf(rows, i), 0);
			const auto field = childOf(childOf(rows, i), 1);
			const auto y = 4.F + 44.F * static_cast<f32>(i);
			/* Not 108 and 212: the first column lies next to one gap instead of two, which shifts the other two */
			EXPECT_NEAR(at(label).x, 108.F + 4.F / 3.F, 0.01F) << "slot " << i;
			EXPECT_FLOAT_EQ(at(label).y, y) << "slot " << i;
			EXPECT_NEAR(at(field).x, 212.F + 2.F / 3.F, 0.01F) << "slot " << i;
			EXPECT_FLOAT_EQ(at(field).y, y) << "slot " << i;
		}
		EXPECT_FLOAT_EQ(block->getLayoutState().layoutSize.y, 92.F);

		::hg::discard = two.first->setStaticGeometry(assets.make(0u));
		host.tick(std::chrono::seconds { 1 });
		layout();
		ASSERT_EQ(rows->children()->size(), 0u);
		EXPECT_FLOAT_EQ(block->getLayoutState().layoutSize.y, 48.F);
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

		sptr<Widget> buildView(
			const StringView debugName_,
			service::Property::selector_fn_arg subject_,
			ref<const sptr<service::PropertyTarget>> target_
		) {
			auto properties = service::PropertyService {};
			service::initPropertyService(properties);

			auto found = Vector<nmpt<const service::Property>> {};
			std::visit([&](const auto subject) { properties.appendPropertiesFor(subject, found); }, subject_);
			for (const auto& property : found) {
				if (property->debugName == debugName_) {
					return property->view(target_);
				}
			}
			return nullptr;
		}

		TransformSection buildSection(
			const StringView debugName_,
			service::Property::selector_fn_arg subject_,
			ref<const sptr<service::PropertyTarget>> target_
		) {
			/* A grid row is a label and three inputs. */
			auto section = TransformSection { .widget = buildView(debugName_, subject_, target_), .inputs = {} };
			if (section.widget == nullptr) {
				return section;
			}

			auto index = 0;
			for (const auto& child : *section.widget->children()) {
				if (index++ % 4 != 0) {
					section.inputs.push_back(std::static_pointer_cast<uikit::InputFloat>(child));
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
				EXPECT_EQ(section_.inputs[i]->value(), expected[i]) << "input " << i;
			}
		}

		sptr<uikit::InputFloat> floatAt(
			ref<const sptr<Widget>> view_,
			const size_t line_,
			const size_t column_
		) {
			return std::static_pointer_cast<uikit::InputFloat>(childOf(childOf(view_, line_), column_));
		}

		sptr<uikit::InputToggle> toggleAt(ref<const sptr<Widget>> view_, const size_t line_) {
			return std::static_pointer_cast<uikit::InputToggle>(childOf(childOf(childOf(view_, line_), 1), 0));
		}

		void toggle(ref<uikit::InputToggle> input_, const bool value_) {
			input_.setValue(value_);
			input_.updateValueAndValidity(true, true);
		}

		void click(ref<uikit::InputToggle> input_) {
			::hg::discard = input_.children()->getChild()->invokeOnMouseButtonUp(
				engine::input::event::MouseButtonEvent { math::ivec2 { 0 }, 0u, false, 0u }
			);
		}

		sptr<Widget> materialRows(ref<const sptr<Widget>> view_) {
			return childOf(childOf(view_, 1), 1);
		}
	}
}
