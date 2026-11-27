#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "BrdfLutPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::engine::render::graph {
	/** Edge, mip count and format of the legacy prefilter cube (`TmpBrdfPrefPass`) and irradiance cube (`TmpBrdfIrradPass`). */
	inline constexpr u32 brdfPrefilterSize = 512uL;
	inline constexpr u32 brdfPrefilterMips = 10uL;
	inline constexpr u32 brdfPrefilterSamples = 32uL;
	inline constexpr u32 brdfIrradianceSize = 64uL;
	inline constexpr u32 brdfIrradianceMips = 7uL;

	/** The legacy `cubeGen.vs.asl` with `brdfPref.gen.fs.asl` / `brdfIrrad.gen.fs.asl`. */
	[[nodiscard]] EffectRef makeBrdfPrefilterEffect(ref<const ShaderReader> reader_);

	[[nodiscard]] EffectRef makeBrdfIrradianceEffect(ref<const ShaderReader> reader_);

	/**
	 * Draws the cube (36 vertices) once per mip and face into the cube resource bound through its handle.
	 * shortcut: the skybox, sampler and view-matrix bindings and the per-face matrix (legacy: multiview) are not wired yet; upgrade with the descriptor binding of the graph.
	 */
	class BrdfCubePass :
		public PassBody {
	public:
		/** Test hook, called once per `record`. */
		using OnRecord = std::function<void()>;

	private:
		ResourceHandle _handle;
		u32 _size;
		u32 _mips;
		bool _roughness;
		OnRecord _onRecord;

	public:
		BrdfCubePass(const ResourceHandle handle_, const u32 size_, const u32 mips_, const bool roughness_, OnRecord onRecord_) :
			_handle(handle_),
			_size(size_),
			_mips(mips_),
			_roughness(roughness_),
			_onRecord(std::move(onRecord_)) {}

	public:
		void record(ref<PassContext> context_) override;
	};

	class BrdfPrefilterPass final :
		public BrdfCubePass {
	public:
		BrdfPrefilterPass(const ResourceHandle handle_, OnRecord onRecord_) :
			BrdfCubePass(handle_, brdfPrefilterSize, brdfPrefilterMips, true, std::move(onRecord_)) {}
	};

	class BrdfIrradiancePass final :
		public BrdfCubePass {
	public:
		BrdfIrradiancePass(const ResourceHandle handle_, OnRecord onRecord_) :
			BrdfCubePass(handle_, brdfIrradianceSize, brdfIrradianceMips, false, std::move(onRecord_)) {}
	};
}
