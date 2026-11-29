#include "EndBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "../Shape/SceneInputs.hpp"

import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

EndBlock::EndBlock(const vk::Format targetFormat_) :
	_targetFormat(targetFormat_) {}

StringView EndBlock::name() const noexcept {
	return "end";
}

void EndBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("present"));

	// shortcut: no present pass, the swapchain copy comes with Task 17
	const auto targets = declareSceneTargets(builder_, _targetFormat);
	builder_.slot(slot("present")).contributes(targets.color);
}
