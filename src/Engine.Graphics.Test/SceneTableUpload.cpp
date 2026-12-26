#include "pch.h"

/**/

#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

/**/

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import Engine.Logging;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;

namespace {
	/** Tables without a device, one dynamic instance and one geometry: the next take has a move. */
	struct DeviceLessTables {
		Arc<RetireQueue> queue = make_smr<RetireQueue>();
		GpuSceneTables scene { queue, {}, {} };
		GeometryTables geometry { queue };

		DeviceLessTables();

		void addGeometry(const u32 count_);
	};

	/** The interfaces of the authored stages, as the renderer's pipeline source derives them. */
	class StageInterfaces final :
		public InterfaceSource {
	public:
		Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> interfacesOf(EffectRef effect_, ref<const Specialisation>) override;

		Vector<String> materialBindingIds(EffectRef) override;
	};
}

/**/

DeviceLessTables::DeviceLessTables() {
	const auto id = scene.allocateDynamic();
	EXPECT_TRUE(id.has_value());
	scene.write(
		id.value_or(InstanceId {}),
		InstanceTransform {},
		InstanceRefs { .flags = static_cast<u32>(InstanceFlag::eVisible) },
		InstanceMotion::eContinuous
	);
	addGeometry(1u);
}

void DeviceLessTables::addGeometry(const u32 count_) {
	const auto sections = std::array { IndexRange { 0u, 3u } };
	for (auto i = 0u; i < count_; ++i) {
		EXPECT_TRUE(geometry.add({ .sections = sections }, { .vertexCount = 3uLL, .indexCount = 3uLL }).has_value());
	}
}

Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> StageInterfaces::interfacesOf(
	EffectRef effect_,
	ref<const Specialisation>
) {
	auto interfaces = Vector<accel::lang::ir::InterfaceDesc> {};
	for (const auto& stage : effect_->getStages()) {
		interfaces.push_back(accel::lang::ir::describeInterface(*stage->getIntermediate()->ir));
	}
	return Expected<Vector<accel::lang::ir::InterfaceDesc>> { std::move(interfaces) };
}

Vector<String> StageInterfaces::materialBindingIds(EffectRef) {
	return {};
}

namespace hg::test {
	TEST(SceneTableUpload, ScatterShaderParses) {
		using namespace hg::engine::accel::lang::ir;

		const auto effect = makeSceneScatterEffect();
		ASSERT_TRUE(effect != nullptr);
		ASSERT_EQ(effect->getStages().size(), 1uz);

		// lowering and the validating emit need no device
		auto lowered = lowerReferences(*effect->getStages()[0]->getIntermediate()->ir);
		ASSERT_TRUE(lowered.has_value());
		auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
		ASSERT_EQ(layout.push.size(), 1uz);
		EXPECT_EQ(layout.push[0].offset, 0u);
		EXPECT_EQ(layout.push[0].size, 2 * sizeof(u32));
		const auto emitted = spirv::emit(*lowered, layout, Tier::eDev);
		for (const auto& diagnostic : emitted.diagnostics) {
			ADD_FAILURE() << diagnostic.message();
		}
		EXPECT_FALSE(emitted.words.empty());
	}

	TEST(SceneTableUpload, ParseStageFailuresReturnNull) {
		// the parse failure logs
		Logger::setup();
		const auto missing = [](const StringView) -> Opt<String> { return None; };
		const auto broken = [](const StringView) -> Opt<String> { return SomeVal<String>("fn main( {"); };
		const auto parse = [](const ShaderReaderRef reader_) {
			return parseStage(reader_, "broken", accel::StageFlagBits::eCompute, accel::lang::ir::EntryKind::eCompute);
		};

		EXPECT_TRUE(parse(missing) == nullptr);
		EXPECT_TRUE(parse(broken) == nullptr);
		Logger::destroy();
	}

	TEST(SceneTableUpload, ImportsOnlyBuffersAndTheGrowthSource) {
		auto inputs = SceneTableInputs {};
		// the vulkan header is not visible here, the handle type is taken from the table
		using Handle = std::remove_cvref_t<decltype(inputs.scene.tables[0].buffer)>;
		const auto handle = [](const std::uintptr_t value_) { return reinterpret_cast<Handle>(value_); };
		inputs.scene.tables.resize(3uz);
		auto& grown = inputs.scene.tables[1];
		grown.buffer = handle(1u);
		grown.size = 64uLL;
		grown.generation = 2uLL;
		grown.source = handle(2u);
		grown.copySize = 32uLL;
		auto& unchanged = inputs.scene.tables[2];
		unchanged.buffer = handle(3u);
		unchanged.size = 16uLL;
		unchanged.generation = 1uLL;

		auto imports = ImportMap {};
		importSceneTables(inputs, imports);

		EXPECT_EQ(imports.size(), 4uz);
		const auto expect = [&](const StringView name_, const Handle buffer_, const u64 size_, const u64 generation_) {
			const auto found = imports.find(String { name_ });
			ASSERT_NE(found, imports.end()) << name_;
			EXPECT_EQ(static_cast<Handle>(found->second.resource.buffer), buffer_) << name_;
			EXPECT_EQ(found->second.resource.size, size_) << name_;
			EXPECT_EQ(found->second.identity, generation_) << name_;
		};
		expect(sceneTableImports[1], handle(1u), 64uLL, 2uLL);
		expect(String { sceneTableImports[1] }.append(tableSourceSuffix), handle(2u), 32uLL, 2uLL);
		expect(sceneTableImports[2], handle(3u), 16uLL, 1uLL);
		expect(String { sceneTableImports[2] }.append(tableSourceSuffix), handle(3u), 16uLL, 1uLL);
	}

	TEST(SceneTableUpload, DeclaresTheThreePassesInOrder) {
		auto inputs = SceneTableInputs {};
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		declareSceneTableUpload(builder, makeSceneScatterEffect(), &inputs);

		EXPECT_TRUE(decl.diagnostics.empty());
		ASSERT_EQ(decl.passes.size(), 3uz);
		EXPECT_EQ(decl.passes[0].name, "sceneTableCopy");
		EXPECT_EQ(decl.passes[0].kind, PassKind::eTransfer);
		EXPECT_EQ(decl.passes[1].name, "sceneTableUpload");
		EXPECT_EQ(decl.passes[1].kind, PassKind::eTransfer);
		EXPECT_EQ(decl.passes[2].name, "scene::scatter");
		EXPECT_EQ(decl.passes[2].kind, PassKind::eCompute);
	}

	TEST(SceneTableUpload, ScatterBindingsResolve) {
		auto inputs = SceneTableInputs {};
		auto graph = ExpandedGraph {};
		auto builder = BlockBuilder { graph.declaration };
		declareSceneTableUpload(builder, makeSceneScatterEffect(), &inputs);

		auto source = StageInterfaces {};
		for (const auto& diagnostic : bind(graph, source)) {
			ADD_FAILURE() << diagnostic.message();
		}

		ASSERT_EQ(graph.declaration.passes.size(), 3uz);
		const auto& resolved = graph.declaration.passes[2].resolved;
		const auto expected = std::array {
			std::pair { StringView { "entries" }, StringView { sceneScatterEntriesImport } },
			std::pair { StringView { "current" }, sceneTableImports[static_cast<u32>(SceneTable::eInstanceTransform)] },
			std::pair { StringView { "previous" }, sceneTableImports[static_cast<u32>(SceneTable::eInstancePrevious)] },
			std::pair { StringView { "stamps" }, sceneTableImports[static_cast<u32>(SceneTable::eInstanceStamps)] }
		};
		EXPECT_EQ(resolved.size(), expected.size());
		for (const auto& [id, resource] : expected) {
			const auto found = std::ranges::find(resolved, id, &ResolvedBind::id);
			ASSERT_NE(found, resolved.end());
			EXPECT_EQ(graph.declaration.resources[found->view.handle.index].name, resource);
		}
	}

	TEST(SceneTableTake, GeometryThrowGivesTheSceneBack) {
		auto tables = DeviceLessTables {};
		const auto allocate = [](const u64, ref<const TableShape>) -> Opt<Buffer> { throw std::runtime_error { "no memory" }; };

		EXPECT_THROW(std::ignore = takeSceneTables(tables.scene, tables.geometry, allocate), std::runtime_error);

		// both tables accept a new take, and the move is still to be sent
		auto batch = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_EQ(batch.scene.moves.size(), 1uz);
		EXPECT_FALSE(batch.geometry[0].regions.empty());
		requeueSceneTables(tables.scene, tables.geometry, std::move(batch));
	}

	TEST(SceneTableTake, SkippedScatterIsRequeued) {
		auto tables = DeviceLessTables {};
		auto first = takeSceneTables(tables.scene, tables.geometry);
		ASSERT_EQ(first.scene.moves.size(), 1uz);
		EXPECT_FALSE(first.scattered);

		EXPECT_FALSE(acceptSceneTables(tables.scene, tables.geometry, std::move(first)));
		EXPECT_EQ(tables.scene.lastDrawnSerial(), 0u);

		auto second = takeSceneTables(tables.scene, tables.geometry);
		ASSERT_EQ(second.scene.moves.size(), 1uz);
		const auto serial = second.scene.serial;
		second.scattered = true;

		EXPECT_TRUE(acceptSceneTables(tables.scene, tables.geometry, std::move(second)));
		EXPECT_EQ(tables.scene.lastDrawnSerial(), serial);
	}

	TEST(SceneTableTake, SkippedSceneHoldsTheGeometryBack) {
		// the failed growth logs
		Logger::setup();
		auto tables = DeviceLessTables {};
		auto first = takeSceneTables(tables.scene, tables.geometry);
		first.scattered = true;
		ASSERT_TRUE(acceptSceneTables(tables.scene, tables.geometry, std::move(first)));

		for (auto i = 0u; i < 20000u; ++i) {
			const auto id = tables.scene.allocateDynamic();
			ASSERT_TRUE(id.has_value());
			tables.scene.write(
				*id,
				InstanceTransform {},
				InstanceRefs { .flags = static_cast<u32>(InstanceFlag::eVisible) },
				InstanceMotion::eContinuous
			);
		}
		tables.addGeometry(1u);
		const auto fail = [](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; };
		const auto allocate = [](const u64 size_, ref<const TableShape> shape_) {
			return allocateTableBuffer({}, size_, shape_);
		};

		auto held = takeSceneTables(tables.scene, tables.geometry, fail, allocate);
		EXPECT_TRUE(held.scene.tables[0].skipped);
		for (const auto& table : held.geometry) {
			EXPECT_TRUE(table.skipped);
			EXPECT_TRUE(table.regions.empty());
		}
		EXPECT_TRUE(acceptSceneTables(tables.scene, tables.geometry, std::move(held)));

		auto next = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_FALSE(next.geometry[0].regions.empty());
		requeueSceneTables(tables.scene, tables.geometry, std::move(next));
		Logger::destroy();
	}

	TEST(SceneTableTake, SkippedGeometryHoldsTheSceneBack) {
		// the failed growth logs
		Logger::setup();
		auto tables = DeviceLessTables {};
		// an allocation without a buffer in place panics, so the first batch has to succeed
		auto first = takeSceneTables(tables.scene, tables.geometry);
		first.scattered = true;
		ASSERT_TRUE(acceptSceneTables(tables.scene, tables.geometry, std::move(first)));
		const auto drawn = tables.scene.lastDrawnSerial();

		const auto id = tables.scene.allocateDynamic();
		ASSERT_TRUE(id.has_value());
		tables.scene.write(
				*id,
				InstanceTransform {},
				InstanceRefs { .flags = static_cast<u32>(InstanceFlag::eVisible) },
				InstanceMotion::eContinuous
			);
		tables.addGeometry(10000u);
		const auto fail = [](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; };

		auto held = takeSceneTables(tables.scene, tables.geometry, fail);
		EXPECT_TRUE(held.scene.moves.empty());
		EXPECT_TRUE(held.scene.entries.regions.empty());
		EXPECT_EQ(held.scene.serial, drawn);
		for (const auto& table : held.scene.tables) {
			EXPECT_TRUE(table.skipped);
			EXPECT_TRUE(table.regions.empty());
		}
		for (const auto& table : held.geometry) {
			EXPECT_TRUE(table.skipped);
			EXPECT_TRUE(table.regions.empty());
		}
		EXPECT_TRUE(acceptSceneTables(tables.scene, tables.geometry, std::move(held)));
		EXPECT_EQ(tables.scene.lastDrawnSerial(), drawn);

		auto next = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_EQ(next.scene.moves.size(), 1uz);
		EXPECT_FALSE(next.scene.tables[static_cast<u32>(SceneTable::eInstanceRefs)].regions.empty());
		requeueSceneTables(tables.scene, tables.geometry, std::move(next));
		Logger::destroy();
	}
}
