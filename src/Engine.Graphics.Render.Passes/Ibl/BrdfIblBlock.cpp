#include "BrdfIblBlock.hpp"

import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	const auto brdfResting = RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled };

	// A fixed extent makes the persistent resource device scoped: shared by every target, rendered once.
	[[nodiscard]] ResourceHandle lutImage(ref<BlockBuilder> builder_);

	[[nodiscard]] ResourceHandle cubeImage(
		ref<BlockBuilder> builder_,
		const StringView name_,
		const u32 size_,
		const u32 mips_,
		const vk::Format format_
	);

	[[nodiscard]] ResourceHandle prefilterImage(ref<BlockBuilder> builder_);

	[[nodiscard]] ResourceHandle irradianceImage(ref<BlockBuilder> builder_);
}

BrdfImages hg::engine::render::graph::declareBrdfImages(ref<BlockBuilder> builder_) {
	return BrdfImages { lutImage(builder_), prefilterImage(builder_), irradianceImage(builder_) };
}

ResourceHandle hg::engine::render::graph::declareBrdfLut(ref<BlockBuilder> builder_, EffectRef effect_, BrdfLutPass::OnRecord onRecord_) {
	const auto lut = lutImage(builder_);
	auto pass = builder_.pass("brdfLut", [lut, hook = onRecord_] { return makeBody<BrdfLutPass>(lut, hook); });
	pass.effect(effect_).runs(RunPolicy::eOnceUntilInvalidated);
	pass.writes(lut, Access::eColorWrite);
	builder_.slot(slot("lighting")).contributes(lut);
	return lut;
}

BrdfIblBlock::BrdfIblBlock(
	EffectRef lutEffect_,
	BrdfLutPass::OnRecord onRecord_,
	EffectRef prefilterEffect_,
	EffectRef irradianceEffect_,
	BrdfCubePass::OnRecord onPrefilter_,
	BrdfCubePass::OnRecord onIrradiance_,
	SkyShape sky_
) :
	_lutEffect(std::move(lutEffect_)),
	_onRecord(std::move(onRecord_)),
	_prefilterEffect(std::move(prefilterEffect_)),
	_irradianceEffect(std::move(irradianceEffect_)),
	_onPrefilter(std::move(onPrefilter_)),
	_onIrradiance(std::move(onIrradiance_)),
	_sky(sky_) {
	if (_lutEffect == nullptr) {
		throw std::invalid_argument("BrdfIblBlock requires a lut effect.");
	}

	if (_prefilterEffect != nullptr && _irradianceEffect != nullptr && (_sky.format == vk::Format::eUndefined || _sky.edge == 0uL || _sky.
		mips == 0uL)) {
		throw std::invalid_argument("BrdfIblBlock requires a sky shape with prefilter and irradiance effects.");
	}
}

BrdfIblBlock::BrdfIblBlock(
	EffectRef lutEffect_,
	BrdfLutPass::OnRecord onRecord_,
	EffectRef prefilterEffect_,
	EffectRef irradianceEffect_,
	BrdfCubePass::OnRecord onPrefilter_,
	BrdfCubePass::OnRecord onIrradiance_,
	const nmpt<const SkyShape> sky_
) :
	_lutEffect(std::move(lutEffect_)),
	_onRecord(std::move(onRecord_)),
	_prefilterEffect(std::move(prefilterEffect_)),
	_irradianceEffect(std::move(irradianceEffect_)),
	_onPrefilter(std::move(onPrefilter_)),
	_onIrradiance(std::move(onIrradiance_)),
	_sky(),
	_skySource(sky_) {
	if (_lutEffect == nullptr || _skySource == nullptr) {
		throw std::invalid_argument("BrdfIblBlock requires a lut effect and a sky shape.");
	}
}

StringView BrdfIblBlock::name() const noexcept {
	return "brdf-ibl";
}

ResourceHandle hg::engine::render::graph::importSkyEnvironment(ref<BlockBuilder> builder_, const SkyShape sky_) {
	return builder_.import(
		"skyEnvironment",
		ImageDesc {
			.format = sky_.format,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { sky_.edge, sky_.edge, 1 }, .scale = 1.F },
			.layers = 6,
			.mips = sky_.mips,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None,
			.cube = true
		},
		RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
	);
}

void BrdfIblBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("sceneView"));

	std::ignore = declareBrdfLut(builder_, _lutEffect, _onRecord);

	if (_prefilterEffect == nullptr || _irradianceEffect == nullptr) {
		return;
	}

	// The sky is owned by the scene view; its identity decides when the outputs are stale.
	// declare runs on a compile task while the source's fill stores the shape (see SkyBlock::declare)
	const auto shape = _skySource != nullptr ? std::atomic_ref { *const_cast<ptr<SkyShape>>(_skySource.get()) }.load() : _sky;
	// no skybox: prefilter and irradiance stay cleared (unlit ambient) until a sky recompiles the graph
	if (shape.format == vk::Format::eUndefined || shape.edge == 0uL || shape.mips == 0uL) {
		return;
	}

	const auto sky = importSkyEnvironment(builder_, shape);
	const auto [lut, prefilter, irradiance] = declareBrdfImages(builder_);

	auto prefilterPass = builder_.pass(
		"brdfPrefilter",
		[prefilter, hook = _onPrefilter] { return makeBody<BrdfPrefilterPass>(prefilter, hook); }
	);
	prefilterPass.effect(_prefilterEffect).runs(RunPolicy::eOnChange, sky);
	prefilterPass.reads(sky, Access::eSampled);
	prefilterPass.bind("skybox", sky).provides("view-matrix").provides("skybox-sampler");
	prefilterPass.writes(prefilter, Access::eColorWrite);
	prefilterPass.views(0x3FuL);

	auto irradiancePass = builder_.pass(
		"brdfIrradiance",
		[irradiance, hook = _onIrradiance] { return makeBody<BrdfIrradiancePass>(irradiance, hook); }
	);
	irradiancePass.effect(_irradianceEffect).runs(RunPolicy::eOnChange, sky);
	irradiancePass.reads(sky, Access::eSampled);
	irradiancePass.bind("skybox", sky).provides("view-matrix").provides("skybox-sampler");
	irradiancePass.writes(irradiance, Access::eColorWrite);
	irradiancePass.views(0x3FuL);

	builder_.slot(slot("lighting")).contributes(prefilter);
	builder_.slot(slot("lighting")).contributes(irradiance);
}

/**/

namespace {
	// A fixed extent makes the persistent resource device scoped: shared by every target, rendered once.
	[[nodiscard]] ResourceHandle lutImage(ref<BlockBuilder> builder_) {
		return builder_.resource(
			"brdfLut",
			ImageDesc {
				.format = vk::Format::eR16G16Sfloat,
				.extent = ExtentRule {
					.mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { brdfLutSize, brdfLutSize, 1 }, .scale = 1.F
				},
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None
			},
			Lifetime::ePersistent,
			Unwritten::eClear,
			brdfResting
		);
	}

	[[nodiscard]] ResourceHandle cubeImage(
		ref<BlockBuilder> builder_,
		const StringView name_,
		const u32 size_,
		const u32 mips_,
		const vk::Format format_
	) {
		return builder_.resource(
			name_,
			ImageDesc {
				.format = format_,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { size_, size_, 1 }, .scale = 1.F },
				.layers = 6,
				.mips = mips_,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None,
				.cube = true
			},
			Lifetime::ePersistent,
			Unwritten::eClear,
			brdfResting
		);
	}

	[[nodiscard]] ResourceHandle prefilterImage(ref<BlockBuilder> builder_) {
		return cubeImage(builder_, "brdfPrefilter", brdfPrefilterSize, brdfPrefilterMips, vk::Format::eR16G16B16A16Sfloat);
	}

	[[nodiscard]] ResourceHandle irradianceImage(ref<BlockBuilder> builder_) {
		return cubeImage(builder_, "brdfIrradiance", brdfIrradianceSize, brdfIrradianceMips, vk::Format::eR32G32B32A32Sfloat);
	}
}
