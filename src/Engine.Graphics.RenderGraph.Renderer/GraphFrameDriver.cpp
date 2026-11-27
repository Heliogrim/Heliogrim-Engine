#include "GraphFrameDriver.hpp"

#include "AccelInterfaceSource.hpp"

using namespace hg::engine::render::graph;
using namespace hg::engine::render;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] smr<FrameDriver> makeOwning(StringView name_, sptr<graphics::Device> device_, ref<Scheduler> scheduler_);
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
	for (const auto name : { "Scene-Renderer"sv, "Editor-Viewport-Renderer"sv }) {
		result.emplace_back(name, makeOwning(name, device_, scheduler_));
	}
	return result;
}

/**/

namespace {
	struct Owned {
		BlockRegistry registry {};
		AccelInterfaceSource source {};
		GraphRenderer renderer;

		Owned(StringView name_, sptr<graphics::Device> device_, ref<Scheduler> scheduler_) :
			renderer(Shape { name_, { slot("lighting") } }, registry, GraphPolicy {}, std::move(device_), scheduler_, source, &source) {}
	};

	/** Owns what the renderer refers to; the base initialises first. */
	class OwningDriver final :
		private Owned,
		public GraphFrameDriver {
	public:
		OwningDriver(StringView name_, sptr<graphics::Device> device_, ref<Scheduler> scheduler_) :
			Owned(name_, std::move(device_), scheduler_),
			GraphFrameDriver(renderer, FeatureSet {}, Settings {}) {}
	};

	[[nodiscard]] smr<FrameDriver> makeOwning(const StringView name_, sptr<graphics::Device> device_, const ref<Scheduler> scheduler_) {
		return make_smr<OwningDriver>(name_, std::move(device_), scheduler_);
	}
}
