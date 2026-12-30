#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/Mutex.h>
#include <Jolt/RegisterTypes.h>

/**/

#include "FiberJobSystem.hpp"
#include "PhysicsWorld.hpp"
#include "ShapeFactory.hpp"

/**/

#include "PhysicsBackend.hpp"

/**/

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Scheduler;

using namespace hg::engine::physics;
using namespace hg;

namespace {
	/** Jolt's jobs also run on plain threads in tests. */
	void yieldJob();
}

PhysicsBackend::PhysicsBackend() :
	_registered(false),
	_width(0u),
	_jobSystem(nullptr),
	_shapes(make_uptr<ShapeFactory>()),
	_liveWorlds(0u) {}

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

	// Before the first world: a mutex keeps the hooks it was constructed with.
	JPH::InstallThreadingHooks<concurrent::FiberMutex, concurrent::FiberSharedMutex>(&yieldJob);

	JPH::RegisterDefaultAllocator();
	JPH::Factory::sInstance = new JPH::Factory();

	JPH::RegisterTypes();
}

void PhysicsBackend::start(const u32 width_) {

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

	// A live world would outlive Jolt's type registry and factory.
	::hg::assertrt(_liveWorlds == 0u);
	::hg::assertrt(_shapes->liveShapes() == 0u);

	_jobSystem.reset();

	if (not _registered) {
		return;
	}

	_registered = false;

	JPH::UnregisterTypes();

	delete std::exchange(JPH::Factory::sInstance, nullptr);
}

UniquePtr<PhysicsWorld> PhysicsBackend::makeWorld(ref<const PhysicsWorldDesc> desc_) {

	if (desc_.policy != OriginPolicy::eFixed) {
		::hg::panic("PhysicsBackend::makeWorld() does not implement OriginPolicy::ePerRegion.");
	}

	if (not _registered) {
		::hg::panic("PhysicsBackend::makeWorld() requires a set up backend.");
	}

	return make_uptr<PhysicsWorld>(*this, desc_);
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

ref<ShapeFactory> PhysicsBackend::shapes() noexcept {
	return *_shapes;
}

bool PhysicsBackend::doublePrecision() noexcept {
	#if defined(JPH_DOUBLE_PRECISION)
	return true;
	#else
	return false;
	#endif
}

/**/

namespace {
	void yieldJob() {
		if (engine::scheduler::fiber::self::current() != nullptr) {
			engine::scheduler::fiber::self::yield();
			return;
		}

		std::this_thread::yield();
	}
}
