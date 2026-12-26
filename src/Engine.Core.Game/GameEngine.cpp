#include "GameEngine.hpp"

#ifdef WIN32
import Support.Platform.Win32;
#else
//#include <Engine.Platform/Linux>
#endif

import Engine.ACS;
import Engine.ACS.Schedule;
import Engine.Assets;
import Engine.Assets.Type;
import Engine.Audio;
import Engine.Audio.Schedule;
import Engine.Cell.Schedule;
import Engine.Config;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Graphics.Core;
import Engine.Input;
import Engine.Network;
import Engine.Physics;
import Engine.Platform;
import Engine.Resource;
import Engine.Scene.Schedule;
import Engine.Scheduler;
import std;

using namespace hg::engine::core;
using namespace hg::engine;
using namespace hg;

GameEngine::GameEngine() :
	_storage(*this),
	_universeContexts() {}

GameEngine::~GameEngine() = default;

bool GameEngine::preInit() {
	if (getEngineState() > EngineState::eUndefined) {
		return false;
	}

	#ifdef _DEBUG
	if (_assets || _audio || _graphics || _input || _network || _physics || _resources || _scheduler) {
		return false;
	}
	#endif

	#ifdef WIN32
	_platform = make_uptr<WinPlatform>();
	#else
	_platform = nullptr;
	#endif

	_resources = make_uptr<ResourceManager>();
	_scheduler = make_uptr<CompScheduler>();

	/* Register Root Modules */
	_modules.addRootModule(*_platform);
	_modules.addRootModule(*_resources);
	_modules.addRootModule(*_scheduler);
	_modules.addRootModule(_serialization);
	_modules.addRootModule(_storage);
	_modules.addRootModule(_observability);

	/* Every process that serializes assets writes UTF-8 source urls, so the revision tag must always be registered. */
	assets::registerAssetMigrations(_serialization.migrations());

	/**/

	_actors = make_uptr<ActorModule>(*this);
	_assets = make_uptr<Assets>(*this);
	_audio = make_uptr<Audio>(*this);
	_graphics = make_uptr<Graphics>(*this);
	_input = make_uptr<Input>(*this);
	_network = make_uptr<Network>(*this);
	_physics = make_uptr<Physics>(*this);

	/* Register Core Modules */
	_modules.addCoreModule(*_actors, ActorDepKey);
	_modules.addCoreModule(*_assets, AssetsDepKey);
	_modules.addCoreModule(*_audio, AudioDepKey);
	_modules.addCoreModule(*_graphics, GraphicsDepKey);
	_modules.addCoreModule(*_input, InputDepKey);
	_modules.addCoreModule(*_network, NetworkDepKey);
	_modules.addCoreModule(*_physics, PhysicsDepKey);

	return setEngineState(EngineState::ePreInitialized);
}

bool GameEngine::init() {
	if (getEngineState() != EngineState::ePreInitialized) {
		return false;
	}

	/* Base module are setup via direct call without fiber context guarantee (which is unlikely) */
	_platform->setup();

	// A mismatching config value silently falls back to its default (0 = auto for the worker keys).
	_scheduler->setup(
		_config.getOrDefault<u32>(engine::cfg::SchedulerConfigProperty::eWorkerCount, 0u).value_or(0u),
		_config.getOrDefault<u32>(engine::cfg::SchedulerConfigProperty::eWorkerReserve, 0u).value_or(0u),
		scheduler::LanePolicyConfig::fromConfig(_config)
	);
	_observability.setup(static_cast<u32>(_scheduler->getWorkerCount()));
	_resources->setup();

	/**/

	_gameSession = make_uptr<core::Session>();
	_universeContexts.front() = std::addressof(_gameSession->getUniverseContext());

	/**/

	setupCorePipelines();

	/* Core modules should always interact with a guaranteed fiber context and non-sequential execution */
	scheduler::JoinCounter coreSetupCounter { _modules.getCoreModuleCount() };
	_modules.forEachCoreModule(
		[&coreSetupCounter](ref<CoreModule> module_) {
			scheduler::exec(
				[coreModule = std::addressof(module_), &coreSetupCounter] {
					coreModule->setup();
					coreSetupCounter.done();
				}
			);
		}
	);

	/**/
	coreSetupCounter.wait();

	scheduler::JoinCounter subSetupCounter { 1u };
	scheduler::exec(
		[this, &subSetupCounter] {

			for (const auto& subModule : _modules.getSubModules()) {
				subModule->setup();
			}

			subSetupCounter.done();
		}
	);

	/**/
	subSetupCounter.wait();
	return setEngineState(EngineState::eInitialized);
}

bool GameEngine::postInit() {
	if (getEngineState() != EngineState::eInitialized) {
		return false;
	}

	/**/
	_scheduler->finalize();

	// TODO: Asset seeder resolving
	// TODO:

	return setEngineState(EngineState::ePostInitialized);
}

bool GameEngine::start() {
	if (getEngineState() != EngineState::ePostInitialized) {
		return false;
	}

	/**/
	scheduler::Signal schedulerStartedSignal;
	scheduler::exec(
		[this, &schedulerStartedSignal] {
			_scheduler->getCompositePipeline()->start();

			schedulerStartedSignal.set();
		}
	);

	/**/
	schedulerStartedSignal.wait();

	/**/
	scheduler::Signal coreStartedSignal;
	scheduler::exec(
		[this, &coreStartedSignal] {
			_modules.forEachCoreModule(
				[](ref<CoreModule> module_) {
					module_.start();
				}
			);

			coreStartedSignal.set();
		}
	);

	/**/
	coreStartedSignal.wait();

	/**/
	scheduler::Signal subStartedSignal;
	scheduler::exec(
		[this, &subStartedSignal] {

			for (const auto& subModule : _modules.getSubModules()) {
				subModule->start();
			}

			/**/

			subStartedSignal.set();
		}
	);

	/**/
	subStartedSignal.wait();
	return setEngineState(EngineState::eStarted);
}

bool GameEngine::stop() {
	if (getEngineState() != EngineState::eStarted) {
		return false;
	}

	/**/
	scheduler::Signal modulesStoppedSignal;
	scheduler::exec(
		[this, &modulesStoppedSignal] {
			// Destructive phases run between frames, never inside a bound tick. Sub-modules stop first and the removed universes drain
			// with frames running again, before any core module stops; the pipeline itself stops last.
			_scheduler->getCompositePipeline()->runBetweenFrames(
				[this] {
					for (const auto& subModule : _modules.getSubModules() | std::views::reverse) {
						subModule->stop();
					}

					/**/

					auto prevUniverse = _gameSession->getUniverseContext().getCurrentUniverse();
					_gameSession->getUniverseContext().setCurrentUniverse(nullptr);
					removeUniverse(clone(prevUniverse));
					prevUniverse.reset();
				}
			);

			// Frames run again; wait until Teardown has destroyed the universes removed above. Sub-module stops are synchronous.
			core::schedule::TeardownStage::waitRemovedUniversesDrained(*this);

			_scheduler->getCompositePipeline()->runBetweenFrames(
				[this] {
					_modules.forEachCoreModule(
						[](ref<CoreModule> module_) {
							module_.stop();
						}
					);
				}
			);

			modulesStoppedSignal.set();
		}
	);

	/**/
	modulesStoppedSignal.wait();

	/* End the capture while the scheduler still drains it, so teardown does not overrun the rings. */
	_observability.endCapture();

	scheduler::Signal schedulerStoppedSignal;
	scheduler::exec(
		[this, &schedulerStoppedSignal] {
			_scheduler->getCompositePipeline()->stop();

			schedulerStoppedSignal.set();
		}
	);

	/**/
	schedulerStoppedSignal.wait();

	// No frame runs any more: release removals that missed Teardown before shutdown destroys modules.
	closeRemovedUniverses();
	return setEngineState(EngineState::eStopped);
}

bool GameEngine::shutdown() {
	if (getEngineState() != EngineState::eStopped && getEngineState() != EngineState::eInitialized) {
		return false;
	}

	scheduler::Signal subShutdownSignal;
	scheduler::exec(
		[this, &subShutdownSignal] {

			for (const auto& subModule : _modules.getSubModules() | std::views::reverse) {
				subModule->destroy();
			}

			subShutdownSignal.set();
		}
	);

	subShutdownSignal.wait();

	/* Core modules should always interact with a guaranteed fiber context and non-sequential execution */
	scheduler::JoinCounter coreShutdownCounter { _modules.getCoreModuleCount() };
	_modules.forEachCoreModule(
		[&coreShutdownCounter](ref<CoreModule> module_) {
			scheduler::exec(
				[coreModule = std::addressof(module_), &coreShutdownCounter] {
					coreModule->destroy();
					coreShutdownCounter.done();
				}
			);
		}
	);

	/**/
	coreShutdownCounter.wait();

	/* Ends any capture; its drain tasks need the scheduler. */
	_observability.destroy();

	/**/
	_universeContexts.front() = nullptr;
	_gameSession.reset();

	_storage.stopIo();

	/* The platform thread final drain completes promises and schedules work, so the scheduler must still run. */
	_platform->tidy();

	/* Base module are setup via direct call without fiber context guarantee (which is unlikely) */
	_resources->destroy();
	_scheduler->destroy();

	return setEngineState(EngineState::eShutdown);
}

bool GameEngine::exit() {
	if (getEngineState() != EngineState::eShutdown) {
		return false;
	}

	/* Unregister Core Modules */
	_modules.removeCoreModule(*_physics);
	_modules.removeCoreModule(*_network);
	_modules.removeCoreModule(*_input);
	_modules.removeCoreModule(*_graphics);
	_modules.removeCoreModule(*_audio);
	_modules.removeCoreModule(*_assets);
	_modules.removeCoreModule(*_actors);

	/**/
	_physics.reset();
	_network.reset();
	_input.reset();
	_graphics.reset();
	_audio.reset();
	_assets.reset();
	_actors.reset();

	/* Unregister Root Modules */
	_modules.removeRootModule(_storage);
	_modules.removeRootModule(_serialization);
	_modules.removeRootModule(*_scheduler);
	_modules.removeRootModule(*_resources);
	_modules.removeRootModule(*_platform);

	/**/
	_resources.reset();
	_scheduler.reset();
	_platform.reset();

	return setEngineState(EngineState::eExited);
}

ref<Config> GameEngine::getConfig() const noexcept {
	return const_cast<ref<engine::Config>>(_config);
}

ref<GlobalEventEmitter> GameEngine::getEmitter() const noexcept {
	return const_cast<ref<GlobalEventEmitter>>(_emitter);
}

ref<core::Modules> GameEngine::getModules() const noexcept {
	return const_cast<ref<core::Modules>>(_modules);
}

ref<core::Timing> GameEngine::getTiming() const noexcept {
	return const_cast<ref<core::Timing>>(_timing);
}

std::span<const nmpt<core::UniverseContext>> GameEngine::getUniverseContexts() const noexcept {
	return std::span { _universeContexts };
}

void GameEngine::addUniverse(mref<SharedPtr<core::Universe>> universe_) {
	_emitter.emit<UniverseAddedEvent>(std::move(universe_));
}

void GameEngine::removeUniverse(mref<SharedPtr<core::Universe>> universe_) {
	enqueueRemovedUniverse(std::move(universe_));
}

nmpt<core::Session> GameEngine::getGameSession() const noexcept {
	return _gameSession.get();
}

void GameEngine::setupCorePipelines() {

	auto corePipeline = make_uptr<schedule::CorePipeline>();
	auto actorPipeline = make_uptr<acs::schedule::ActorPipeline>();
	auto cellStreamingPipeline = make_uptr<cell::schedule::CellStreamingPipeline>();
	auto audioPipeline = make_uptr<audio::schedule::AudioPipeline>();
	auto scenePipeline = make_uptr<scene::schedule::ScenePipeline>();

	/**/

	_scheduler->getCompositePipeline()->addPipeline(std::move(corePipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(actorPipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(cellStreamingPipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(audioPipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(scenePipeline));
}
