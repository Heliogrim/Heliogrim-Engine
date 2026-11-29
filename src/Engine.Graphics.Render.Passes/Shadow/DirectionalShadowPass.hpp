#pragma once

#include "../Ibl/BrdfLutPass.hpp"
#include "../Shape/SceneInputs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::engine::render::graph {
	/** The legacy `shadow/shadowDir.vs.asl` with `shadow/shadowDir.fs.asl`. */
	[[nodiscard]] EffectRef makeDirectionalShadowEffect(const ShaderReaderRef reader_);

	/** Clears each layer of `shadowDir` to 1 and draws every scene draw into it with that layer's cascade index. */
	class DirectionalShadowPass final :
		public PassBody {
	public:
		DirectionalShadowPass(const ResourceHandle shadow_, const nmpt<const SceneInputs> inputs_);

	private:
		ResourceHandle _shadow;
		nmpt<const SceneInputs> _inputs;

	public:
		void record(ref<PassContext> context_) override;
	};
}
