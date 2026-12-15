#include "DirectionalShadowBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "DirectionalShadowPass.hpp"

import Engine.Accel.Effect;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

ResourceHandle hg::engine::render::graph::declareShadowMap(ref<BlockBuilder> builder_) {
	return builder_.resource(
		"shadowDir",
		ImageDesc {
			.format = vk::Format::eD32Sfloat,
			.extent = ExtentRule {
				.mode = ExtentRule::Mode::eFixed,
				.fixed = math::uivec3 { directionalShadowEdge, directionalShadowEdge, 1 },
				.scale = 1.F
			},
			.layers = graphics::cascadeCount,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = vk::ClearValue { vk::ClearDepthStencilValue { 1.F, 0u } }
		},
		Lifetime::eTransient,
		Unwritten::eClear,
		RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
	);
}

DirectionalShadowBlock::DirectionalShadowBlock(EffectRef effect_, const nmpt<const SceneInputs> inputs_) :
	_effect(std::move(effect_)),
	_inputs(inputs_) {
	if (_effect == nullptr || _inputs == nullptr) {
		throw std::invalid_argument("DirectionalShadowBlock requires an effect and scene inputs.");
	}
}

StringView DirectionalShadowBlock::name() const noexcept {
	return "directional-shadow";
}

void DirectionalShadowBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("sceneShadow"));

	const auto shadow = declareShadowMap(builder_);

	const auto instances = importSceneInstances(builder_, _inputs);

	auto pass = builder_.pass("directionalShadow", [shadow, inputs = _inputs] { return makeBody<DirectionalShadowPass>(shadow, inputs); });
	pass.kind(PassKind::eGraphics).effect(_effect);
	pass.reads(instances, Access::eStorageRead);
	pass.provides("view");
	pass.bind("model", instances);
	pass.raster(accel::RasterState { .depthCompareOp = accel::DepthCompareOp::eLessEqual });
	pass.writes(shadow, Access::eDepthWrite);
	pass.before(slot("lighting"));
}
