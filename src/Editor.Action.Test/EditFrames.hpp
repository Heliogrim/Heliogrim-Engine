#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Action;
import Engine.Common;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Input.Schedule;
import Engine.Scheduler;
import std;
#endif

namespace hg::test {
	/**
	 * Frames of only the edit stage and its neighbours on one worker, with an action manager in the engine.
	 * Create it after the engine.
	 */
	class EditFrames final {
	public:
		EditFrames() {
			auto manager = make_uptr<editor::ActionManager>(*engine::Engine::getEngine());
			manager->setup();
			_manager = manager.get();
			std::ignore = engine::Engine::getEngine()->getModules().addSubModule(::hg::move(manager));

			_modules.addRootModule(*_scheduler);
			_scheduler->setup(1uL, engine::Scheduler::default_worker_reserve, {});

			registerAnchor(engine::core::schedule::CorePipeline::Teardown);
			registerAnchor(engine::input::schedule::InputPipeline::InputTick);
			_scheduler->getCompositePipeline()->addPipeline(make_uptr<editor::EditPipeline>());
			_scheduler->getCompositePipeline()->setup();
		}

		~EditFrames() {
			_scheduler->getCompositePipeline()->destroy();
			_modules.removeRootModule(*_scheduler);
			std::ignore = engine::Engine::getEngine()->getModules().removeSubModule(_manager);
		}

	private:
		engine::core::Modules _modules;
		uptr<engine::CompScheduler> _scheduler { make_uptr<engine::CompScheduler>() };
		ptr<editor::ActionManager> _manager = nullptr;

	private:
		void registerAnchor(ref<const engine::scheduler::StageIdentifier> name_) {
			std::ignore = _scheduler->getCompositePipeline()->registerStage(
				make_uptr<engine::scheduler::EmptyPipelineStage>(
					engine::scheduler::PipelineStage::identifier_type::from(name_),
					nullptr,
					engine::scheduler::graph::StageDecl { .name = name_ }
				)
			);
		}

	public:
		[[nodiscard]] ref<editor::ActionManager> manager() const noexcept {
			return *_manager;
		}

		/**
		 * Stops the action manager between two frames, as the engine does.
		 */
		void stopManager() {
			_scheduler->getCompositePipeline()->runBetweenFrames([this] { _manager->stop(); });
		}

		/**
		 * Runs body_ on a task while frames run, then stops the frames.
		 */
		void run(FnRef<void()> body_) {
			const auto pipeline = _scheduler->getCompositePipeline();
			pipeline->start();

			auto stopped = engine::scheduler::Signal {};
			engine::scheduler::exec(
				[&] {
					body_();
					pipeline->stop();
					stopped.set();
				}
			);
			stopped.wait();
		}
	};
}
