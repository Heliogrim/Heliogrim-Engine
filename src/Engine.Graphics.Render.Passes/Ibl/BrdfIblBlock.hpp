#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

#include "BrdfCubePass.hpp"
#include "BrdfLutPass.hpp"

namespace hg::engine::render::graph {
	/** Declares the split-sum BRDF LUT, rendered once and kept for the device. Prefilter and irradiance follow in 14.2b. */
	class BrdfIblBlock final :
		public EffectBlock {
	private:
		EffectRef _lutEffect;
		BrdfLutPass::AfterDraw _afterDraw;
		EffectRef _prefilterEffect;
		EffectRef _irradianceEffect;
		BrdfCubePass::OnRecord _onPrefilter;
		BrdfCubePass::OnRecord _onIrradiance;

	public:
		/** Prefilter and irradiance are only declared when both of their effects are given; they follow the imported `skyEnvironment`. */
		explicit BrdfIblBlock(
			EffectRef lutEffect_,
			BrdfLutPass::AfterDraw afterDraw_ = {},
			EffectRef prefilterEffect_ = {},
			EffectRef irradianceEffect_ = {},
			BrdfCubePass::OnRecord onPrefilter_ = {},
			BrdfCubePass::OnRecord onIrradiance_ = {}
		);

		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
