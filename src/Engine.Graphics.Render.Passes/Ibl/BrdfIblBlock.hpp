#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

#include "BrdfCubePass.hpp"
#include "BrdfLutPass.hpp"

namespace hg::engine::render::graph {
	/** The three persistent IBL images; declarations merge by name, so a lighting block asks for them here instead of spelling them again. */
	struct BrdfImages {
		ResourceHandle lut;
		ResourceHandle prefilter;
		ResourceHandle irradiance;
	};

	[[nodiscard]] BrdfImages declareBrdfImages(ref<BlockBuilder> builder_);

	/** Declares the persistent `brdfLut` image and its once-run pass, and contributes it to the lighting slot. */
	[[nodiscard]] ResourceHandle declareBrdfLut(ref<BlockBuilder> builder_, EffectRef effect_, BrdfLutPass::OnRecord onRecord_);

	/** Format, edge and mip count of the cube the scene view imports as `skyEnvironment`. */
	struct SkyShape {
		vk::Format format = vk::Format::eUndefined;
		u32 edge = 0uL;
		u32 mips = 0uL;
	};

	/** Imports the `skyEnvironment` cube; every block that touches it declares it here so the declarations merge. */
	[[nodiscard]] ResourceHandle importSkyEnvironment(ref<BlockBuilder> builder_, const SkyShape sky_);

	/**
	 * Declares the split-sum BRDF LUT, rendered once and kept for the device. With prefilter and irradiance effects it also
	 * declares both cubes, rendered from the imported `skyEnvironment` whenever its identity changes.
	 * The sky import is declared with the caller's `SkyShape`; changing that shape changes the declaration, so it needs a recompile by the caller.
	 */
	class BrdfIblBlock final :
		public EffectBlock {
	public:
		/** Prefilter and irradiance are only declared when both of their effects are given, then `sky_` is required (non-zero edge and mips). */
		explicit BrdfIblBlock(
			EffectRef lutEffect_,
			BrdfLutPass::OnRecord onRecord_ = {},
			EffectRef prefilterEffect_ = {},
			EffectRef irradianceEffect_ = {},
			BrdfCubePass::OnRecord onPrefilter_ = {},
			BrdfCubePass::OnRecord onIrradiance_ = {},
			const SkyShape sky_ = {}
		);

		/** As above with the shape owned by `sky_`, read and validated when declared. */
		BrdfIblBlock(
			EffectRef lutEffect_,
			BrdfLutPass::OnRecord onRecord_,
			EffectRef prefilterEffect_,
			EffectRef irradianceEffect_,
			BrdfCubePass::OnRecord onPrefilter_,
			BrdfCubePass::OnRecord onIrradiance_,
			const nmpt<const SkyShape> sky_
		);

	private:
		EffectRef _lutEffect;
		BrdfLutPass::OnRecord _onRecord;
		EffectRef _prefilterEffect;
		EffectRef _irradianceEffect;
		BrdfCubePass::OnRecord _onPrefilter;
		BrdfCubePass::OnRecord _onIrradiance;
		SkyShape _sky;
		nmpt<const SkyShape> _skySource = nullptr;

	public:
		[[nodiscard]] StringView name() const noexcept override;

		void declare(ref<BlockBuilder> builder_) const override;
	};
}
