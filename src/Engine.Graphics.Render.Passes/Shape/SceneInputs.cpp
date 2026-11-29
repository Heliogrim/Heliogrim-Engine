#include "SceneInputs.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

SceneTargets hg::engine::render::graph::declareSceneTargets(ref<BlockBuilder> builder_, const vk::Format colorFormat_) {
	const auto relative = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F };

	const auto color = builder_.resource(
		"sceneColor",
		ImageDesc {
			.format = colorFormat_,
			.extent = relative,
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			// persistent: without a clear the first writer loads last frame's colour, which smears wherever no sky draws
			.clear = vk::ClearValue { vk::ClearColorValue { 0.F, 0.F, 0.F, 1.F } }
		},
		Lifetime::ePersistent,
		Unwritten::eClear,
		RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
	);
	const auto depth = builder_.resource(
		"sceneDepth",
		ImageDesc {
			.format = vk::Format::eD32Sfloat,
			.extent = relative,
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = vk::ClearValue { vk::ClearDepthStencilValue { 1.F, 0u } }
		},
		Lifetime::eTransient,
		Unwritten::eClear
	);
	return SceneTargets { color, depth };
}

ResourceHandle hg::engine::render::graph::importSceneInstances(ref<BlockBuilder> builder_, ref<const SceneInputs> inputs_) {
	// a floor, not the count: declare runs before the first fill and the count must not key the compile; the import binds its whole buffer
	std::ignore = inputs_;
	const auto bytes = static_cast<u64>(sizeof(math::mat4));
	return builder_.import(
		"sceneInstances",
		BufferDesc {
			.size = SizeRule {
				.mode = SizeRule::Mode::eFixed, .bytes = bytes, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
			}
		},
		RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
	);
}
