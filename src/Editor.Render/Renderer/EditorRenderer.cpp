#include "EditorRenderer.hpp"

import Engine.Common;
import Engine.Graphics.Render.Predefined;
import Engine.Graphics.Render.Subpass;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Legacy;
import Engine.Reflow.Render;

using namespace hg::editor::render;
using namespace hg::engine::render::legacy;
using namespace hg::engine::render;
using namespace hg;

EditorRenderer::EditorRenderer(
	mref<nmpt<engine::graphics::cache::GlobalCacheCtrl>> globalCache_,
	mref<nmpt<engine::graphics::memory::GlobalPooledAllocator>> globalGraphicsAllocator_
) noexcept :
	Renderer(
		Guid { static_cast<u32>("__Static__Proxy"_typeId.data), 0u, 0u, "Editor-Renderer"_typeId.data },
		"Editor-Renderer",
		makeCompileGraph(),
		nullptr,
		std::move(globalCache_),
		std::move(globalGraphicsAllocator_)
	) {}

EditorRenderer::~EditorRenderer() noexcept = default;

uptr<engine::render::graph::legacy::CompileGraph> EditorRenderer::makeCompileGraph() noexcept {

	auto graph = make_uptr<graph::legacy::CompileGraph>();
	graph->addExpectedProvision(graph::Provision { makeSceneColorSymbol() });

	/**/

	const nmpt<graph::legacy::Node> begin = graph->begin().get();
	const nmpt<graph::legacy::Node> end = graph->end().get();

	nmpt<graph::legacy::Node> cursor = begin;

	/**/

	auto beforeBarrier = make_smr<graph::legacy::BarrierNode>();
	auto beginPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto uiPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto endPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto afterBarrier = make_smr<graph::legacy::BarrierNode>();

	/**/

	beginPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()
				->allocate<graph::legacy::SubPassNode<DummyProvider>>();
			return node;
		}
	);

	uiPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()
				->allocate<graph::legacy::SubPassNode<engine::reflow::render::ReflowPass>>();
			return node;
		}
	);

	endPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()
				->allocate<graph::legacy::SubPassNode<TmpEndPass>>(vk::ImageLayout::ePresentSrcKHR);
			return node;
		}
	);

	/**/

	nmpt<graph::legacy::Node> nextCursor = beforeBarrier.get();
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(beforeBarrier));

	cursor = std::exchange(nextCursor, beginPass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(beginPass));

	cursor = std::exchange(nextCursor, uiPass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(uiPass));

	cursor = std::exchange(nextCursor, endPass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(endPass));

	cursor = std::exchange(nextCursor, afterBarrier.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(afterBarrier));

	/**/

	return graph;
}
