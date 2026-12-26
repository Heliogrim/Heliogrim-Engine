#include "pch.h"

/**/

#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

/**/

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;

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
}
