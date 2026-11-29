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

GraphRendererSpec hg::engine::render::graph::makeEditorRendererSpec(
	const StringView name_,
	const ShaderReaderRef reader_,
	sptr<graphics::Device> device_
) {
	auto inputs = make_sptr<UiInputs>();
	auto capture = make_sptr<ReflowCapture>(std::move(device_));
	inputs->defaultImage = capture->defaultImage();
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
		.inputs = [inputs, capture](ref<FrameRequest> request_, ref<ImportMap>, ref<Settings>, ref<FrameSync> sync_) {
			// the driver folds targetLayout into the settings hash, so a surface and an offscreen target compile apart
			inputs->targetLayout = request_.targetLayout == vk::ImageLayout::ePresentSrcKHR ? vk::ImageLayout::ePresentSrcKHR : vk::ImageLayout::eShaderReadOnlyOptimal;
			if (request_.sceneView != nullptr) {
				capture->fill(request_.targetKey, *request_.sceneView, *inputs, sync_);
				return;
			}

			// no scene view: draw nothing rather than the previous target's UI
			inputs->opaque.clear();
			inputs->alpha.clear();
		},
		.release = [capture](const u64 targetKey_) { capture->release(targetKey_); }
	};
}
