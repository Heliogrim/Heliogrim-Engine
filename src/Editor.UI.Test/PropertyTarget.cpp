#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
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

		[[nodiscard]] ActorPair<PointLightComponent> spawnLit();

		[[nodiscard]] sptr<service::PropertyTarget> targetOf(ref<Signal<acs::ComponentKey>> key_);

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

	TEST_F(PropertyTarget, ReadOnlyFieldIsDisabled) {
		auto lit = spawnLit();
		auto key = Signal<acs::ComponentKey> { keyOf(lit.first) };
		const auto input = uikit::makeInputFloat();
		bindField<PointLightComponent>(*input, targetOf(key), readDistance);

		FieldHost host;
		host.show(input);
		EXPECT_EQ(input->value(), 1.0);
		EXPECT_FALSE(input->isEnabled());

		key.set(acs::ComponentKey {});
		host.tick();
		key.set(keyOf(lit.first));
		host.tick();

		EXPECT_EQ(input->value(), 1.0);
		EXPECT_FALSE(input->isEnabled());
	}

	TEST_F(PropertyTarget, NoSubjectGivesTheDefaultKey) {
		EXPECT_EQ(keyOf(nmpt<const Actor> {}), acs::ComponentKey {});
		EXPECT_EQ(keyOf(nmpt<const HierarchyComponent> {}), acs::ComponentKey {});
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
	}
}
