#include "EditorEngine.hpp"

#include <Engine.Common/__macro.hpp>

#ifdef WIN32
import Support.Platform.Win32;
#else
//#include <Engine.Platform/Linux>
#endif

import Editor.Action;
import Editor.Boot;
import Engine.ACS;
import Engine.ACS.Schedule;
import Engine.Assets;
import Engine.Audio;
import Engine.Audio.Schedule;
import Engine.Cell.Schedule;
import Engine.Config;
import Engine.Config.Providers;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Graphics.Core;
import Engine.Input;
import Engine.Logging;
import Engine.Network;
import Engine.Physics;
import Engine.Platform;
import Engine.Resource;
import Engine.Scene.Schedule;
import Engine.Scheduler;
import std;

using namespace hg::editor;
using namespace hg::engine::core;
using namespace hg::engine;
using namespace hg;

EditorEngine::EditorEngine() :
	_storage(*this),
	_config(make_uptr<engine::cfg::SystemProvider>()),
	_universeContexts() {}

EditorEngine::~EditorEngine() = default;

nmpt<EditorEngine> EditorEngine::getEngine() noexcept {
	return static_cast<ptr<EditorEngine>>(_cached.load(std::memory_order_acquire));
}

bool EditorEngine::preInit() {
	if (getEngineState() > EngineState::eUndefined) {
		return false;
	}

	#ifdef _DEBUG
	if (_assets || _audio || _graphics || _input || _network || _physics || _resources || _scheduler) {
		return false;
	}
	#endif

	/**/

	// Note: Changing order will effect query lookup priority, which may change value reports and impact performance.
	auto& editorConfigProvider = _config.registerProvider(make_uptr<cfg::EditorProvider>());
	auto& projectConfigProvider = _config.registerProvider(make_uptr<engine::cfg::ProjectProvider>());

	boot::initEditorConfig(_config, editorConfigProvider);
	boot::initProjectConfig(_config, projectConfigProvider);

	/**/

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

	/**/

	boot::preInitSubModules();

	const auto result = _modules.validate();
	if (result == DependencyValidationResult::eSuccess) {
		IM_CORE_LOG("Module dependencies and order resolved correctly.");
	} else if (result == DependencyValidationResult::eFailedRequired) {
		IM_CORE_ERROR("Failed to resolve all module dependencies.");
	} else {
		IM_CORE_ERROR("Module dependency and order resolving failed.");
	}

	/**/

	return setEngineState(EngineState::ePreInitialized);
}

bool EditorEngine::init() {
	if (getEngineState() != EngineState::ePreInitialized) {
		return false;
	}

	/* Note: Root modules are setup via direct call without fiber context guarantee. */
	_platform->setup();

	// A mismatching config value silently falls back to its default (0 = auto for the worker keys).
	_scheduler->setup(
		_config.getOrDefault<u32>(engine::cfg::SchedulerConfigProperty::eWorkerCount, 0u).value_or(0u),
		_config.getOrDefault<u32>(engine::cfg::SchedulerConfigProperty::eWorkerReserve, 0u).value_or(0u),
		engine::scheduler::LanePolicyConfig::fromConfig(_config)
	);
	_observability.setup(static_cast<u32>(_scheduler->getWorkerCount()));
	_storage.setup(_config);
	_resources->setup();

	/**/

	_editorSession = make_uptr<core::Session>();
	_universeContexts.front() = std::addressof(_editorSession->getUniverseContext());

	_primaryGameSession = make_uptr<core::Session>();
	_universeContexts.back() = std::addressof(_primaryGameSession->getUniverseContext());

	/**/

	boot::initSerialization(_config, _serialization);
	boot::initStorage(_config, _storage);
	setupCorePipelines();

	/* Core modules should always interact with a guaranteed fiber context and non-sequential execution */
	scheduler::JoinCounter setupCounter { static_cast<u32>(_modules.getCoreModuleCount()) };
	_modules.forEachCoreModule(
		[&setupCounter](ref<CoreModule> module_) {
			scheduler::exec(
				[coreModule = std::addressof(module_), &setupCounter] {
					coreModule->setup();
					setupCounter.done();
				}
			);
		}
	);

	/**/
	setupCounter.wait();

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

	boot::initActorClasses(*_actors);

	/**/
	subSetupCounter.wait();
	return setEngineState(EngineState::eInitialized);
}

bool EditorEngine::postInit() {
	if (getEngineState() != EngineState::eInitialized) {
		return false;
	}

	/**/
	_scheduler->finalize();

	// TODO: Asset seeder resolving
	// TODO: 

	return setEngineState(EngineState::ePostInitialized);
}

bool EditorEngine::start() {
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

			subStartedSignal.set();
		}
	);

	/**/
	subStartedSignal.wait();
	return setEngineState(EngineState::eStarted);
}

bool EditorEngine::stop() {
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

					auto prevEditorUniverse = _editorSession->getUniverseContext().getCurrentUniverse();
					_editorSession->getUniverseContext().setCurrentUniverse(nullptr);
					removeUniverse(clone(prevEditorUniverse));
					prevEditorUniverse.reset();

					/**/

					auto prevPrimaryUniverse = _primaryGameSession->getUniverseContext().getCurrentUniverse();
					_primaryGameSession->getUniverseContext().setCurrentUniverse(nullptr);
					removeUniverse(clone(prevPrimaryUniverse));
					prevPrimaryUniverse.reset();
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

bool EditorEngine::shutdown() {
	if (getEngineState() != EngineState::eStopped && getEngineState() != EngineState::eInitialized) {
		return false;
	}

	scheduler::Signal subShutdownSignal;
	scheduler::exec(
		[this, &subShutdownSignal] {

			const auto& modules = _modules.getSubModules();
			while (not modules.empty()) {
				auto& module = modules.back();
				module->destroy();
				_modules.removeSubModule(module.get());
			}

			subShutdownSignal.set();
		}
	);

	subShutdownSignal.wait();

	/* Core modules should always interact with a guaranteed fiber context and non-sequential execution */
	scheduler::JoinCounter coreCount { static_cast<u32>(_modules.getCoreModuleCount()) };
	_modules.forEachCoreModule(
		[&coreCount](ref<CoreModule> module_) {
			scheduler::exec(
				[coreModule = std::addressof(module_), &coreCount] {
					coreModule->destroy();
					coreCount.done();
				}
			);
		}
	);

	/**/
	coreCount.wait();

	/* Ends any capture; its drain tasks need the scheduler. */
	_observability.destroy();

	/**/
	_universeContexts.back() = nullptr;
	_primaryGameSession.reset();

	_universeContexts.front() = nullptr;
	_editorSession.reset();

	_storage.stopIo();

	/* The platform thread final drain completes promises and schedules work, so the scheduler must still run. */
	_platform->tidy();

	/* Base module are setup via direct call without fiber context guarantee (which is unlikely) */
	_resources->destroy();
	_scheduler->destroy();

	return setEngineState(EngineState::eShutdown);
}

bool EditorEngine::exit() {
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
	_platform.reset();
	_scheduler.reset();
	_resources.reset();

	return setEngineState(EngineState::eExited);
}

ref<engine::Config> EditorEngine::getConfig() const noexcept {
	return const_cast<ref<engine::Config>>(_config);
}

ref<GlobalEventEmitter> EditorEngine::getEmitter() const noexcept {
	return const_cast<ref<GlobalEventEmitter>>(_emitter);
}

ref<engine::core::Modules> EditorEngine::getModules() const noexcept {
	return const_cast<ref<engine::core::Modules>>(_modules);
}

ref<engine::core::Timing> EditorEngine::getTiming() const noexcept {
	return const_cast<ref<engine::core::Timing>>(_timing);
}

std::span<const nmpt<engine::core::UniverseContext>> EditorEngine::getUniverseContexts() const noexcept {
	return std::span { _universeContexts };
}

void EditorEngine::addUniverse(mref<SharedPtr<engine::core::Universe>> universe_) {
	_emitter.emit<UniverseAddedEvent>(std::move(universe_));
}

void EditorEngine::removeUniverse(mref<SharedPtr<engine::core::Universe>> universe_) {
	enqueueRemovedUniverse(std::move(universe_));
}

nmpt<engine::core::Session> EditorEngine::getEditorSession() const noexcept {
	return _editorSession.get();
}

nmpt<engine::core::Session> EditorEngine::getPrimaryGameSession() const noexcept {
	return _primaryGameSession.get();
}

void EditorEngine::setupCorePipelines() {

	auto corePipeline = make_uptr<schedule::CorePipeline>();
	auto actorPipeline = make_uptr<acs::schedule::ActorPipeline>();
	auto cellStreamingPipeline = make_uptr<cell::schedule::CellStreamingPipeline>();
	auto audioPipeline = make_uptr<audio::schedule::AudioPipeline>();
	auto scenePipeline = make_uptr<scene::schedule::ScenePipeline>();
	auto editPipeline = make_uptr<EditPipeline>();

	/**/

	_scheduler->getCompositePipeline()->addPipeline(std::move(corePipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(actorPipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(cellStreamingPipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(audioPipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(scenePipeline));
	_scheduler->getCompositePipeline()->addPipeline(std::move(editPipeline));
}
