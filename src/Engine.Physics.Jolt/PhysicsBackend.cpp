#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/RegisterTypes.h>

/**/

#include "PhysicsBackend.hpp"

/**/

import Engine.Asserts;
import Engine.Common;

using namespace hg::engine::physics;
using namespace hg;

PhysicsBackend::PhysicsBackend() noexcept :
	_registered(false),
	_width(0u) {}

PhysicsBackend::~PhysicsBackend() {
	destroy();
}

void PhysicsBackend::setup() {

	// A second setup() on the same instance is still a code error, the other instance case is a runtime one.
	assertrt(not _registered);

	if (JPH::Factory::sInstance != nullptr) {
		::hg::panic("Jolt is already registered by another PhysicsBackend.");
	}

	_registered = true;

	JPH::RegisterDefaultAllocator();
	JPH::Factory::sInstance = new JPH::Factory();

	JPH::RegisterTypes();
}

void PhysicsBackend::start(u32 width_) {
	_width = width_;
}

void PhysicsBackend::stop() {
	_width = 0u;
}

void PhysicsBackend::destroy() {

	if (not _registered) {
		return;
	}

	_registered = false;

	JPH::UnregisterTypes();

	delete std::exchange(JPH::Factory::sInstance, nullptr);
}

u32 PhysicsBackend::width() const noexcept {
	return _width;
}

ref<FiberJobSystem> PhysicsBackend::jobSystem() {

	// shortcut: no job system member until Task 5 defines FiberJobSystem, drop when it lands
	::hg::panic("PhysicsBackend::jobSystem() requires a started backend.");
}

bool PhysicsBackend::doublePrecision() noexcept {
	#if defined(JPH_DOUBLE_PRECISION)
	return true;
	#else
	return false;
	#endif
}
