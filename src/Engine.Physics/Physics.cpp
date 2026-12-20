import Engine.Common;
import Engine.Core;
import Engine.Physics;
import Engine.Physics.Jolt;
import Engine.Physics.Schedule;
import Engine.Scheduler;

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

void Physics::start() {}

void Physics::stop() {}

void Physics::destroy() {

	if (_backend != nullptr) {
		_backend->destroy();
	}
}

ref<physics::PhysicsBackend> Physics::backend() noexcept {
	::hg::assertrt(_backend != nullptr);
	return *_backend;
}
