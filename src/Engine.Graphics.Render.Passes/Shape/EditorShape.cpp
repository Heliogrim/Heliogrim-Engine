#include "EditorShape.hpp"

#include "../Ui/ReflowFragment.hpp"

import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

Shape hg::engine::render::graph::makeEditorShape() {
	return Shape { "editor", { slot("ui"), slot("present") } };
}

GraphRendererSpec hg::engine::render::graph::makeEditorRendererSpec(const StringView name_, ref<const ShaderReader> reader_) {
	// shortcut: no ReflowCapture yet, so the inputs stay empty and the window only clears; fill them from the scene view's UISceneModel with it
	auto inputs = make_sptr<UiInputs>();
	return GraphRendererSpec {
		.name = name_,
		.shape = makeEditorShape(),
		.blocks = [effect = makeUiEffect(reader_), inputs](ref<BlockRegistry> registry_) {
			if (not registry_.add(make_uptr<ReflowFragment>(effect, inputs.get())).has_value()) {
				throw std::logic_error("The editor registry rejected the reflow fragment.");
			}
		},
		.features = { feature("editorUi") },
		// the driver keeps the inputs function, so it owns the inputs the fragment points at
		.inputs = [inputs](ref<FrameRequest>, ref<ImportMap>, ref<Settings>, ref<FrameSync>) {}
	};
}
