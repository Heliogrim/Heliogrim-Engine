#include "test.hpp"

#include "Builder/BLinkVisitor.hpp"
#include "Builder/Builder.hpp"
#include "Builder/BuilderVisitor.hpp"
#include "Builder/FLinkVisitor.hpp"
#include "Builder/LinkMode.hpp"
#include "Builder/Linker.hpp"
#include "CompileGraph.hpp"
#include "Compile/CompileRequest.hpp"
#include "Compile/CompileVisitor.hpp"
#include "Compile/RenderGraphCompiler.hpp"
#include "Component/AnchorComponent.hpp"
#include "Component/BarrierComponent.hpp"
#include "Component/Component.hpp"
#include "Component/ProviderComponent.hpp"
#include "Component/RuntimeComponent.hpp"
#include "Debug/DebugVisitor.hpp"
#include "Memory/GraphNodeAllocator.hpp"
#include "Node/Auxiliary.hpp"
#include "Node/CompileNode.hpp"
#include "Node/Compile/CompileBinNode.hpp"
#include "Node/Compile/CompileSubpassNode.hpp"
#include "Node/Node.hpp"
#include "Node/RuntimeNode.hpp"
#include "Node/Runtime/AnchorNode.hpp"
#include "Node/Runtime/BarrierNode.hpp"
#include "Node/Runtime/BinNode.hpp"
#include "Node/Runtime/ConvergeNode.hpp"
#include "Node/Runtime/DivergeNode.hpp"
#include "Node/Runtime/Helper/VkDescriptorWriter.hpp"
#include "Node/Runtime/ProviderNode.hpp"
#include "Node/Runtime/SLNode.hpp"
#include "Node/Runtime/SelectorNode.hpp"
#include "Node/Runtime/SubpassNode.hpp"
#include "Pass/CompilePass.hpp"
#include "Pass/CompilePassContext.hpp"
#include "Pass/ExecutionPass.hpp"
#include "Pass/ExecutionPassContext.hpp"
#include "Pass/IterationPass.hpp"
#include "Pass/IterationPassContext.hpp"
#include "Pass/RenderGraphPass.hpp"
#include "Pass/ResolvePass.hpp"
#include "Pass/ResolvePassContext.hpp"
#include "RuntimeGraph.hpp"
#include "SubPass.hpp"
#include "Symbol/Observed.hpp"
#include "Symbol/ScopedSymbolContext.hpp"
#include "Symbol/Subscribed.hpp"
#include "Symbol/SymbolContext.hpp"
#include "Symbol/SymbolizedResource.hpp"
#include "Visitor/Visitor.hpp"

#include <cassert>
#include <Engine.Common/__macro.hpp>

import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.Loader;
import Engine.Graphics.Material;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Predefined;
import Engine.Graphics.RenderGraph;
import Engine.Logging;
import Engine.Resource;

using namespace hg::engine::render::graph::legacy;
using namespace hg::engine::render;
using namespace hg::engine::graphics;
using namespace hg;

/**/

auto make_test_graph() -> uptr<graph::legacy::CompileGraph>;

static std::map<string, smr<graph::Description>> static_desc_map {};
static std::map<string, smr<graph::Symbol>> static_symbol_map {};

void hg::test_graph_process() {

	/* Prepare */

	IM_CORE_LOG("Creating Graphs to process...");
	const auto compileGraph = make_smr<graph::legacy::CompileGraph>(make_test_graph());

	IM_CORE_LOG("Compile graph to runtime graph...");
	graph::legacy::RenderGraphCompiler rgc {};

	/* Initial */

	auto runtimeGraph = rgc(
		graph::legacy::CompileRequest {
			compileGraph, { makeSceneColorSymbol() }
		}
	);

	IM_CORE_LOG("Building render pipeline from runtime graph...");
	//const render::pipeline::BaseBuilder baseBuilder {};
	//auto pipe = baseBuilder(std::move(runtimeGraph));

	/* Iterative Update */

	//const render::pipeline::StreamBuilder streamBuilder {};

	//while (true) {
	//
	//    auto nextRuntimeGraph = rgc(
	//        graph::legacy::CompileRequest {
	//            compileGraph, { makeSceneColorSymbol() }
	//        }
	//    );
	//
	//    /**/
	//
	//    IM_CORE_LOG("Iterative update of render pipeline with next runtime graph...");
	//    pipe = streamBuilder(std::move(pipe), std::move(nextRuntimeGraph));
	//
	//    IM_CORE_LOG("Executing updated render pipeline...");
	//    pipe->operator()(nullptr);
	//}
}

void setup_descriptions(ref<std::map<string, smr<graph::Description>>> map_) {

	map_["camera"] = make_smr<>(new graph::SceneViewDescription()).into<graph::Description>();
	map_["depthBuffer"] = make_smr<graph::TextureDescription>(
		new graph::TextureDescription(
			graph::TextureDescription {
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureType::e2d },
				{ graph::DescriptionValueMatchingMode::eCovariant, engine::graphics::TextureFormat::eD32Sfloat },
				{ graph::DescriptionValueMatchingMode::eInvariant, 1uL },
				{}
			}
		)
	).into<graph::Description>();
	map_["linearColorBuffer"] = make_smr<graph::TextureDescription>(
		new graph::TextureDescription(
			graph::TextureDescription {
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureType::e2d },
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureFormat::eR8G8B8A8Unorm },
				{ graph::DescriptionValueMatchingMode::eCovariant, 1uL },
				{}
			}
		)
	).into<graph::Description>();
	map_["displayColorBuffer"] = make_smr<graph::TextureDescription>(
		new graph::TextureDescription(
			graph::TextureDescription {
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureType::e2d },
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureFormat::eB8G8R8A8Unorm },
				{ graph::DescriptionValueMatchingMode::eCovariant, 1uL },
				{}
			}
		)
	).into<graph::Description>();

	/**/

	map_["v2hfloatTextureBuffer"] = make_smr<graph::TextureDescription>(
		new graph::TextureDescription(
			graph::TextureDescription {
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureType::e2d },
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureFormat::eR16G16Sfloat },
				{ graph::DescriptionValueMatchingMode::eInvariant, 1uL },
				{}
			}
		)
	).into<graph::Description>();

	map_["v4hfloatTextureBuffer"] = make_smr<graph::TextureDescription>(
		new graph::TextureDescription(
			graph::TextureDescription {
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureType::e2d },
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureFormat::eR16G16B16A16Sfloat },
				{ graph::DescriptionValueMatchingMode::eInvariant, 1uL },
				{}
			}
		)
	).into<graph::Description>();

	map_["v4floatTextureBuffer"] = make_smr<graph::TextureDescription>(
		new graph::TextureDescription(
			graph::TextureDescription {
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureType::e2d },
				{ graph::DescriptionValueMatchingMode::eInvariant, engine::graphics::TextureFormat::eR32G32B32A32Sfloat },
				{ graph::DescriptionValueMatchingMode::eInvariant, 1uL },
				{}
			}
		)
	).into<graph::Description>();
}

static void setup_symbols(
	cref<std::map<string, smr<graph::Description>>> desc_,
	ref<std::map<string, smr<graph::Symbol>>> map_
) {

	map_["sceneCamera"] = make_smr<graph::Symbol>(
		graph::Symbol {
			.flags = graph::SymbolFlagBits::eUndefined,
			.scope = graph::SymbolScope {
				.type = graph::SymbolScopeType::eGlobal,
				.layer = ""
			},
			.name = "scene::camera",
			.description = desc_.at("camera")
		}
	);

	/**/

	map_["brdf::albedo"] = make_smr<graph::Symbol>(
		graph::SymbolFlagBits::eUndefined,
		graph::SymbolScope { graph::SymbolScopeType::eGlobal, "" },
		"brdf::albedo",
		desc_.at("linearColorBuffer")
	);
	map_["brdf::arm"] = make_smr<graph::Symbol>(
		graph::SymbolFlagBits::eUndefined,
		graph::SymbolScope { graph::SymbolScopeType::eGlobal, "" },
		"brdf::arm",
		desc_.at("linearColorBuffer")
	);

	// eR16G16Sfloat
	map_["brdf::lut"] = make_smr<graph::Symbol>(
		graph::SymbolFlagBits::eUndefined,
		graph::SymbolScope { graph::SymbolScopeType::eGlobal, "" },
		"brdf::lut",
		desc_.at("v2hfloatTextureBuffer")
	);
	map_["brdf::prefilter"] = make_smr<graph::Symbol>(
		graph::SymbolFlagBits::eUndefined,
		graph::SymbolScope { graph::SymbolScopeType::eGlobal, "" },
		"brdf::prefilter",
		desc_.at("v4hfloatTextureBuffer")
	);
	map_["brdf::irradiance"] = make_smr<graph::Symbol>(
		graph::SymbolFlagBits::eUndefined,
		graph::SymbolScope { graph::SymbolScopeType::eGlobal, "" },
		"brdf::irradiance",
		desc_.at("v4floatTextureBuffer")
	);
}

static void setup_graph_expectation(cref<uptr<graph::legacy::CompileGraph>> graph_, mref<smr<const graph::Symbol>> ocs_) {
	graph_->addExpectedProvision(graph::Provision { std::move(ocs_) });
}

inline std::vector<char> read_shader_file(const char* file_) {
	std::vector<char> spirv {};

	std::ifstream in {};
	in.open(file_, std::ios::ate | std::ios::in | std::ios::binary);

	assert(in.is_open());

	const size_t size = in.tellg();
	spirv.resize(size, 0);

	in.seekg(0, std::ios::beg);
	in.read(spirv.data(), size);

	in.close();
	return spirv;
}

static auto make_accel_vertex_l0_stage() -> uptr<engine::accel::Stage> {

	auto flag = engine::accel::StageFlagBits::eVertex;

	/**/

	auto stage = make_uptr<engine::accel::Stage>(
		std::move(flag)
	);

	/**/

	auto inter = make_smr<engine::accel::lang::Intermediate>();

	auto code = read_shader_file(R"(R:\Development\C++\Vulkan API\Game\resources\shader\depthpass_static.vs)");
	auto snippet = string { code.begin(), code.end() };

	inter->lang.text.emplace_back(std::move(snippet));

	stage->setIntermediate(std::move(inter));

	/**/

	return stage;
}

static auto make_accel_vertex_l1_stage() -> uptr<engine::accel::Stage> {

	auto flag = engine::accel::StageFlagBits::eVertex;

	/**/

	auto stage = make_uptr<engine::accel::Stage>(
		std::move(flag)
	);

	/**/

	auto inter = make_smr<engine::accel::lang::Intermediate>();

	auto code = read_shader_file(R"(R:\Development\C++\Vulkan API\Game\resources\shader\mainpass_static.vs)");
	auto snippet = string { code.begin(), code.end() };

	inter->lang.text.emplace_back(std::move(snippet));

	stage->setIntermediate(std::move(inter));

	/**/

	return stage;
}

static auto make_accel_vertex_l2_stage() -> uptr<engine::accel::Stage> {

	auto flag = engine::accel::StageFlagBits::eVertex;

	/**/

	auto stage = make_uptr<engine::accel::Stage>(
		std::move(flag)
	);

	/**/

	auto inter = make_smr<engine::accel::lang::Intermediate>();

	auto code = read_shader_file(R"(R:\Development\C++\Vulkan API\Game\resources\shader\finalpass.vs)");
	auto snippet = string { code.begin(), code.end() };

	inter->lang.text.emplace_back(std::move(snippet));

	stage->setIntermediate(std::move(inter));

	/**/

	return stage;
}

static auto make_accel_fragment_l0_stage() -> uptr<engine::accel::Stage> {

	auto stageModule = make_smr<engine::accel::StageModule>();
	auto flag = engine::accel::StageFlagBits::eFragment;

	/**/

	auto stage = make_uptr<engine::accel::Stage>(
		std::move(flag)
	);

	/**/

	auto inter = make_smr<engine::accel::lang::Intermediate>();

	auto code = read_shader_file(R"(R:\Development\C++\Vulkan API\Game\resources\shader\depthpass_static.frag)");
	auto snippet = string { code.begin(), code.end() };

	inter->lang.text.emplace_back(std::move(snippet));

	stage->setIntermediate(std::move(inter));

	/**/

	return stage;
}

static auto make_accel_fragment_l1_stage() -> uptr<engine::accel::Stage> {

	auto stageModule = make_smr<engine::accel::StageModule>();
	auto flag = engine::accel::StageFlagBits::eFragment;

	/**/

	auto stage = make_uptr<engine::accel::Stage>(
		std::move(flag)
	);

	/**/

	auto inter = make_smr<engine::accel::lang::Intermediate>();

	auto code = read_shader_file(R"(R:\Development\C++\Vulkan API\Game\resources\shader\mainpass_static.frag)");
	auto snippet = string { code.begin(), code.end() };

	inter->lang.text.emplace_back(std::move(snippet));

	stage->setIntermediate(std::move(inter));

	/**/

	return stage;
}

static auto make_accel_fragment_l2_stage() -> uptr<engine::accel::Stage> {

	auto stageModule = make_smr<engine::accel::StageModule>();
	auto flag = engine::accel::StageFlagBits::eFragment;

	/**/

	auto stage = make_uptr<engine::accel::Stage>(
		std::move(flag)
	);

	/**/

	auto inter = make_smr<engine::accel::lang::Intermediate>();

	auto code = read_shader_file(R"(R:\Development\C++\Vulkan API\Game\resources\shader\finalpass.frag)");
	auto snippet = string { code.begin(), code.end() };

	inter->lang.text.emplace_back(std::move(snippet));

	stage->setIntermediate(std::move(inter));

	/**/

	return stage;
}

static auto make_accel_l0_effect() -> uptr<engine::accel::AccelerationEffect> {

	Vector<smr<engine::accel::Stage>> stages {};

	/**/

	stages.push_back(make_smr(make_accel_vertex_l0_stage()));
	stages.push_back(make_smr(make_accel_fragment_l0_stage()));

	/**/

	Guid guid;
	GuidGenerate(guid);
	string name = encodeGuid4228(guid);

	auto effect = make_uptr<engine::accel::AccelerationEffect>(
		std::move(guid),
		std::move(name),
		std::move(stages)
	);

	return effect;
}

static auto make_accel_l1_effect() -> uptr<engine::accel::AccelerationEffect> {

	Vector<smr<engine::accel::Stage>> stages {};

	/**/

	stages.push_back(make_smr(make_accel_vertex_l1_stage()));
	stages.push_back(make_smr(make_accel_fragment_l1_stage()));

	/**/

	Guid guid;
	GuidGenerate(guid);
	string name = encodeGuid4228(guid);

	auto effect = make_uptr<engine::accel::AccelerationEffect>(
		std::move(guid),
		std::move(name),
		std::move(stages)
	);

	return effect;
}

static auto make_accel_l2_effect() -> uptr<engine::accel::AccelerationEffect> {

	Vector<smr<engine::accel::Stage>> stages {};

	/**/

	stages.push_back(make_smr(make_accel_vertex_l2_stage()));
	stages.push_back(make_smr(make_accel_fragment_l2_stage()));

	/**/

	Guid guid;
	GuidGenerate(guid);
	string name = encodeGuid4228(guid);

	auto effect = make_uptr<engine::accel::AccelerationEffect>(
		std::move(guid),
		std::move(name),
		std::move(stages)
	);

	return effect;
}

static auto make_material_prototype() -> uptr<material::MaterialPrototype> {

	Set<smr<engine::accel::AccelerationEffect>> effects {};
	effects.insert(make_smr(make_accel_l0_effect()));
	effects.insert(make_smr(make_accel_l1_effect()));
	effects.insert(make_smr(make_accel_l2_effect()));

	/**/

	Guid guid;
	GuidGenerate(guid);
	string name = encodeGuid4228(guid);

	auto proto = make_uptr<material::MaterialPrototype>(
		std::move(guid),
		std::move(name),
		InlineAutoArray<material::MaterialEffect> {},
		Vector<material::MaterialPrototypeParameter> {}
	);

	return proto;
}

static auto make_material() -> smr<MaterialResource> {

	auto proto = make_smr(make_material_prototype());

	/**/

	Guid guid;
	GuidGenerate(guid);

	return make_smr<engine::resource::UniqueResource<material::Material>>(
		std::move(guid),
		std::move(proto),
		Vector<material::MaterialParameter> {}
	).into<MaterialResource>();
}

auto make_test_graph() -> uptr<graph::legacy::CompileGraph> {

	uptr<graph::legacy::CompileGraph> graph = make_uptr<graph::legacy::CompileGraph>();
	const nmpt<graph::legacy::Node> begin = graph->begin().get();
	const nmpt<graph::legacy::Node> end = graph->end().get();

	nmpt<graph::legacy::Node> cursor { begin };

	/**/

	// SceneViewDescription ~ Camera { position, rotation, fov, aspect, ... }
	// MeshDescription ~ { primitive types, topology, static / skeletal, procedural ?!?, ... }
	// TextureDescription ~ { type, format, layer, mip stack, ... }
	// ModelDescription ~ { position, rotation, scale, materials ?!?, ... }

	/**/

	// TODO: renderer or outer context should provide a list of target symbols to expose externally
	// TODO: in addition we could define a list of symbols carried/looped back by the instantiated render-pass
	// Renderer :: exposedSymbols() -> List < Symbol >
	// Renderer :: isolatedSymbols() -> List < Symbol >
	// e.g. List < Color Symbol, ... > + List < Depth Symbol, ... >

	Vector<smr<graph::Symbol>> exposedSymbols {};
	Vector<smr<graph::Symbol>> isolatedSymbols {};

	std::map<string, smr<graph::Description>> descriptions {};
	setup_descriptions(descriptions);

	std::map<string, smr<graph::Symbol>> symbols {};
	setup_symbols(descriptions, symbols);

	/**/

	setup_graph_expectation(graph, makeSceneColorSymbol());

	/**/

	{
		auto provider = make_smr<graph::legacy::ProviderNode>();
		auto comp = provider->getProviderComponent();

		comp->setProvided(
			{
				graph::Provision { symbols.at("sceneCamera") }
			}
		);

		cursor = provider.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), begin, end, std::move(provider));
	} {
		auto barrier = make_smr<graph::legacy::BarrierNode>();
		auto comp = barrier->getBarrierComponent();
		comp->setBarrierName("Depth Barrier");

		auto it = barrier.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(barrier));

		/**/

		auto node = make_smr<graph::legacy::CompileSubPassNode>();

		// As we expect to have multiple materials, we need to progressively use the depth buffer to refine
		//accelComp->addTransform(makeSceneDepthSymbol());

		// TODO: subpassComp->addExpectedRequirement(graph::Requirement { symbols.at("sceneCamera") });
		// TODO: subpassComp->addExpectedProvision(graph::Provision { symbols.at("sceneDepth") });

		cursor = node.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), it, end, std::move(node));
	} {
		auto barrier = make_smr<graph::legacy::BarrierNode>();
		auto comp = barrier->getBarrierComponent();
		comp->setBarrierName("BRDF Helper Barrier");

		graph::legacy::Node* it = barrier.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(barrier));

		/**/

		{
			auto node = make_smr<graph::legacy::CompileSubPassNode>();

			/*
			accelComp->addOutput(symbols.at("brdf::lut"));

			recordComp->setInitializer(
			    [
			        pipeline = makeBrdfLutPipeline()
			    ](mref<nmpt<cmd::RenderCommandBufferBase>> cmd_) {
			        cmd_->begin();
			        cmd_->bindGraphicsPipeline(smr { pipeline });
			        //cmd_->bindStaticMesh(...);
			        cmd_->drawStaticMesh(1uL, 0uL, 2uL, 0uL);
			        cmd_->end();
			    }
			);
			*/

			auto prevIt = it;
			it = node.get();

			graph = graph::legacy::Builder::insertNode(std::move(graph), prevIt, end, std::move(node));
		}

		/**/

		{
			auto node = make_smr<graph::legacy::CompileSubPassNode>();

			/*
			accelComp->addOutput(symbols.at("brdf::prefilter"));
			recordComp->setInitializer(
			    [pipeline = makeBrdfPrefilterPipeline()](mref<nmpt<cmd::RenderCommandBufferBase>> cmd_) {
			        cmd_->begin();
			        cmd_->bindGraphicsPipeline(smr { pipeline });
			        // TBD: Bind 6 cubic camera matrices
			        cmd_->bindStorage(nullptr, nullptr);
			        // TBD: Bind roughness and samples
			        cmd_->bindStorage(nullptr, nullptr);
			        // TBD: Bind skybox cube texture
			        cmd_->bindTexture(nullptr, static_cast<ptr<const TextureView>>(nullptr));
			        cmd_->drawStaticMesh(1uL, 0uL, 36uL, 0uL);
			        cmd_->end();
			    }
			);
			 */

			auto prevIt = it;
			it = node.get();

			graph = graph::legacy::Builder::insertNode(std::move(graph), prevIt, end, std::move(node));
		}

		/**/

		{
			auto node = make_smr<graph::legacy::CompileSubPassNode>();

			/*
			accelComp->addInput(symbols.at("brdf::prefilter"));
			accelComp->addOutput(symbols.at("brdf::irradiance"));
			recordComp->setInitializer(
			    [pipeline = makeBrdfIrradiancePipeline()](mref<nmpt<cmd::RenderCommandBufferBase>> cmd_) {
			        cmd_->begin();
			        cmd_->bindGraphicsPipeline(smr { pipeline });
			        // TBD: Bind 6 cubic camera matrices
			        cmd_->bindStorage(nullptr, nullptr);
			        // TBD: Bind prefiltered
			        cmd_->bindTexture(nullptr, static_cast<ptr<const TextureView>>(nullptr));
			        // TBD: Bind delta phi and delta theta
			        cmd_->bindStorage(nullptr, nullptr);
			        cmd_->drawStaticMesh(1uL, 0uL, 5uL, 0uL);
			        cmd_->end();
			    }
			);
			 */

			auto prevIt = it;
			it = node.get();

			graph = graph::legacy::Builder::insertNode(std::move(graph), prevIt, end, std::move(node));
		}
	} {
		auto barrier = make_smr<graph::legacy::BarrierNode>();
		auto comp = barrier->getBarrierComponent();
		comp->setBarrierName("Material Barrier");

		auto it = barrier.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(barrier));

		/**/

		auto node = make_smr<graph::legacy::CompileSubPassNode>();

		/*
		// We want to use the pre-populated depth buffer for solid geometry
		accelComp->addInput(makeSceneDepthSymbol());

		// @see sceneDepth | We expect to have multiple materials
		accelComp->addTransform(symbols.at("brdf::albedo"));
		accelComp->addTransform(symbols.at("brdf::arm"));
		accelComp->addTransform(makeDeferredNormalSymbol());
		accelComp->addTransform(makeDeferredPositionSymbol());
		 */

		// TODO: subpassComp->addExpectedRequirement(graph::Requirement { symbols.at("sceneCamera") });
		// TODO: subpassComp->addExpectedRequirement(graph::Requirement { symbols.at("sceneDepth") });
		// TODO: subpassComp->addExpectedProvision(graph::Provision { symbols.at("sceneColor") });

		/**/

		cursor = node.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), it, end, std::move(node));
	} {
		auto barrier = make_smr<graph::legacy::BarrierNode>();
		auto comp = barrier->getBarrierComponent();
		comp->setBarrierName("Lighting Barrier");

		auto it = barrier.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(barrier));

		/**/

		auto node = make_smr<graph::legacy::CompileSubPassNode>();

		/*
		//
		accelComp->addInput(makeSceneDepthSymbol());
		//
		accelComp->addInput(symbols.at("brdf::albedo"));
		accelComp->addInput(symbols.at("brdf::arm"));
		accelComp->addInput(makeDeferredNormalSymbol());
		accelComp->addInput(makeDeferredPositionSymbol());
		//
		accelComp->addInput(symbols.at("brdf::lut"));
		accelComp->addInput(symbols.at("brdf::prefilter"));
		accelComp->addInput(symbols.at("brdf::irradiance"));
		//
		accelComp->addTransform(makeSceneColorSymbol());
		 */

		cursor = node.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), it, end, std::move(node));
	} {
		auto barrier = make_smr<graph::legacy::BarrierNode>();
		auto comp = barrier->getBarrierComponent();
		comp->setBarrierName("Compositing Barrier");

		auto it = barrier.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), cursor, end, std::move(barrier));

		/**/

		auto node = make_smr<graph::legacy::CompileSubPassNode>();

		/*
		accelComp->addTransform(makeSceneColorSymbol());
		*/

		// TODO: subpassComp->addExpectedRequirement(graph::Requirement { symbols.at("sceneColor") });
		// TODO: subpassComp->addExpectedProvision(graph::Provision { symbols.at("sceneColor") });

		cursor = node.get();
		graph = graph::legacy::Builder::insertNode(std::move(graph), it, end, std::move(node));
	}

	/**/

	{
		graph::legacy::DebugVisitor visitor {};
		graph->begin()->accept(visitor);
	}

	/**/
	static_desc_map = std::move(descriptions);
	static_symbol_map = std::move(symbols);
	/**/

	return graph;
}
