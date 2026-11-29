#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "SceneInputs.hpp"
#include "../Ibl/BrdfIblBlock.hpp"
#include "../Material/ForwardMaterialPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Resource;
import std;
#endif

namespace hg::engine::render::graph {
	/** What `SceneViewSource::fill` reads from a scene view: the inputs, the imports and the sky shape they were declared with. */
	struct SceneViewFrame {
		SceneInputs inputs {};
		ImportMap imports {};
		SkyShape sky {};
		MaterialTextures textures {};
	};

	/**
	 * Fills the scene inputs and imports of one frame from a scene view; one instance per renderer, refilled before each frame.
	 * shortcut: two viewports share one source, safe only while RenderTickStage ticks targets one after another and `frame` records synchronously; give each target its own source when targets record in parallel.
	 */
	class SceneViewSource {
	private:
		SceneInputs _inputs {};
		SkyShape _sky {};

		/* mat-static-0..2 of the first drawn material, what `textures()` hands the forward material block */
		MaterialTextures _textures {};

		/* what the draws of `_inputs` point at, kept until the next fill */
		Vector<std::pair<graphics::VertexBufferView, graphics::IndexBufferView>> _buffers;
		/* the material, geometry and sky texture guards of the last fill, released at the next */
		Vector<resource::ManageGuard> _guards;

		/* per import name (a string literal, so the view stays valid): the handle last imported and its serial, bumped when the handle changes */
		DenseMap<StringView, std::pair<u64, u64>> _serials;
		/* the import names of the last fill; the next fill erases those it no longer yields */
		Vector<String> _imported;

		[[nodiscard]] u64 serial(StringView name_, u64 handle_);

	public:
		[[nodiscard]] nmpt<const SceneInputs> inputs() const noexcept;

		/** What the sky and IBL blocks declare `skyEnvironment` from. */
		[[nodiscard]] nmpt<const SkyShape> skyShape() const noexcept;

		/** mat-static-0..2 of the first drawn material; refilled with the inputs. */
		[[nodiscard]] nmpt<const MaterialTextures> textures() const noexcept;

		/** Rebuilds inputs and imports; changes `Settings::hash` when the sky's image shape changed (recompile, design 5.3). */
		void fill(ref<const graphics::scene::SceneView> view_, ref<ImportMap> imports_, ref<Settings> settings_);

		/** As above from what a scene view yields, for tests without a scene view; the draws of `frame_` must outlive the next fill. */
		void fill(mref<SceneViewFrame> frame_, ref<ImportMap> imports_, ref<Settings> settings_);
	};

	/** "Editor-Viewport-Renderer"-like spec named `name_`: Depth, Sky, BrdfIbl, DirectionalShadow, ForwardMaterial and End over `makeSceneShape()`, filled from the request's scene view. */
	[[nodiscard]] GraphRendererSpec makeSceneViewRendererSpec(StringView name_, ref<const ShaderReader> reader_);

	/** As above over the caller's `source_`, so tests can fill it without a scene view. */
	[[nodiscard]] GraphRendererSpec makeSceneViewRendererSpec(StringView name_, ref<const ShaderReader> reader_, mref<sptr<SceneViewSource>> source_);
}
