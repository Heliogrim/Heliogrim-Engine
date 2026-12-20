import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Logging;
import Engine.Physics;
import Engine.Physics.Jolt;
import Engine.Physics.Schedule;
import Engine.Scheduler;
import std;

using namespace hg::engine;
using namespace hg;

constinit std::atomic<ptr<engine::Physics>> engine::Physics::_moduleSlot { nullptr };
static_assert(engine::core::ModuleSlotAccess::published<engine::Physics>);

/**/

Physics::Physics(ref<Engine> engine_) noexcept :
	CoreModule(engine_) {}

Physics::~Physics() = default;

void Physics::setup() {

	_backend = make_uptr<physics::PhysicsBackend>();
	_backend->setup();

	/**
	 * Schedule Pipelines
	 */
	auto physicsPipeline = make_uptr<physics::schedule::PhysicsPipeline>();
	Scheduler::get()->getCompositePipeline()->addPipeline(::hg::move(physicsPipeline));
}

void Physics::start() {

	auto scheduler = Scheduler::get();
	if (not scheduler.has_value()) {
		::hg::panic("Physics::start() requires a running scheduler.");
	}

	// 0 means automatic: half the workers, kept in [1, 8]
	auto width = _engine->getConfig().getOrDefault<u32>(engine::cfg::PhysicsConfigProperty::eWidth, 0u).value_or(0u);
	if (width == 0u) {
		width = std::clamp(static_cast<u32>(scheduler.value().getWorkerCount() / 2u), 1u, 8u);
	}

	// Bounds a huge configured value by the worker count, never below 1.
	width = std::max(std::min(width, static_cast<u32>(scheduler.value().getWorkerCount())), 1u);

	if (width == scheduler::thread::getNativeThreadCount()) {
		::hg::Logger::warn("Physics width {} equals the native thread count.", width);
		if (width > 1u) {
			--width;
		}
	}

	_backend->start(width);
}

void Physics::stop() {
	_backend->stop();
}

void Physics::destroy() {

	if (_backend != nullptr) {
		_backend->destroy();
	}
}

ref<physics::PhysicsBackend> Physics::backend() noexcept {
	::hg::assertrt(_backend != nullptr);
	return *_backend;
}
