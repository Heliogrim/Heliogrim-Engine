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
	if (_nestedStale) {
		rebuildNested();
	}

	const auto& moved = _world->movedBodies();
	for (const auto body : moved) {

		const auto tracked = _bodies.find(body);
		if (tracked == _bodies.end() || tracked->second.nested) {
			continue;
		}

		writePose(body, *tracked->second.component);
	}

	// writing a parent drags its children, so these go last and also when they rest
	const auto hasMoved = [this](const BodyHandle body_) { return _world->hasMoved(body_); };
	for (const auto& nested : _nested) {
		if (hasMoved(nested.body) || std::ranges::any_of(nested.ancestors, hasMoved)) {
			writePose(nested.body, *_bodies.find(nested.body)->second.component);
		}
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

void PhysicsSceneSystem::rebuildNested() {

	_nestedStale = false;
	if (_nested.empty()) {
		return;
	}

	auto movable = DenseMap<ptr<const HierarchyComponent>, BodyHandle> {};
	for (const auto& [body, tracked] : _bodies) {
		if (tracked.motion != MotionType::eStatic) {
			movable.insert_or_assign(tracked.component, body);
		}
	}

	for (auto& nested : _nested) {

		nested.ancestors.clear();
		const auto* component = _bodies.find(nested.body)->second.component->getParentComponent();
		for (; component != nullptr; component = component->getParentComponent()) {
			if (const auto ancestor = movable.find(component); ancestor != movable.end()) {
				nested.ancestors.push_back(ancestor->second);
			}
		}
	}

	// a body has all ancestors of its ancestor and that one, so this puts every ancestor first
	std::ranges::sort(_nested, {}, [](ref<const NestedBody> nested_) { return nested_.ancestors.size(); });
}

void PhysicsSceneSystem::writePose(const BodyHandle body_, ref<SceneComponent> component_) {

	const auto transform = _world->transform(body_);
	const auto& p = transform.first.asDouble();
	const auto& q = transform.second._quat;

	// shortcut: narrows the double world position to the float component location, upgrade with W07.2
	component_.setRelativeLocationAndRotator(
		math::Location { static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) },
		math::Rotator { math::fquaternion { q.x, q.y, q.z, q.w } }
	);
	++_readbackStats.visited;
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
	const auto nested = motion_ == MotionType::eDynamic && component_.getParentComponent() != nullptr;
	_bodies.insert_or_assign(body_, TrackedBody { .component = std::addressof(component_), .motion = motion_, .nested = nested });

	if (nested) {
		_nested.emplace_back(body_, Vector<BodyHandle> {});
	}
	_nestedStale = true;
}

void PhysicsSceneSystem::untrackBody(const BodyHandle body_) {
	const auto tracked = _bodies.find(body_);
	if (tracked == _bodies.end()) {
		return;
	}

	// shortcut: scans all nested bodies, index them when removing many of them shows in a profile
	if (tracked->second.nested) {
		std::erase_if(_nested, [body_](ref<const NestedBody> nested_) { return nested_.body == body_; });
	}
	_bodies.erase(tracked);
	_nestedStale = true;
}

PhysicsSceneSystem::ReadbackStats PhysicsSceneSystem::readbackStats() const noexcept {
	return _readbackStats;
}

void registerTypeMappings(ref<PhysicsSceneRegistry> registry_) {

	registry_.addTypeMapping<BoxShapeCollisionComponent, BoxShapeCollisionModel>();
	registry_.addTypeMapping<SphereShapeCollisionComponent, SphereShapeCollisionModel>();
}
