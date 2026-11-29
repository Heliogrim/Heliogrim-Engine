#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "SceneInputs.hpp"
#include "../Ibl/BrdfIblBlock.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import std;
#endif

namespace hg::engine::render::graph {
	/** What `SceneViewSource::fill` reads from a scene view: the inputs, the imports and the sky shape they were declared with. */
	struct SceneViewFrame {
		SceneInputs inputs {};
		ImportMap imports {};
		SkyShape sky {};
	};

	/**
	 * Fills the scene inputs and imports of one frame from a scene view; one instance per renderer, refilled before each frame.
	 * shortcut: two viewports share one source, safe only while RenderTickStage ticks targets one after another and `frame` records synchronously; give each target its own source when targets record in parallel.
	 */
	class SceneViewSource {
	private:
		SceneInputs _inputs {};
		SkyShape _sky {};

		/* what the draws of `_inputs` point at, kept until the next fill */
		Vector<std::pair<graphics::VertexBufferView, graphics::IndexBufferView>> _buffers;

	public:
		[[nodiscard]] nmpt<const SceneInputs> inputs() const noexcept;

		/** What the sky and IBL blocks declare `skyEnvironment` from. */
		[[nodiscard]] nmpt<const SkyShape> skyShape() const noexcept;

		/** Rebuilds inputs and imports; changes `Settings::hash` when the sky's image shape changed (recompile, design 5.3). */
		void fill(ref<const graphics::scene::SceneView> view_, ref<ImportMap> imports_, ref<Settings> settings_);

		/** As above from what a scene view yields; the draws of `frame_` must outlive the next fill. */
		void fill(mref<SceneViewFrame> frame_, ref<ImportMap> imports_, ref<Settings> settings_);
	};
}
