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

using namespace hg::engine::render::graph;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::graphics;
using namespace hg::engine;
using namespace hg;

namespace {
	/** Tables without a device, one dynamic instance and one geometry: the next take has a move. */
	struct DeviceLessTables {
		DeviceLessTables();

		Arc<RetireQueue> queue = make_smr<RetireQueue>();
		GpuSceneTables scene { queue, {}, {} };
		GeometryTables geometry { queue };

		void addInstance();

		void addGeometry(const u32 count_);

		/** Fills `source_` for `targetKey_` with a fresh batch and returns its serial; the frame stays unanswered. */
		u32 fillFrame(ref<SceneViewSource> source_, const engine::render::RenderTargetKey targetKey_, const bool scattered_);
	};

	/** The interfaces of the authored stages, as the renderer's pipeline source derives them. */
	class StageInterfaces final :
		public InterfaceSource {
	public:
		Result<Vector<accel::lang::ir::InterfaceDesc>, diag::Diagnostic> interfacesOf(
			EffectRef effect_,
			ref<const Specialisation>
		) override;

		Vector<String> materialBindingIds(EffectRef) override;
	};
}

namespace hg::test {
	TEST(SceneTableUpload, ShadersParse) {
		using namespace hg::engine::accel::lang::ir;

		for (const auto& [effect, pushWords] : {
			std::pair { makeSceneScatterEffect(), 2u }, std::pair { makeSceneBlockBoundsEffect(), 3u }
		}) {
			ASSERT_TRUE(effect != nullptr);
			ASSERT_EQ(effect->getStages().size(), 1uz);

			// lowering and the validating emit need no device
			auto lowered = lowerReferences(*effect->getStages()[0]->getIntermediate()->ir);
			ASSERT_TRUE(lowered.has_value());
			auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
			ASSERT_EQ(layout.push.size(), 1uz);
			EXPECT_EQ(layout.push[0].offset, 0u);
			EXPECT_EQ(layout.push[0].size, pushWords * sizeof(u32));
			const auto emitted = spirv::emit(*lowered, layout, Tier::eDev);
			for (const auto& diagnostic : emitted.diagnostics) {
				ADD_FAILURE() << diagnostic.message();
			}
			EXPECT_FALSE(emitted.words.empty());
		}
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

	TEST(SceneTableUpload, ParseStageTakesATypedSource) {
		// the parse failure logs
		Logger::setup();
		const auto none = [](const StringView) -> Opt<String> { return None; };
		const auto parse = [&](const accel::lang::AslSource source_) {
			return parseStage("typed", source_, none, accel::StageFlagBits::eCompute, accel::lang::ir::EntryKind::eCompute);
		};

		EXPECT_TRUE(parse("@compute (local_size = [1, 1, 1])\nfn main() {}"_asl) != nullptr);
		EXPECT_TRUE(parse("#include <unknown>\n@compute (local_size = [1, 1, 1])\nfn main() {}"_asl) == nullptr);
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

	TEST(SceneTableUpload, DeclaresTheFourPassesInOrder) {
		auto inputs = SceneTableInputs {};
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		declareSceneTableUpload(builder, makeSceneScatterEffect(), makeSceneBlockBoundsEffect(), &inputs);

		EXPECT_TRUE(decl.diagnostics.empty());
		ASSERT_EQ(decl.passes.size(), 4uz);
		EXPECT_EQ(decl.passes[0].name, "sceneTableCopy");
		EXPECT_EQ(decl.passes[0].kind, PassKind::eTransfer);
		EXPECT_EQ(decl.passes[1].name, "sceneTableUpload");
		EXPECT_EQ(decl.passes[1].kind, PassKind::eTransfer);
		EXPECT_EQ(decl.passes[2].name, "scene::scatter");
		EXPECT_EQ(decl.passes[2].kind, PassKind::eCompute);
		EXPECT_EQ(decl.passes[3].name, "scene::blockBounds");
		EXPECT_EQ(decl.passes[3].kind, PassKind::eCompute);
	}

	TEST(SceneTableUpload, BindingsResolve) {
		auto inputs = SceneTableInputs {};
		auto graph = ExpandedGraph {};
		auto builder = BlockBuilder { graph.declaration };
		declareSceneTableUpload(builder, makeSceneScatterEffect(), makeSceneBlockBoundsEffect(), &inputs);

		auto source = StageInterfaces {};
		for (const auto& diagnostic : bind(graph, source)) {
			ADD_FAILURE() << diagnostic.message();
		}

		ASSERT_EQ(graph.declaration.passes.size(), 4uz);
		const auto expectBinds = [&](const size_t pass_, const std::span<const std::pair<StringView, StringView>> expected_) {
			const auto& resolved = graph.declaration.passes[pass_].resolved;
			EXPECT_EQ(resolved.size(), expected_.size());
			for (const auto& [id, resource] : expected_) {
				const auto found = std::ranges::find(resolved, id, &ResolvedBind::id);
				ASSERT_NE(found, resolved.end());
				EXPECT_EQ(graph.declaration.resources[found->view.handle.index].name, resource);
			}
		};

		const auto scatter = std::array {
			std::pair { StringView { "entries" }, StringView { sceneScatterEntriesImport } },
			std::pair { StringView { "current" }, sceneTableImports[static_cast<u32>(SceneTable::eInstanceTransform)] },
			std::pair { StringView { "previous" }, sceneTableImports[static_cast<u32>(SceneTable::eInstancePrevious)] },
			std::pair { StringView { "stamps" }, sceneTableImports[static_cast<u32>(SceneTable::eInstanceStamps)] }
		};
		expectBinds(2uz, scatter);

		const auto bounds = std::array {
			std::pair { StringView { "transforms" }, sceneTableImports[static_cast<u32>(SceneTable::eInstanceTransform)] },
			std::pair { StringView { "refs" }, sceneTableImports[static_cast<u32>(SceneTable::eInstanceRefs)] },
			std::pair { StringView { "cullClasses" }, sceneTableImports[static_cast<u32>(SceneTable::eCullClasses)] },
			std::pair { StringView { "geometry" }, geometryTableImports[static_cast<u32>(DeviceTable::eEntries)] },
			std::pair { StringView { "geometryClasses" }, geometryTableImports[static_cast<u32>(DeviceTable::eCullClasses)] },
			std::pair { StringView { "blocks" }, sceneTableImports[static_cast<u32>(SceneTable::eInstanceBlocks)] }
		};
		expectBinds(3uz, bounds);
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
		held.scattered = true;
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
		held.scattered = true;
		EXPECT_TRUE(acceptSceneTables(tables.scene, tables.geometry, std::move(held)));
		EXPECT_EQ(tables.scene.lastDrawnSerial(), drawn);

		auto next = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_EQ(next.scene.moves.size(), 1uz);
		EXPECT_FALSE(next.scene.tables[static_cast<u32>(SceneTable::eInstanceRefs)].regions.empty());
		requeueSceneTables(tables.scene, tables.geometry, std::move(next));
		Logger::destroy();
	}

	TEST(SceneTableTake, RefusedBatchWithoutMovesLosesNothing) {
		auto tables = DeviceLessTables {};
		auto first = takeSceneTables(tables.scene, tables.geometry);
		first.scattered = true;
		ASSERT_TRUE(acceptSceneTables(tables.scene, tables.geometry, std::move(first)));

		tables.addGeometry(1u);
		auto refused = takeSceneTables(tables.scene, tables.geometry);
		ASSERT_TRUE(refused.scene.moves.empty());
		ASSERT_FALSE(refused.geometry[0].regions.empty());
		EXPECT_FALSE(acceptSceneTables(tables.scene, tables.geometry, std::move(refused)));

		auto next = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_FALSE(next.geometry[0].regions.empty());
		requeueSceneTables(tables.scene, tables.geometry, std::move(next));
	}

	TEST(SceneViewSourceTables, DestructionGivesTheOpenBatchBack) {
		auto tables = DeviceLessTables {};
		{
			auto source = SceneViewSource {};
			tables.fillFrame(source, engine::render::generate_render_target_key(), false);
		}

		auto next = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_EQ(next.scene.moves.size(), 1uz);
		requeueSceneTables(tables.scene, tables.geometry, std::move(next));
	}

	TEST(SceneViewSourceTables, HeldTargetHoldsTheNextBatchBack) {
		auto tables = DeviceLessTables {};
		auto source = SceneViewSource {};
		const auto key = engine::render::generate_render_target_key();
		tables.fillFrame(source, key, false);
		source.acceptTables(key);
		tables.fillFrame(source, key, true);
		source.acceptTables(key);

		auto next = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_EQ(next.scene.moves.size(), 1uz);
		EXPECT_FALSE(next.geometry[0].regions.empty());
		requeueSceneTables(tables.scene, tables.geometry, std::move(next));

		// the accepted withheld batch drew nothing, so the target has not drawn the scene yet
		const auto serial = tables.fillFrame(source, key, true);
		ASSERT_NE(serial, 0u);
		EXPECT_EQ(source.lastDrawnSerial(key), serial);
	}

	TEST(SceneViewSourceTables, RefusalHoldsOnlyTheRefusedScene) {
		auto tables = DeviceLessTables {};
		auto other = DeviceLessTables {};
		auto source = SceneViewSource {};
		const auto key = engine::render::generate_render_target_key();
		tables.fillFrame(source, key, false);
		source.acceptTables(key);
		other.fillFrame(source, key, true);
		source.acceptTables(key);

		auto next = takeSceneTables(other.scene, other.geometry);
		EXPECT_TRUE(next.scene.moves.empty());
		requeueSceneTables(other.scene, other.geometry, std::move(next));
	}

	TEST(SceneViewSourceTables, NewSceneDoesNotInheritADestroyedOne) {
		auto tables = SomeVal<DeviceLessTables>();
		auto source = SceneViewSource {};
		const auto key = engine::render::generate_render_target_key();
		tables->fillFrame(source, key, true);
		source.acceptTables(key);
		const auto oldId = tables->scene.id();
		const auto* const address = &tables->scene;

		tables.emplace();
		ASSERT_EQ(&tables->scene, address);
		EXPECT_NE(tables->scene.id(), oldId);
		const auto serial = tables->fillFrame(source, key, true);
		EXPECT_EQ(source.lastDrawnSerial(key), serial);
		// `source` is destroyed first and requeues the open batch into the new tables
	}

	TEST(SceneViewSourceTables, RefusalOnTheDrawnSceneKeepsItsSerial) {
		auto tables = DeviceLessTables {};
		auto source = SceneViewSource {};
		const auto key = engine::render::generate_render_target_key();
		const auto drawn = tables.fillFrame(source, key, true);
		ASSERT_NE(drawn, 0u);
		source.acceptTables(key);
		tables.addInstance();
		tables.fillFrame(source, key, false);
		source.acceptTables(key);

		EXPECT_EQ(source.lastDrawnSerial(key), drawn);
	}

	TEST(SceneViewSourceTables, RefusalOnASecondSceneForgetsTheFirst) {
		auto tables = DeviceLessTables {};
		auto other = DeviceLessTables {};
		auto source = SceneViewSource {};
		const auto key = engine::render::generate_render_target_key();
		ASSERT_NE(tables.fillFrame(source, key, true), 0u);
		source.acceptTables(key);
		other.fillFrame(source, key, false);
		source.acceptTables(key);

		EXPECT_EQ(source.lastDrawnSerial(key), 0u);
	}

	TEST(SceneViewSourceTables, HeldTargetDoesNotBlockASecondTarget) {
		auto tables = DeviceLessTables {};
		auto source = SceneViewSource {};
		const auto keyA = engine::render::generate_render_target_key();
		const auto keyB = engine::render::generate_render_target_key();
		tables.fillFrame(source, keyA, false);
		source.acceptTables(keyA);
		const auto serial = tables.fillFrame(source, keyB, true);
		source.acceptTables(keyB);

		EXPECT_EQ(source.lastDrawnSerial(keyB), serial);
		auto next = takeSceneTables(tables.scene, tables.geometry);
		EXPECT_TRUE(next.scene.moves.empty());
		requeueSceneTables(tables.scene, tables.geometry, std::move(next));
	}

	TEST(SceneViewSourceTables, FirstFrameOfASceneStartsAtTheOpenSerial) {
		auto tables = DeviceLessTables {};
		auto other = DeviceLessTables {};
		auto source = SceneViewSource {};
		const auto key = engine::render::generate_render_target_key();

		const auto first = tables.fillFrame(source, key, true);
		EXPECT_EQ(source.lastDrawnSerial(key), first);
		source.acceptTables(key);
		tables.addInstance();
		const auto drawn = tables.fillFrame(source, key, true);
		source.acceptTables(key);
		EXPECT_EQ(source.lastDrawnSerial(key), drawn);

		const auto changed = other.fillFrame(source, key, true);
		ASSERT_NE(changed, drawn);
		EXPECT_EQ(source.lastDrawnSerial(key), changed);
	}
}

/**/

DeviceLessTables::DeviceLessTables() {
	addInstance();
	addGeometry(1u);
}

void DeviceLessTables::addInstance() {
	const auto id = scene.allocateDynamic();
	EXPECT_TRUE(id.has_value());
	scene.write(
		id.value_or(InstanceId {}),
		InstanceTransform {},
		InstanceRefs { .flags = static_cast<u32>(InstanceFlag::eVisible) },
		InstanceMotion::eContinuous
	);
}

void DeviceLessTables::addGeometry(const u32 count_) {
	const auto sections = std::array { IndexRange { 0u, 3u } };
	for (auto i = 0u; i < count_; ++i) {
		EXPECT_TRUE(geometry.add({ .sections = sections }, { .vertexCount = 3uLL, .indexCount = 3uLL }).has_value());
	}
}

u32 DeviceLessTables::fillFrame(
	ref<SceneViewSource> source_,
	const engine::render::RenderTargetKey targetKey_,
	const bool scattered_
) {
	auto frame = SceneViewFrame {};
	frame.tables = takeSceneTables(scene, geometry);
	frame.tables.scattered = scattered_;
	frame.sceneTables = std::addressof(scene);
	frame.geometryTables = std::addressof(geometry);
	const auto serial = frame.tables.scene.serial;

	auto imports = ImportMap {};
	auto settings = Settings {};
	source_.fill(targetKey_, std::move(frame), imports, settings);
	return serial;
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
