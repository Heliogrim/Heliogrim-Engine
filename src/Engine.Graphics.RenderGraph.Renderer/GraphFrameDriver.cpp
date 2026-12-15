#include "GraphFrameDriver.hpp"

#include "CachedPipelineSource.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Storage;
import Engine.Async;
import Engine.Logging;
import Engine.Scheduler;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine::render;
using namespace hg::engine;
using namespace hg;

namespace {
	/** One backend and cache shared by every renderer a `makeGraphRenderers` call makes. */
	struct SharedPipelines {
	public:
		SharedPipelines(ref<Scheduler> scheduler_, std::filesystem::path cacheDir_) :
			files(std::move(cacheDir_)),
			cache(make_uptr<accel::PipelineCache>(scheduler_, backend, artifacts)) {
			auto promise = make_sptr<Promise<void>>();
			cache->attachLoad(promise->future());

			scheduler_.execResolved(
				scheduler::task::make_task(
					[this, promise] {
						try {
							// the artifact store needs no device; without one the name is empty and only the driver blob is skipped
							const auto name = backend.driverFileName();
							auto blob = Vector<u8> {};
							files.load(artifacts, blob, name);
							if (not name.empty()) {
								backend.seed(std::move(blob));
							}
						} catch (...) {
							// a cold start is fine; the waiters below must still be released
							Logger::warn("Failed to load the pipeline cache; starting cold.");
						}

						promise->resolve();
						loadDone.set();
					},
					scheduler::Lane::eBackground
				)
			);
		}

		// the cache dtor parks on a scheduler::Signal, so it is safe on a fiber but needs the scheduler still running
		~SharedPipelines() {
			// the cache dtor drains in-flight compiles; only then may the driver cache go
			cache.reset();
			loadDone.wait();

			// Teardown order: Graphics::destroy (Graphics.cpp:257, via EditorEngine::shutdown on a fiber) drops the drivers
			// after the queues are idle and before _device->destroy(), with the scheduler still running.
			// shortcut: saved at renderer teardown only, no level-unload hook reaches the renderer; add a save there when one exists
			// without a device the name is empty: the artifact store still saves, the driver blob is skipped
			files.save(artifacts, backend.initialised() ? backend.driverBlob() : Vector<u8> {}, backend.driverFileName());
			backend.release();
		}

	public:
		accel::VkPipelineBackend backend {};
		/** T1a store; filled by the load task before any compile reads it. */
		accel::ArtifactStore artifacts {};
		accel::PipelineCacheFiles files;
		/** Set as the load task's last touch of this object. */
		scheduler::Signal loadDone {};
		uptr<accel::PipelineCache> cache;
	};

	[[nodiscard]] smr<FrameDriver> makeOwning(
		mref<GraphRendererSpec> spec_,
		sptr<graphics::Device> device_,
		const ref<Scheduler> scheduler_,
		sptr<SharedPipelines> pipelines_
	);
}

GraphFrameDriver::GraphFrameDriver(
	sptr<graphics::Device> device_,
	ref<GraphRenderer> renderer_,
	FeatureSet features_,
	const Settings settings_,
	InputsFn inputs_,
	std::function<void(u64)> release_,
	std::function<void(u64)> failed_,
	std::function<void(u64)> rendered_
) :
	_device(std::move(device_)),
	_renderer(renderer_),
	_features(std::move(features_)),
	_settings(settings_),
	_inputs(std::move(inputs_)),
	_release(std::move(release_)),
	_failed(std::move(failed_)),
	_rendered(std::move(rendered_)) {}

bool GraphFrameDriver::frame(ref<FrameRequest> request_) {
	const auto extent = TargetExtent { .extent = math::uivec3 { request_.extent.x, request_.extent.y, 1 } };

	auto settings = _settings;
	// a block may rest the target in the requested layout (present vs sampled), so the layout keys the graph
	if (request_.targetLayout == vk::ImageLayout::ePresentSrcKHR) {
		auto hash = static_cast<size_t>(settings.hash);
		hash::hash_combine(hash, static_cast<size_t>(request_.targetLayout));
		settings.hash = hash;
		settings.presentTarget = true;
	}

	auto sync = FrameSync {};
	std::ranges::move(request_.waits, std::back_inserter(sync.waits));
	std::ranges::move(request_.signals, std::back_inserter(sync.signals));
	request_.waits.clear();
	request_.signals.clear();
	// the request's waits (acquire) also guard the present blit, a transfer write into the target; staged here so
	// `waitStages` stays parallel to `waits` for the inputs and the catch path
	sync.waitStages.assign(sync.waits.size(), vk::PipelineStageFlagBits2::eColorAttachmentOutput | vk::PipelineStageFlagBits2::eTransfer);

	auto imports = ImportMap {};
	auto result = FrameResult {};
	try {
		// the drain may erase this key's views, so look them up after it
		drainReleases();

		// shortcut: a frame for an already-queued key re-creates its state until the driver dtor drains it, fine while release() precedes the last frame; guard with a closed-key set when targets are recycled
		auto& views = _views[request_.targetKey];

		// a request without an image (no swapchain yet) imports nothing; a graph that needs "target" fails validation
		if (request_.targetImage) {
			auto& cache = views[request_.targetIdentity];
			if (cache == nullptr) {
				const auto desc = ImageDesc {
					.format = request_.targetFormat,
					.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = {}, .scale = 1.F },
					.layers = 1uL,
					.mips = 1uL,
					.samples = vk::SampleCountFlagBits::e1,
					.clear = {},
					.cube = false
				};
				cache = make_uptr<ViewCache>(_device, request_.targetImage, desc, extent);
			}

			imports.emplace(
				"target",
				ImportedResource {
					.resource = DeviceResource { .image = request_.targetImage, .buffer = {}, .views = cache.get(), .size = 0uLL },
					.identity = request_.targetIdentity
				}
			);
		}

		if (_inputs) {
			// shortcut: the inputs fill (UI capture) runs before GraphRenderer::frame opens its retire window, safe only while extract()
			// runs solely at the render tick start ahead of every fill (the pool take/import and the grow retire tag rely on it too); open
			// the window before the inputs once extract can run elsewhere
			_inputs(request_, imports, settings, sync);
		}

		sync.waitStages.resize(sync.waits.size(), vk::PipelineStageFlagBits2::eColorAttachmentOutput);
	} catch (...) {
		sync.waitStages.resize(sync.waits.size(), vk::PipelineStageFlagBits2::eAllCommands);
		if (_failed) {
			_failed(request_.targetKey);
		}

		// GraphRenderer::frame consumes the sync on its own throws; this covers the steps before it
		if (not sync.waits.empty() || not sync.signals.empty()) {
			auto submit = concurrent::SpinLock { _device->graphicsQueue()->submitMutex() };
			driver::vk::submit2(_device->graphicsQueue()->vkQueue(), {}, sync.waitInfos(), sync.signalInfos());
		}

		throw;
	}

	// alternating slots; the renderer's per-slot retire makes a third frame wait for the first
	const auto slot = static_cast<u32>(_slots[request_.targetKey]++ % frameSlots);
	try {
		result = _renderer.frame(
			FrameTarget { .key = request_.targetKey, .extent = extent, .slot = slot },
			_features,
			settings,
			request_.frame,
			// shortcut: no producer of game events yet, so every switch renders branch 0; feed the state from them later
			SwitchState {},
			imports,
			sync
		);
	} catch (...) {
		if (_failed) {
			_failed(request_.targetKey);
		}

		throw;
	}

	if (not result.rendered && _failed) {
		_failed(request_.targetKey);
	}

	if (result.rendered && _rendered) {
		_rendered(request_.targetKey);
	}

	// a new identity is a new image or a recreated swapchain: a frame of the other slot may still read the older views
	auto dropped = Vector<uptr<ViewCache>> {};
	auto& cached = _views[request_.targetKey];
	const auto serial = request_.targetIdentity >> targetIdentityIndexBits;

	for (auto it = cached.begin(); it != cached.end();) {
		if ((it->first >> targetIdentityIndexBits) != serial) {
			dropped.push_back(std::move(it->second));
			it = cached.erase(it);
		} else {
			++it;
		}
	}

	if (not dropped.empty()) {
		_device->graphicsQueue()->retire()->defer([dropped = std::move(dropped)]() mutable { dropped.clear(); });
	}

	return result.rendered;
}

void GraphFrameDriver::release(const u64 targetKey_) {
	const auto lock = concurrent::SpinLock { _pendingLock };
	_pending.push_back(targetKey_);
}

GraphFrameDriver::~GraphFrameDriver() {
	drainReleases();
}

void GraphFrameDriver::drainReleases() {
	auto keys = Vector<u64> {};
	/**/
	{
		const auto lock = concurrent::SpinLock { _pendingLock };
		keys.swap(_pending);
	}

	auto failed = Vector<u64> {};
	for (const auto key : keys) {
		try {
			_renderer.release(key);
			_views.erase(key);
			_slots.erase(key);
			if (_release) {
				_release(key);
			}
		} catch (const std::exception& error_) {
			// a target with a frame in flight or mid-release retries on the next drain; never fail an unrelated frame
			// shortcut: logs once per retried frame without rate limit, throttle with the compile backoff (B2 M18)
			Logger::warn("Failed to release render target {}, retrying next frame: {}", key, error_.what());
			failed.push_back(key);
		}
	}

	if (failed.empty()) {
		return;
	}

	const auto lock = concurrent::SpinLock { _pendingLock };
	_pending.insert(_pending.end(), failed.begin(), failed.end());
}

Vector<GraphRendererSpec> hg::engine::render::graph::defaultGraphRendererSpecs() {
	// shortcut: no effect blocks before the scene blocks of Tasks 14-15, so these drivers compile an empty graph; 17.5 replaces the specs
	auto specs = Vector<GraphRendererSpec> {};
	for (const auto name : { "Scene-Renderer"sv, "Editor-Viewport-Renderer"sv }) {
		specs.push_back(
			GraphRendererSpec {
				.name = name, .shape = Shape { name, { slot("lighting") } }, .blocks = {}, .features = {}, .inputs = {}, .release = {}
			}
		);
	}

	return specs;
}

Vector<std::pair<StringView, smr<FrameDriver>>> hg::engine::render::graph::makeGraphRenderers(
	sptr<graphics::Device> device_,
	ref<Scheduler> scheduler_,
	Vector<GraphRendererSpec> specs_,
	std::filesystem::path cacheDir_
) {
	auto result = Vector<std::pair<StringView, smr<FrameDriver>>> {};
	const auto pipelines = make_sptr<SharedPipelines>(scheduler_, std::move(cacheDir_));

	for (auto& spec : specs_) {
		const auto name = spec.name;
		result.emplace_back(name, makeOwning(std::move(spec), device_, scheduler_, pipelines));
	}

	return result;
}

Vector<std::pair<StringView, smr<FrameDriver>>> hg::engine::render::graph::makeGraphRenderers(
	sptr<graphics::Device> device_,
	ref<Scheduler> scheduler_,
	Vector<GraphRendererSpec> specs_
) {
	return makeGraphRenderers(std::move(device_), scheduler_, std::move(specs_), accel::defaultPipelineCacheDir());
}

/**/

namespace {
	struct Owned {
	public:
		Owned(ref<GraphRendererSpec> spec_, sptr<graphics::Device> device_, ref<Scheduler> scheduler_, sptr<SharedPipelines> pipelines_) :
			pipelines(std::move(pipelines_)),
			registry(),
			source((fill(registry, spec_), *pipelines->cache)),
			renderer(std::move(spec_.shape), registry, GraphPolicy {}, std::move(device_), scheduler_, source, &source) {}

	public:
		sptr<SharedPipelines> pipelines;
		BlockRegistry registry {};
		CachedPipelineSource source;
		GraphRenderer renderer;

	private:
		// the renderer reads the registry from construction on, so blocks are added before it exists
		static void fill(ref<BlockRegistry> registry_, ref<GraphRendererSpec> spec_) {
			if (spec_.blocks) {
				spec_.blocks(registry_);
			}
		}
	};

	/** Owns what the renderer refers to; the base initialises first. */
	class OwningDriver final :
		private Owned,
		public GraphFrameDriver {
	public:
		OwningDriver(
			mref<GraphRendererSpec> spec_,
			sptr<graphics::Device> device_,
			ref<Scheduler> scheduler_,
			sptr<SharedPipelines> pipelines_
		) :
			Owned(spec_, device_, scheduler_, std::move(pipelines_)),
			GraphFrameDriver(
				std::move(device_),
				renderer,
				std::move(spec_.features),
				Settings {},
				std::move(spec_.inputs),
				std::move(spec_.release),
				std::move(spec_.failed),
				std::move(spec_.rendered)
			) {}
	};

	[[nodiscard]] smr<FrameDriver> makeOwning(
		mref<GraphRendererSpec> spec_,
		sptr<graphics::Device> device_,
		const ref<Scheduler> scheduler_,
		sptr<SharedPipelines> pipelines_
	) {
		return make_smr<OwningDriver>(std::move(spec_), std::move(device_), scheduler_, std::move(pipelines_));
	}
}
