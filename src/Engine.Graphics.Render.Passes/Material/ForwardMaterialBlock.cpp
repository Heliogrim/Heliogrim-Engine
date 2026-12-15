#include "ForwardMaterialBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "../Ibl/BrdfIblBlock.hpp"
#include "../Shadow/DirectionalShadowBlock.hpp"

import Engine.Accel.Effect;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] ResourceHandle importFixed(
		ref<BlockBuilder> builder_,
		const StringView name_,
		const u64 bytes_,
		const Access resting_ = Access::eStorageRead
	);
}

ResourceHandle hg::engine::render::graph::importSceneLights(ref<BlockBuilder> builder_, const nmpt<const SceneInputs> inputs_) {
	const auto lights = importFixed(builder_, "sceneLights", static_cast<u64>(sceneLightCapacity) * sizeof(graphics::GlslLight));
	// before any reader, so only the passes declared after it wait for the upload
	declareSceneLightUpload(builder_, lights, inputs_);
	return lights;
}

ResourceHandle hg::engine::render::graph::importSceneLightInfo(ref<BlockBuilder> builder_) {
	// a uniform read: bind() declares it as eSampled
	return importFixed(builder_, "sceneLightInfo", sizeof(graphics::GlslSceneLightInfo), Access::eSampled);
}

ForwardMaterialBlock::ForwardMaterialBlock(
	EffectRef effect_,
	const nmpt<const SceneInputs> inputs_,
	const vk::Format colorFormat_,
	const nmpt<const MaterialTextures> textures_
) :
	_effect(std::move(effect_)),
	_inputs(inputs_),
	_colorFormat(colorFormat_),
	_textures(textures_) {
	if (_effect == nullptr || _inputs == nullptr || _textures == nullptr) {
		throw std::invalid_argument("ForwardMaterialBlock requires an effect, scene inputs and material textures.");
	}
}

StringView ForwardMaterialBlock::name() const noexcept {
	return "forward-material";
}

void ForwardMaterialBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("sceneMaterial"));

	const auto targets = declareSceneTargets(builder_, _colorFormat);
	const auto images = declareBrdfImages(builder_);
	const auto shadow = declareShadowMap(builder_);
	const auto shadows = importSceneShadows(builder_);
	const auto instances = importSceneInstances(builder_, _inputs);
	const auto lights = importSceneLights(builder_, _inputs);
	const auto lightInfo = importSceneLightInfo(builder_);

	auto pass = builder_.pass(
		"forwardMaterial",
		[color = targets.color, depth = targets.depth, inputs = _inputs, textures = _textures] {
			return makeBody<ForwardMaterialPass>(color, depth, inputs, textures);
		}
	);
	pass.kind(PassKind::eGraphics).effect(_effect);
	pass.reads(images.lut, Access::eSampled);
	pass.reads(images.prefilter, Access::eSampled);
	pass.reads(images.irradiance, Access::eSampled);
	pass.reads(shadow, Access::eSampled);
	pass.reads(shadows, Access::eStorageRead);
	pass.reads(instances, Access::eStorageRead);
	pass.reads(lights, Access::eStorageRead);
	pass.bind("brdf-lut", images.lut);
	pass.bind("brdf-pref", images.prefilter);
	pass.bind("brdf-irrad", images.irradiance);
	pass.bind("shadow-dir", shadow);
	pass.bind("model", instances);
	pass.bind("lights", lights);
	pass.bind("light-info", lightInfo);
	pass.bind("shadows", shadows);
	pass.provides("view");
	for (const auto id : {
		     "brdf-lut-sampler"sv, "brdf-pref-sampler"sv, "brdf-irrad-sampler"sv, "shadow-dir-sampler"sv,
		     "mat-static-0"sv, "mat-static-1"sv, "mat-static-2"sv,
		     "mat-static-0-sampler"sv, "mat-static-1-sampler"sv, "mat-static-2-sampler"sv
	     }) {
		pass.provides(id);
	}

	pass.raster(
		accel::RasterState {
			.depthCompareOp = accel::DepthCompareOp::eLessEqual,
			.culling = accel::FaceCulling::eFront,
			.winding = accel::FaceWinding::eCcw
		}
	);
	pass.writes(targets.color, Access::eColorWrite);
	pass.writes(targets.depth, Access::eDepthWrite);
	pass.in(slot("lighting"));
}

/**/

namespace {
	[[nodiscard]] ResourceHandle importFixed(ref<BlockBuilder> builder_, const StringView name_, const u64 bytes_, const Access resting_) {
		return builder_.import(
			name_,
			BufferDesc {
				.size = SizeRule {
					.mode = SizeRule::Mode::eFixed, .bytes = bytes_, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				}
			},
			RestingState { vk::ImageLayout::eUndefined, resting_ }
		);
	}
}
