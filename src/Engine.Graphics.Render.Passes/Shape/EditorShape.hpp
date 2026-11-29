#pragma once

#include "../Ibl/BrdfLutPass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import std;
#endif

namespace hg::engine::render::graph {
	/** The slots of an editor window: the reflow UI draws into `ui`, the window target contributes to `present`. */
	[[nodiscard]] Shape makeEditorShape();

	/** An editor window renderer: the editor shape with the reflow fragment, feature `editorUi` enabled. */
	[[nodiscard]] GraphRendererSpec makeEditorRendererSpec(
		const StringView name_,
		const ShaderReaderRef reader_,
		sptr<graphics::Device> device_
	);
}
