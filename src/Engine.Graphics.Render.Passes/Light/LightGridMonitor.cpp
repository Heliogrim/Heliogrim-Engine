#include "LightGridMonitor.hpp"

#include "LightGrid.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Logging;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

LightGridMonitor::LightGridMonitor(sptr<graphics::Device> device_, const LightGridConfig config_) :
	_device(std::move(device_)),
	_config(clamped(config_)) {}

void LightGridMonitor::rendered(const RenderTargetKey targetKey_, ref<const FrameResult> result_) {
	auto& target = _targets[targetKey_];
	logMemory(targetKey_, target, math::uivec2 { result_.extent.extent.x, result_.extent.extent.y });

	if (_device != nullptr) {
		target.pending.insert(target.pending.end(), result_.readbacks.begin(), result_.readbacks.end());
		readCounters(targetKey_, target);
	}
}

void LightGridMonitor::release(const RenderTargetKey targetKey_) {
	_targets.erase(targetKey_);
}

void LightGridMonitor::logMemory(const RenderTargetKey targetKey_, ref<Target> target_, const math::uivec2 extent_) const {
	// a size counts once two frames in a row had it, so dragging a window edge does not log every frame
	const auto settled = extent_ == target_.extent;
	target_.extent = extent_;
	if (not settled || extent_ == target_.loggedExtent) {
		return;
	}

	target_.loggedExtent = extent_;
	Logger::info(
		"The light grid of render target {} takes {} KiB at {} x {} pixels with a density of {}.",
		targetKey_.value(),
		lightGridBytes(extent_, _config) / 1024uLL,
		extent_.x,
		extent_.y,
		_config.density
	);
}

void LightGridMonitor::readCounters(const RenderTargetKey targetKey_, ref<Target> target_) const {
	if (target_.pending.empty()) {
		return;
	}

	const auto completed = _device->graphicsQueue()->timeline().completed();
	std::erase_if(
		target_.pending,
		[&](ref<const ReadbackResult> entry_) {
			if (entry_.value > completed) {
				return false;
			}

			auto state = LightGridState {};
			const auto bytes = entry_.ring->read(entry_.slot);
			const auto counters = entry_.name == "lightState" && bytes.size() >= sizeof(state);
			if (counters) {
				std::memcpy(std::addressof(state), bytes.data(), sizeof(state));
			}
			entry_.ring->release(entry_.slot);

			if (counters && raiseDropPeaks(target_.peaks, state)) {
				Logger::warn(
					"Render target {} dropped lights: {} local ones over the limit of {}, {} directional ones over the limit of {}, and all local lights in {} cells because the pool is full at a density of {}.",
					targetKey_.value(),
					state.droppedVisible,
					_config.maxVisibleLights,
					state.droppedDirectional,
					maxDirectionalLights,
					state.droppedCells,
					_config.density
				);
			}
			return true;
		}
	);
}

bool hg::engine::render::graph::raiseDropPeaks(ref<LightGridState> peaks_, ref<const LightGridState> state_) noexcept {
	auto raised = false;
	for (const auto counter : { &LightGridState::droppedVisible, &LightGridState::droppedDirectional, &LightGridState::droppedCells }) {
		if (state_.*counter > 0uL && state_.*counter / 2uL >= peaks_.*counter) {
			peaks_.*counter = state_.*counter;
			raised = true;
		}
	}
	return raised;
}
