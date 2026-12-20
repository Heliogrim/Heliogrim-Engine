#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/RegisterTypes.h>
#include "FiberJobSystem.hpp"

/**/

#include "PhysicsBackend.hpp"

/**/

import Engine.Asserts;
import Engine.Common;
import Engine.Scheduler;

using namespace hg::engine::physics;
using namespace hg;

PhysicsBackend::PhysicsBackend() noexcept :
	_registered(false),
	_width(0u),
	_jobSystem(nullptr) {}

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

	::hg::assertrt(_jobSystem == nullptr);

	auto scheduler = Scheduler::get();
	if (not scheduler.has_value()) {
		::hg::panic("PhysicsBackend::start() requires a running scheduler.");
	}

	_jobSystem = make_uptr<FiberJobSystem>(scheduler.value(), width_);
	_width = width_;
}

void PhysicsBackend::stop() {
	_jobSystem.reset();
	_width = 0u;
}

void PhysicsBackend::destroy() {

	_jobSystem.reset();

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

	if (_jobSystem == nullptr) {
		::hg::panic("PhysicsBackend::jobSystem() requires a started backend.");
	}

	return *_jobSystem;
}

bool PhysicsBackend::doublePrecision() noexcept {
	#if defined(JPH_DOUBLE_PRECISION)
	return true;
	#else
	return false;
	#endif
}
