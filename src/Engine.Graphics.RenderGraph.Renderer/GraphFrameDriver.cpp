#include "GraphFrameDriver.hpp"

#include "CachedPipelineSource.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Storage;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine::render;
using namespace hg::engine;
using namespace hg;

namespace {
	/** One backend and cache shared by every renderer a `makeGraphRenderers` call makes. */
	struct SharedPipelines {
		accel::VkPipelineBackend backend {};
		/** T1a store; empty until a later task loads it from disk. */
		accel::ArtifactStore artifacts {};
		uptr<accel::PipelineCache> cache;

		explicit SharedPipelines(ref<Scheduler> scheduler_) :
			cache(make_uptr<accel::PipelineCache>(scheduler_, backend, artifacts)) {}

		~SharedPipelines() {
			// the cache dtor drains in-flight compiles; only then may the driver cache go
			cache.reset();
			backend.release();
		}

		// the cache dtor parks on a scheduler::Signal, so it is safe on a fiber but needs the scheduler still running
	};

	[[nodiscard]] smr<FrameDriver> makeOwning(const StringView name_, sptr<graphics::Device> device_, const ref<Scheduler> scheduler_, sptr<SharedPipelines> pipelines_);
}

GraphFrameDriver::GraphFrameDriver(ref<GraphRenderer> renderer_, FeatureSet features_, Settings settings_) :
	_renderer(renderer_),
	_features(std::move(features_)),
	_settings(settings_) {}

bool GraphFrameDriver::frame(const u64 targetKey_, const math::uivec2 extent_, const u64 frame_) {
	// shortcut: one slot per target, the frame retires it before reuse; use the swapchain image index once the scene blocks record (Task 14)
	const auto result = _renderer.frame(
		FrameTarget {
			.key = targetKey_,
			.extent = TargetExtent { .extent = math::uivec3 { extent_.x, extent_.y, 1 } },
			.slot = 0uL
		},
		_features,
		_settings,
		frame_,
		// shortcut: no producer of game events yet, so every switch renders branch 0; feed the state from them later
		SwitchState {},
		// shortcut: nothing is imported until the scene blocks of Task 14.2
		ImportMap {}
	);
	return result.rendered;
}

void GraphFrameDriver::release(const u64 targetKey_) {
	_renderer.release(targetKey_);
}

Vector<std::pair<StringView, smr<FrameDriver>>> hg::engine::render::graph::makeGraphRenderers(
	sptr<graphics::Device> device_,
	ref<Scheduler> scheduler_
) {
	// shortcut: no effect blocks are registered before the scene blocks of Tasks 14-15, so these drivers compile an empty graph
	Vector<std::pair<StringView, smr<FrameDriver>>> result {};
	const auto pipelines = std::make_shared<SharedPipelines>(scheduler_);
	for (const auto name : { "Scene-Renderer"sv, "Editor-Viewport-Renderer"sv }) {
		result.emplace_back(name, makeOwning(name, device_, scheduler_, pipelines));
	}
	return result;
}

/**/

namespace {
	struct Owned {
		sptr<SharedPipelines> pipelines;
		BlockRegistry registry {};
		CachedPipelineSource source;
		GraphRenderer renderer;

		Owned(StringView name_, sptr<graphics::Device> device_, ref<Scheduler> scheduler_, sptr<SharedPipelines> pipelines_) :
			pipelines(std::move(pipelines_)),
			source(*pipelines->cache),
			renderer(Shape { name_, { slot("lighting") } }, registry, GraphPolicy {}, std::move(device_), scheduler_, source, &source) {}
	};

	/** Owns what the renderer refers to; the base initialises first. */
	class OwningDriver final :
		private Owned,
		public GraphFrameDriver {
	public:
		OwningDriver(StringView name_, sptr<graphics::Device> device_, ref<Scheduler> scheduler_, sptr<SharedPipelines> pipelines_) :
			Owned(name_, std::move(device_), scheduler_, std::move(pipelines_)),
			GraphFrameDriver(renderer, FeatureSet {}, Settings {}) {}
	};

	[[nodiscard]] smr<FrameDriver> makeOwning(
		const StringView name_,
		sptr<graphics::Device> device_,
		const ref<Scheduler> scheduler_,
		sptr<SharedPipelines> pipelines_
	) {
		return make_smr<OwningDriver>(name_, std::move(device_), scheduler_, std::move(pipelines_));
	}
}
