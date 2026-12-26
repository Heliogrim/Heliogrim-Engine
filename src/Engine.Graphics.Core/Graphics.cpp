#include <Engine.Graphics/vkinc.hpp>

/**/

#include "Graphics.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.Common;
import Engine.Core;
import Engine.Event;
import Engine.Graphics;
import Engine.Graphics.IO;
import Engine.Graphics.Render;
import Engine.Graphics.Scene;
import Engine.Graphics.Schedule;
import Engine.Logging;
import Engine.Render.Scene;
import Engine.Resource;
import Engine.Scene;
import Engine.Scheduler;
/**/

using namespace hg::engine::graphics;
using namespace hg::engine;
using namespace hg;

constinit std::atomic<ptr<engine::Graphics>> engine::Graphics::_moduleSlot { nullptr };
static_assert(engine::core::ModuleSlotAccess::published<engine::Graphics>);

Graphics::Graphics(ref<Engine> engine_) noexcept :
	CoreModule(engine_),
	_computeQueue(nullptr),
	_graphicsQueue(nullptr),
	_transferQueue(nullptr),
	_cacheCtrl(nullptr),
	_sceneManager(nullptr),
	_surfaceManager(nullptr) {}

Graphics::~Graphics() = default;

void Graphics::hookEngineState() {

	const auto owae = _engine->getEmitter().on<core::UniverseAddedEvent>(
		[this](cref<core::UniverseAddedEvent> event_) {

			const auto scene = event_.getUniverse()->getScene();

			/*
			if (not sceneClass->isType<scene::IRenderScene>()) {
			    return;
			}
			 */

			if (not scene->hasSceneSystem(render::RenderSceneSystem::getStaticMetaClass())) {
				return;
			}

			_sceneManager->registerScene(scene);
		}
	);
	_hooks.push_back({ core::UniverseAddedEvent::typeId.data, owae });

	const auto owre = _engine->getEmitter().on<core::UniverseRemoveEvent>(
		[this](cref<core::UniverseRemoveEvent> event_) {

			const auto scene { event_.getUniverse()->getScene() };
			const auto* const sceneClass { scene->getMetaClass() };

			/*
			if (not sceneClass->isType<scene::IRenderScene>()) {
			    return;
			}
			 */

			if (not scene->hasSceneSystem(render::RenderSceneSystem::getStaticMetaClass())) {
				return;
			}

			// Runs from the Teardown drain and after pipeline stop, so not always on the frame thread; the target tables are
			// guarded by _targetsMtx, scene registration only mutates from these paths.
			_sceneManager->unregisterScene(scene);
			cleanupTargetsByScene(scene);
		}
	);
	_hooks.push_back({ core::UniverseRemoveEvent::typeId.data, owre });

	const auto owce = _engine->getEmitter().on<core::UniverseChangeEvent>(
		[this](cref<core::UniverseChangeEvent> event_) {

			event_.getSession();
			event_.getPrevUniverse();
			event_.getNextUniverse();

		}
	);
	_hooks.push_back({ core::UniverseChangeEvent::typeId.data, owce });
}

void Graphics::unhookEngineState() {

	for (const auto& entry : _hooks) {
		switch (entry.first) {
			case core::UniverseAddedEvent::typeId.data: {
				_engine->getEmitter().remove<core::UniverseAddedEvent>(entry.second);
				_engine->getEmitter().waitIdle<core::UniverseAddedEvent>(entry.second);
				break;
			}
			case core::UniverseRemoveEvent::typeId.data: {
				_engine->getEmitter().remove<core::UniverseRemoveEvent>(entry.second);
				_engine->getEmitter().waitIdle<core::UniverseRemoveEvent>(entry.second);
				break;
			}
			case core::UniverseChangeEvent::typeId.data: {
				_engine->getEmitter().remove<core::UniverseChangeEvent>(entry.second);
				_engine->getEmitter().waitIdle<core::UniverseChangeEvent>(entry.second);
				break;
			}
		}
	}

	_hooks.clear();
}

void Graphics::setup() {
	/**
	 * Create a new application
	 */
	_application = {};
	_application.setup();

	/**
	 * Surfaces
	 */
	_surfaceManager = make_uptr<SurfaceManager>(_application);

	/**
	 * Prepare rendering specific data structures
	 *
	 *	a: create a new device to access graphics architecture
	 */
	_device = make_sptr<Device>(_application);
	_device->setup();

	_computeQueue = _device->computeQueue();
	_graphicsQueue = _device->graphicsQueue();
	_transferQueue = _device->transferQueue();

	/**
	 * Create Utilities
	 */
	auto globalCache = make_uptr<cache::GlobalResourceCache>(_device);
	_cacheCtrl = make_uptr<cache::GlobalCacheCtrl>(std::move(globalCache));

	_pool = make_uptr<pool::GlobalResourcePool>(_device);
	_pool->setup();

	VkBufferFactory::make(_device);
	VkTextureFactory::make(_device);

	/**
	 * Create Shader Storage
	 */
	// TODO: ShaderStorage::make();
	// TODO: build_shader(_device);

	/**
	 * Render Scenes
	 */
	_sceneManager = ::graphics::scene::RenderSceneManager::make();

	/**
	 * Register Hooks and consume EngineState
	 */
	hookEngineState();

	auto& loader = ResourceManager::get()->loader();
	loader::register_loader(loader, *this, *_cacheCtrl, *_pool);

	auto& importer = ResourceManager::get()->importer();
	loader::register_importer(importer, *this);

	/**
	 * Scheduling Pipelines
	 */
	auto renderScenePipeline = make_uptr<graphics::schedule::RenderScenePipeline>();
	Scheduler::get()->getCompositePipeline()->addPipeline(std::move(renderScenePipeline));
}

void Graphics::start() {}

void Graphics::stop() {}

void Graphics::destroy() {
	/**
	 * Unregister Hooks and consume EngineState
	 */
	auto& importer = ResourceManager::get()->importer();
	loader::unregister_importer(importer, *this);

	auto& loader = ResourceManager::get()->loader();
	loader::unregister_loader(loader, *this, *_cacheCtrl, *_pool);
	unhookEngineState();

	/**
	 * Wait until graphics queues stopped execution
	 */
	{
		auto submit = concurrent::SpinLock { _device->computeQueue()->submitMutex() };
		_device->computeQueue()->vkQueue().waitIdle();
	}
	/**/
	{
		auto submit = concurrent::SpinLock { _device->graphicsQueue()->submitMutex() };
		_device->graphicsQueue()->vkQueue().waitIdle();
	}
	/**/
	{
		auto submit = concurrent::SpinLock { _device->transferQueue()->submitMutex() };
		_device->transferQueue()->vkQueue().waitIdle();
	}

	/**
	 * Surfaces
	 */
	_surfaceManager.reset();

	// a render target still holding a driver would run ~GraphRenderer on a destroyed device
	for (const auto& entry : _cachedDrivers) {
		::hg::assertrt(entry.second.ctrlRefs() <= 1u);
	}

	_cachedDrivers.clear();

	// Before the queues: its teardown may defer GPU data, which the queue destroy below drains and closes
	_cacheCtrl.reset();

	/**
	 * Destroy device queues (after the drivers: their release reads the graphics queue's timeline).
	 * `CommandQueue::destroy` closes and drains the retire queue, so no explicit drain is needed here.
	 */
	_computeQueue->destroy();
	_graphicsQueue->destroy();
	_transferQueue->destroy();

	/**/
	// TODO: ShaderStorage::destroy();

	/**
	 *
	 */
	TextureFactory::destroy();
	BufferFactory::destroy();

	_pool->destroy();
	_pool.reset();

	/**
	 * Device
	 */
	_device->destroy();
	_device.reset();

	_application.destroy();
}

void Graphics::setupHeadless(Opt<FnRef<void(vk::Instance)>> onInstance_, const ptr<const void> instanceNext_) {

	::hg::assertd(not static_cast<vk::Instance>(_application));
	_application = {};
	_application.setup(true, instanceNext_);

	if (onInstance_ != None) {
		(*onInstance_)(_application);
	}

	// Assigned after setup, so a throwing setup leaves nothing for `destroyHeadless` to tear down
	auto device = make_sptr<Device>(_application);
	device->setup();
	_device = std::move(device);

	_computeQueue = _device->computeQueue();
	_graphicsQueue = _device->graphicsQueue();
	_transferQueue = _device->transferQueue();

	_pool = make_uptr<pool::GlobalResourcePool>(_device);
	_pool->setup();

	VkBufferFactory::make(_device);
	VkTextureFactory::make(_device);
}

void Graphics::destroyHeadless(ref<const std::function<void()>> beforeInstance_) {

	// Drop drivers first (as in `destroy`), so their device refs are gone before the holder check
	for (const auto& entry : _cachedDrivers) {
		::hg::assertrt(entry.second.ctrlRefs() <= 1u);
	}

	_cachedDrivers.clear();

	long holders = 0;
	if (_device) {
		// C call on purpose: the vk-hpp wrapper throws after a device loss and would skip the teardown
		{
			auto submit = concurrent::SpinLock { _device->computeQueue()->submitMutex() };
			static_cast<void>(vkQueueWaitIdle(_device->computeQueue()->vkQueue()));
		}
		/**/
		{
			auto submit = concurrent::SpinLock { _device->graphicsQueue()->submitMutex() };
			static_cast<void>(vkQueueWaitIdle(_device->graphicsQueue()->vkQueue()));
		}
		/**/
		{
			auto submit = concurrent::SpinLock { _device->transferQueue()->submitMutex() };
			static_cast<void>(vkQueueWaitIdle(_device->transferQueue()->vkQueue()));
		}

		// Retired items may free through the factories, the pool and the device: drain before any of them goes
		// Close first: an item that defers during the drain then runs at once instead of after the factories went
		_device->graphicsQueue()->retire()->close();
		_device->graphicsQueue()->retire()->drain();

		TextureFactory::destroy();
		BufferFactory::destroy();

		if (_pool) {
			_pool->destroy();
			_pool.reset();
		}

		// `Device::destroy` destroys and deletes the queues itself
		_device->destroy();
		// Queues and allocator hold the device until `destroy`; any holder left now outlives a dead device.
		holders = _device.use_count() - 1;
		_device.reset();
	}

	_computeQueue = nullptr;
	_graphicsQueue = nullptr;
	_transferQueue = nullptr;

	if (beforeInstance_) {
		beforeInstance_();
	}

	_application.destroy();

	if (holders > 0) {
		throw std::logic_error("Device still had " + std::to_string(holders) + " holder(s) after destroy.");
	}
}

sptr<Device> Graphics::getCurrentDevice() const noexcept {
	return _device;
}

CommandQueue::reference_type Graphics::getComputeQueue() const noexcept {
	return *_device->computeQueue();
}

CommandQueue::reference_type Graphics::getGraphicsQueue() const noexcept {
	return *_device->graphicsQueue();
}

CommandQueue::reference_type Graphics::getTransferQueue() const noexcept {
	return *_device->transferQueue();
}

const non_owning_rptr<graphics::cache::GlobalCacheCtrl> Graphics::cacheCtrl() const noexcept {
	return _cacheCtrl.get();
}

const non_owning_rptr<graphics::pool::GlobalResourcePool> Graphics::pool() const noexcept {
	return _pool.get();
}

smr<render::FrameDriver> Graphics::getDriver(StringView key_, std::nothrow_t) const noexcept {
	const auto it = _cachedDrivers.find(String { key_ });
	return it != _cachedDrivers.end() ? it->second : nullptr;
}

bool Graphics::hasDriver(ref<const string> key_) const {
	return _cachedDrivers.contains(key_);
}

bool Graphics::addDriver(StringView key_, mref<smr<render::FrameDriver>> driver_) {
	return _cachedDrivers.insert(std::make_pair(String { key_ }, std::move(driver_))).second;
}

const non_owning_rptr<graphics::scene::RenderSceneManager> Graphics::getSceneManager() const noexcept {
	return _sceneManager;
}

void Graphics::cleanupTargetsByScene(nmpt<engine::scene::SceneBase> renderableScene_) {

	const auto targets = _sceneManager->selectPrimaryTargets(
		[renderableScene_](cref<smr<RenderTarget>> target_) {
			// TODO: Check whether we want this with a query to the render targets to check whether
			// TODO:    the render target is effected by scene changes ( deletion )
			// return target_->hasScene(scene_);
			return true;
		}
	);

	for (auto&& target : targets) {
		target->setActive(false);
		_sceneManager->dropPrimaryTarget(target);
	}
}

const non_owning_rptr<graphics::SurfaceManager> Graphics::getSurfaceManager() const noexcept {
	return _surfaceManager.get();
}
