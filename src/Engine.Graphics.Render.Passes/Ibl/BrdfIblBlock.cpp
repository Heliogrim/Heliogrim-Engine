#include "BrdfIblBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

BrdfIblBlock::BrdfIblBlock(EffectRef lutEffect_, BrdfLutPass::AfterDraw afterDraw_) :
	_lutEffect(std::move(lutEffect_)),
	_afterDraw(std::move(afterDraw_)) {
	if (_lutEffect == nullptr) {
		throw std::invalid_argument("BrdfIblBlock requires a lut effect.");
	}
}

StringView BrdfIblBlock::name() const noexcept {
	return "brdf-ibl";
}

void BrdfIblBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("sceneView"));

	// A fixed extent makes the persistent resource device scoped: shared by every target, rendered once.
	const auto lut = builder_.resource(
		"brdfLut",
		ImageDesc {
			.format = vk::Format::eR16G16Sfloat,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { brdfLutSize, brdfLutSize, 1 }, .scale = 1.F },
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None
		},
		Lifetime::ePersistent,
		Unwritten::eClear,
		RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
	);
	auto pass = builder_.pass("brdfLut", [lut, hook = _afterDraw] { return makeBody<BrdfLutPass>(lut, hook); });
	pass.effect(_lutEffect).runs(RunPolicy::eOnceUntilInvalidated);
	pass.writes(lut, Access::eColorWrite);
	builder_.slot(slot("lighting")).contributes(lut);
}
