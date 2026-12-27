#include "PhysicsSceneSystem.hpp"

import Engine.ACS;
import Engine.Core;
import Engine.Physics;
import Engine.Physics.Components;
import Engine.Physics.Jolt;
import Engine.Physics.Scene.Model;
import std;

using namespace hg::engine::physics;
using namespace hg;

/**/

static void registerTypeMappings(ref<PhysicsSceneRegistry> registry_);

/**/

PhysicsSceneSystem::PhysicsSceneSystem() {
	registerTypeMappings(_registry);
}

PhysicsSceneSystem::~PhysicsSceneSystem() = default;

ref<PhysicsSceneRegistry> PhysicsSceneSystem::getRegistry() noexcept {
	return _registry;
}

Opt<ref<PhysicsWorld>> PhysicsSceneSystem::world() noexcept {
	return _world.get() == nullptr ? None : Some(*_world);
}

ref<const PhysicsEvents> PhysicsSceneSystem::events() const noexcept {
	return _events;
}

void PhysicsSceneSystem::prepare() {

	// shortcut: the world origin is the universe origin until a spawn-point source exists (P7)
	_world = Physics::get()->backend().makeWorld({ .origin = math::WorldPosition {}, .limits = {} });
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

	_world.reset();
	_events = PhysicsEvents {};
	_readbackStats = ReadbackStats {};
}

void PhysicsSceneSystem::broadcast(scene::SceneBroadcastFlags) {}

void PhysicsSceneSystem::update(scene::SceneUpdateFlags) {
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

	_readbackStats = ReadbackStats {};
	if (_world == nullptr) {
		return;
	}

	_world->drainEvents(_events);
	for (const auto body : _world->movedBodies()) {

		const auto tracked = _bodies.find(body);
		if (tracked == _bodies.end()) {
			continue;
		}

		const auto transform = _world->transform(body);
		const auto& p = transform.first.asDouble();
		const auto& q = transform.second._quat;

		// shortcut: narrows the double world position to the float component location, upgrade with W07.2
		tracked->second.component->setRelativeLocationAndRotator(
			math::Location { static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) },
			math::Rotator { math::fquaternion { q.x, q.y, q.z, q.w } }
		);
		++_readbackStats.visited;
	}
}

void PhysicsSceneSystem::postprocess(scene::ScenePostProcessFlags) {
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

	for (auto& [body, tracked] : _bodies) {
		if (auto* const component = table_.lookup(reinterpret_cast<ptr<const std::byte>>(tracked.component)); component != nullptr) {
			tracked.component = reinterpret_cast<ptr<SceneComponent>>(component);
		}
	}
}

void PhysicsSceneSystem::trackBody(const BodyHandle body_, ref<SceneComponent> component_, const MotionType motion_) {
	_bodies.insert_or_assign(body_, TrackedBody { std::addressof(component_), motion_ });
}

void PhysicsSceneSystem::untrackBody(const BodyHandle body_) {
	_bodies.erase(body_);
}

PhysicsSceneSystem::ReadbackStats PhysicsSceneSystem::readbackStats() const noexcept {
	return _readbackStats;
}

void registerTypeMappings(ref<PhysicsSceneRegistry> registry_) {

	registry_.addTypeMapping<BoxShapeCollisionComponent, BoxShapeCollisionModel>();
	registry_.addTypeMapping<SphereShapeCollisionComponent, SphereShapeCollisionModel>();
}
