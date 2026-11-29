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
	/** The legacy `skybox/sky.vs.asl` with `skybox/sky.fs.asl`. */
	[[nodiscard]] EffectRef makeSkyEffect(ref<const ShaderReader> reader_);

	/** Draws the sky cube (36 vertices) into `sceneColor` against `sceneDepth`, with the view and projection of the scene inputs. */
	class SkyPass final :
		public PassBody {
	private:
		ResourceHandle _color;
		ResourceHandle _depth;
		nmpt<const SceneInputs> _inputs;

	public:
		SkyPass(const ResourceHandle color_, const ResourceHandle depth_, const nmpt<const SceneInputs> inputs_) :
			_color(color_),
			_depth(depth_),
			_inputs(inputs_) {}

	public:
		void record(ref<PassContext> context_) override;
	};
}
