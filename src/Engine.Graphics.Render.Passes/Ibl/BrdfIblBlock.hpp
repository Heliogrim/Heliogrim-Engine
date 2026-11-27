#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

#include "BrdfLutPass.hpp"

namespace hg::engine::render::graph {
	/** Declares the split-sum BRDF LUT, rendered once and kept for the device. Prefilter and irradiance follow in 14.2b. */
	class BrdfIblBlock final :
		public EffectBlock {
	private:
		EffectRef _lutEffect;
		BrdfLutPass::AfterDraw _afterDraw;

	public:
		explicit BrdfIblBlock(EffectRef lutEffect_, BrdfLutPass::AfterDraw afterDraw_ = {});

		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
