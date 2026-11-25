#include "__Test__Renderer.hpp"

import Engine.Accel.Effect;
import Engine.Common;
import Engine.Graphics.Render.Predefined;
import Engine.Graphics.Render.Subpass;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Legacy;
import Engine.Reflow.Render;

using namespace hg::engine::render::legacy;
using namespace hg::engine::render;
using namespace hg;

[[nodiscard]] static smr<engine::accel::AccelerationEffect> build_test_effect();

[[nodiscard]] static smr<engine::accel::GraphicsPipeline> build_test_pipeline();

TestRenderer::TestRenderer(
	mref<nmpt<graphics::cache::GlobalCacheCtrl>> globalCache_,
	mref<nmpt<graphics::memory::GlobalPooledAllocator>> globalGraphicsAllocator_
) noexcept :
	Renderer(
		Guid {},
		"Test-Renderer",
		makeCompileGraph(),
		nullptr,
		std::move(globalCache_),
		std::move(globalGraphicsAllocator_)
	) {}

TestRenderer::~TestRenderer() noexcept = default;

uptr<graph::legacy::CompileGraph> TestRenderer::makeCompileGraph() noexcept {

	auto graph = make_uptr<graph::legacy::CompileGraph>();
	graph->addExpectedProvision(graph::Provision { makeSceneColorSymbol() });

	/**/

	const nmpt<graph::legacy::Node> begin = graph->begin().get();
	const nmpt<graph::legacy::Node> end = graph->end().get();

	nmpt<graph::legacy::Node> cursor { begin };

	/**/

	auto beforeBarrier = make_smr<graph::legacy::BarrierNode>();
	auto brdfLutGen = make_smr<graph::legacy::CompileSubPassNode>();
	auto brdfPrefGen = make_smr<graph::legacy::CompileSubPassNode>();
	auto brdfIrradGen = make_smr<graph::legacy::CompileSubPassNode>();
	auto dummyProvider = make_smr<graph::legacy::CompileSubPassNode>();
	auto depthPrePass = make_smr<graph::legacy::CompileSubPassNode>();
	auto subpass = make_smr<graph::legacy::CompileSubPassNode>();
	auto skyBoxPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto dirShadowPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto matPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto ppPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto visualizePass = make_smr<graph::legacy::CompileSubPassNode>();
	auto endPass = make_smr<graph::legacy::CompileSubPassNode>();
	auto afterBarrier = make_smr<graph::legacy::BarrierNode>();

	auto uiPass = make_smr<graph::legacy::CompileSubPassNode>();

	/**/

	brdfLutGen->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<TmpBrdfLutPass>>();
			return node;
		}
	);

	brdfPrefGen->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<TmpBrdfPrefPass>>();
			return node;
		}
	);

	brdfIrradGen->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<TmpBrdfIrradPass>>();
			return node;
		}
	);

	dummyProvider->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<DummyProvider>>();
			return node;
		}
	);

	depthPrePass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<DepthPrePass>>();
			return node;
		}
	);

	subpass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<TriTestPass>>();
			// acceleration->addOutput(makeSceneColorSymbol());
			return node;
		}
	);

	skyBoxPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<SkyBoxPass>>();
			// acceleration->addOutput(makeSceneColorSymbol());
			return node;
		}
	);

	dirShadowPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<TmpDirectionalShadowPass>>();
			return node;
		}
	);

	matPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<MatTestPass>>();
			// acceleration->addOutput(makeSceneColorSymbol());
			return node;
		}
	);

	ppPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<PostProcessPass>>();
			// acceleration->addOutput(makeSceneColorSymbol());
			return node;
		}
	);

	visualizePass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<Visualize>>();
			// acceleration->addOutput(makeSceneColorSymbol());
			return node;
		}
	);

	endPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()
				->allocate<graph::legacy::SubPassNode<TmpEndPass>>(vk::ImageLayout::eShaderReadOnlyOptimal);
			return node;
		}
	);

	uiPass->setSubPassBuilder(
		[](cref<graph::legacy::CompilePassContext> ctx_) -> uptr<graph::legacy::SubPassNodeBase> {
			auto node = ctx_.getGraphNodeAllocator()->allocate<graph::legacy::SubPassNode<reflow::render::ReflowPass>>();
			// acceleration->addOutput(makeSceneColorSymbol());
			return node;
		}
	);

	/**/

	nmpt<graph::legacy::Node> nextCursor = beforeBarrier.get();
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(beforeBarrier));

	cursor = std::exchange(nextCursor, brdfLutGen.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(brdfLutGen));

	cursor = std::exchange(nextCursor, brdfPrefGen.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(brdfPrefGen));

	cursor = std::exchange(nextCursor, brdfIrradGen.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(brdfIrradGen));

	cursor = std::exchange(nextCursor, dummyProvider.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(dummyProvider));

	cursor = std::exchange(nextCursor, depthPrePass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(depthPrePass));

	cursor = std::exchange(nextCursor, skyBoxPass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(skyBoxPass));

	//cursor = std::exchange(nextCursor, subpass.get());
	//graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(subpass));

	cursor = std::exchange(nextCursor, dirShadowPass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(dirShadowPass));

	cursor = std::exchange(nextCursor, matPass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(matPass));

	//cursor = std::exchange(nextCursor, ppPass.get());
	//graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(ppPass));

	//cursor = std::exchange(nextCursor, visualizePass.get());
	//graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(visualizePass));

	//cursor = std::exchange(nextCursor, uiPass.get());
	//graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(uiPass));

	cursor = std::exchange(nextCursor, endPass.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(endPass));

	cursor = std::exchange(nextCursor, afterBarrier.get());
	graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(afterBarrier));

	/**/

	return graph;
}

/**/

smr<engine::accel::AccelerationEffect> build_test_effect() {

	auto vertexStage = make_smr<engine::accel::Stage>(
		engine::accel::StageFlagBits::eVertex
		// Vector<StageInput> {},
		// Vector<StageOutput> {
		//     StageOutput { TransferToken {}, TransferType::eForward, TransferDataType::eU8Vec3, DataOutputRate {} }
		// }
	);

	auto fragmentStage = make_smr<engine::accel::Stage>(
		engine::accel::StageFlagBits::eFragment
		// Vector<StageInput> {
		//     StageInput {
		//         TransferToken {}, TransferType::eForward, TransferDataType::eU8Vec3, DataInputRate::ePerInvocation
		//     },
		// },
		// Vector<StageOutput> {
		//     StageOutput { TransferToken {}, TransferType::eForward, TransferDataType::eU8Vec4, DataOutputRate {} }
		// }
	);

	/**/

	vertexStage->setIntermediate(
		makeIrIntermediate("test/render.vs.asl", ::hg::engine::accel::lang::ir::EntryKind::eVertex)
	);
	fragmentStage->setIntermediate(
		makeIrIntermediate("test/render.fs.asl", ::hg::engine::accel::lang::ir::EntryKind::eFragment)
	);

	/**/

	Guid guid;
	GuidGenerate(guid);

	return make_smr<engine::accel::AccelerationEffect>(
		std::move(guid),
		"test-render-effect",
		Vector<smr<engine::accel::Stage>> { std::move(vertexStage), std::move(fragmentStage) }
		// Vector<smr<const Symbol>> {},
		// Vector<smr<const Symbol>> { makeSceneColorSymbol() }
	);
}
