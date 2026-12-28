#pragma once

/**/

#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Core;
import Engine.Physics;
import Engine.Scheduler;
import std;
#endif

namespace hg::test {
	/**
	 * Smallest runtime the scene system needs: a scheduler engine with a published Physics module on a started backend.
	 */
	class SceneHarness final {
	private:
		UniquePtr<TestSchedulerEngine> _engine;
		UniquePtr<engine::Physics> _physics;

	public:
		explicit SceneHarness(UniquePtr<TestSchedulerEngine> engine_ = make_uptr<TestSchedulerEngine>(4u)) :
			_engine(std::move(engine_)) {
			_engine->preInit();
			_engine->init();
			_engine->postInit();
			_engine->start();

			_physics = make_uptr<engine::Physics>(*_engine);
			_engine->getModules().addCoreModule(*_physics, engine::core::PhysicsDepKey);
			_physics->setup();
			_physics->start();
		}

		SceneHarness(ref<const SceneHarness>) = delete;

		~SceneHarness() {
			_physics->stop();
			_physics->destroy();
			_engine->getModules().removeCoreModule(*_physics);
			_physics.reset();

			_engine->stop();
			_engine->shutdown();
			_engine->exit();
			_engine.reset();
		}

	public:
		[[nodiscard]] ref<TestSchedulerEngine> engine() noexcept {
			return *_engine;
		}

		[[nodiscard]] ref<engine::Physics> physics() noexcept {
			return *_physics;
		}
	};
}
