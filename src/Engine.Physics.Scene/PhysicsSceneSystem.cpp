#include <Jolt/Jolt.h>

#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <Engine.Physics.Jolt/LayerHooks.hpp>

/**/

#include "PhysicsSceneSystem.hpp"

import Engine.ACS;
import Engine.Core;
import Engine.Physics;
import Engine.Physics.Components;
import Engine.Physics.Scene.Model;

using namespace hg::engine::physics;
using namespace hg;

/**/

static void registerTypeMappings(ref<PhysicsSceneRegistry> registry_);

namespace {
	// shortcut: the scene system owns the Jolt system and must be cleaned up before Physics::destroy(), ownership moves to the backend with the world seam (Task 11)
	/* The hooks have to outlive the system that references them. */
	struct PhysicsSystemHolder {
		JphPhysicsSystemHooks hooks;
		JPH::PhysicsSystem system;
	};
}

/**/

PhysicsSceneSystem::PhysicsSceneSystem() = default;

PhysicsSceneSystem::~PhysicsSceneSystem() = default;

ref<PhysicsSceneRegistry> PhysicsSceneSystem::getRegistry() noexcept {
	return _registry;
}

Opt<ref<JPH::PhysicsSystem>> PhysicsSceneSystem::getPhysicsSystem() noexcept {
	return _physicsSystem.is_null() ? None : Some(*_physicsSystem);
}

Opt<ref<JPH::BodyInterface>> PhysicsSceneSystem::getJoltBodyInterface() noexcept {
	return _bodyInterface;
}

void PhysicsSceneSystem::prepare() {

	constexpr auto global_max_rigid_bodies = 1024;
	constexpr auto global_mutex_rigid_count = 0;
	constexpr auto global_max_body_pairs = 65536;
	constexpr auto global_max_contacts = 10240;

	auto* holder = new PhysicsSystemHolder {};
	holder->system.Init(
		global_max_rigid_bodies,
		global_mutex_rigid_count,
		global_max_body_pairs,
		global_max_contacts,
		holder->hooks.getInterface<BroadPhaseLayerImpl>(),
		holder->hooks.getInterface<ObjectVsBroadPhaseLayerFilterImpl>(),
		holder->hooks.getInterface<ObjectLayerPairFilterImpl>()
	);

	_physicsSystem = UniqueRef { [holder](ref<JPH::PhysicsSystem>) { delete holder; }, holder->system };
	_bodyInterface = Some(_physicsSystem->GetBodyInterface());

	registerTypeMappings(_registry);
}

void PhysicsSceneSystem::cleanup() {

	for (auto& storage : _registry.getTypeStorages()) {
		storage->forEachMut(
			[this](ref<PhysicsSceneSystemModel> model_) {
				if (model_.owner() == nullptr) {
					return;
				}

				model_.destroy(*this);
			}
		);
		storage->remove([]([[maybe_unused]] ref<const PhysicsSceneSystemModel> _) static { return true; });
	}

	_bodyInterface.reset();
	_physicsSystem.release();
}

void PhysicsSceneSystem::broadcast(scene::SceneBroadcastFlags flags_) {}

void PhysicsSceneSystem::update(scene::SceneUpdateFlags flags_) {
	for (auto& storage : _registry.getTypeStorages()) {
		storage->forEachMut(
			[this](ref<PhysicsSceneSystemModel> model_) {
				if (model_.owner() == nullptr) {
					return;
				}

				model_.update(*this);
			}
		);
	}
}

void PhysicsSceneSystem::readback() {
	for (auto& storage : _registry.getTypeStorages()) {
		storage->forEachMut([this](ref<PhysicsSceneSystemModel> model_) { model_.readback(*this); });
	}
}

void PhysicsSceneSystem::postprocess(scene::ScenePostProcessFlags flags_) {
	for (auto& storage : _registry.getTypeStorages()) {
		storage->remove(
			[](ref<const PhysicsSceneSystemModel> model_) static {
				return model_.owner() == nullptr;
			}
		);
	}
}

void PhysicsSceneSystem::add(const ptr<const MetaClass> meta_, std::span<const ptr<SceneComponent>> batch_) {
	for (const auto& mapping : _registry.getTypeMappings()) {

		if (mapping.first != meta_) {
			continue;
		}

		auto& storage = _registry.findTypeStorage(mapping.second).value();
		for (auto* const sceneComponent : batch_) {
			auto model = storage.add(*sceneComponent);
			model->create(*this);
		}
	}
}

void PhysicsSceneSystem::remove(const ptr<const MetaClass> meta_, std::span<const ptr<const SceneComponent>> batch_) {
	for (const auto& mapping : _registry.getTypeMappings()) {

		if (mapping.first != meta_) {
			continue;
		}

		auto& storage = _registry.findTypeStorage(mapping.second).value();
		storage.forEachMut(
			[this, &batch_](ref<PhysicsSceneSystemModel> model_) {
				if (not std::ranges::contains(batch_, model_.owner().get())) {
					return;
				}

				model_.destroy(*this);
			}
		);
	}
}

void PhysicsSceneSystem::clear() {
	for (auto& storage : _registry.getTypeStorages()) {
		storage->forEachMut(
			[this](ref<PhysicsSceneSystemModel> model_) {
				if (model_.owner() == nullptr) {
					return;
				}

				model_.destroy(*this);
			}
		);
	}
}

/**/

void PhysicsSceneSystem::relocate(ref<const acs::RelocationTable> table_) {
	for (auto& storage : _registry.getTypeStorages()) {
		storage->forEachMut([&table_](ref<PhysicsSceneSystemModel> model_) { model_.relocate(table_); });
	}
}

void registerTypeMappings(ref<PhysicsSceneRegistry> registry_) {

	registry_.addTypeMapping<BoxShapeCollisionComponent, BoxShapeCollisionModel>();
	registry_.addTypeMapping<SphereShapeCollisionComponent, SphereShapeCollisionModel>();
}
