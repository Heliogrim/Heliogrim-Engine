#include "SkyBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "SkyPass.hpp"

import Engine.Accel.Effect;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

SkyBlock::SkyBlock(EffectRef effect_, const SkyShape sky_, const nmpt<const SceneInputs> inputs_, const vk::Format colorFormat_) :
	_effect(std::move(effect_)),
	_sky(sky_),
	_inputs(inputs_),
	_colorFormat(colorFormat_) {
	if (_effect == nullptr || _inputs == nullptr) {
		throw std::invalid_argument("SkyBlock requires an effect and scene inputs.");
	}

	if (_sky.format == vk::Format::eUndefined || _sky.edge == 0uL || _sky.mips == 0uL) {
		throw std::invalid_argument("SkyBlock requires a sky shape.");
	}
}

SkyBlock::SkyBlock(
	EffectRef effect_,
	const nmpt<const SkyShape> sky_,
	const nmpt<const SceneInputs> inputs_,
	const vk::Format colorFormat_
) :
	_effect(std::move(effect_)),
	_sky(),
	_skySource(sky_),
	_inputs(inputs_),
	_colorFormat(colorFormat_) {
	if (_effect == nullptr || _inputs == nullptr || _skySource == nullptr) {
		throw std::invalid_argument("SkyBlock requires an effect, a sky shape and scene inputs.");
	}
}

StringView SkyBlock::name() const noexcept {
	return "sky";
}

void SkyBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("sceneSky"));

	const auto targets = declareSceneTargets(builder_, _colorFormat);

	// declare runs on a compile task while the source's fill stores the shape
	// shortcut: a compile requested for one sky may see the next one and cache it under the old key; snapshot the shape into the compile request once Settings carries more than a hash
	const auto shape = _skySource != nullptr ? std::atomic_ref { *const_cast<ptr<SkyShape>>(_skySource.get()) }.load() : _sky;
	// no skybox (or not filled yet): scene colour keeps its clear; a sky arriving changes Settings::hash and recompiles
	if (shape.format == vk::Format::eUndefined || shape.edge == 0uL || shape.mips == 0uL) {
		return;
	}

	const auto sky = importSkyEnvironment(builder_, shape);

	auto pass = builder_.pass(
		"sky",
		[color = targets.color, depth = targets.depth, inputs = _inputs] { return makeBody<SkyPass>(color, depth, inputs); }
	);
	pass.kind(PassKind::eGraphics).effect(_effect);
	pass.reads(sky, Access::eSampled);
	pass.reads(targets.depth, Access::eDepthRead);
	pass.bind("mat-static-0", sky).provides("view").provides("mat-static-0-sampler");
	// shortcut: sky depth sits at the cube, not the far plane; move to xyww when a real depth pre-draw lands (Q15.4).
	pass.raster(accel::RasterState { .depthCompareOp = accel::DepthCompareOp::eLessEqual });
	pass.writes(targets.color, Access::eColorWrite);
	pass.before(slot("lighting"));
}
