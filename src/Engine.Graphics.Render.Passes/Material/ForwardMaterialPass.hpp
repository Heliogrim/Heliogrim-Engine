#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "../Ibl/BrdfLutPass.hpp"
#include "../Light/LightGridConfig.hpp"
#include "../Shape/SceneInputs.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::engine::render::graph {
	/** Raw `VkImageView` of the albedo, normal and arm texture every material of the scene samples as `mat-static-0..2`. */
	// shortcut: one texture triple for the whole scene, owned by the caller; W16.1 resolves them per material through resource-table entries
	struct MaterialTextures {
		std::array<u64, 3uz> views;
		/* per slot, bound where its view is 0, so a material without a texture never binds a null view; 0 skips the bind */
		std::array<u64, 3uz> fallbacks {};
	};

	/** `brdf/brdf.vs.asl` with the embedded `brdfFragmentSource`, with position, uv and normal at vertex locations 0, 1 and 2. */
	[[nodiscard]] EffectRef makeBrdfMaterialEffect(const ShaderReaderRef reader_);

	// shortcut: forward material path kept until W15; Q15.4 moves opaque work to the visibility buffer
	/** Draws every scene draw into `sceneColor` and `sceneDepth`, one pipeline per material and a draw is skipped while its pipeline is not ready. */
	class ForwardMaterialPass final :
		public PassBody {
	public:
		ForwardMaterialPass(
			const ResourceHandle color_,
			const ResourceHandle depth_,
			const nmpt<const SceneInputs> inputs_,
			const nmpt<const MaterialTextures> textures_,
			const LightGridConfig lightGrid_
		) :
			_color(color_),
			_depth(depth_),
			_inputs(inputs_),
			_textures(textures_),
			_lightGrid(lightGrid_) {}

	private:
		ResourceHandle _color;
		ResourceHandle _depth;
		nmpt<const SceneInputs> _inputs;
		nmpt<const MaterialTextures> _textures;
		LightGridConfig _lightGrid;

	public:
		void record(ref<PassContext> context_) override;
	};
}
