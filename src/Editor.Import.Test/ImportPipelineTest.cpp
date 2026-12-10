#include "pch.h"

/**/

import Editor.Import;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportPipeline_ {
	TEST(ImportPipeline, RunsInOrderNumber) {
		auto ran = Vector<u32> {};
		auto pipeline = ImportPipeline {};
		for (const auto order : { 300u, 100u, 200u }) {
			pipeline.add(ImportStep {
				"step", order, [&ran, order](ref<NeutralScene>, ref<const ImportSettings>, ref<StepContext>) { ran.push_back(order); }
			});
		}
		auto scene = NeutralScene {};
		auto sink = engine::diag::CollectingSink {};
		EXPECT_TRUE(pipeline.run(scene, ImportSettings {}, "", None, sink).has_value());
		EXPECT_EQ(ran, (Vector<u32> { 100, 200, 300 }));
	}

	TEST(ImportPipeline, FatalStopsRun) {
		auto ran = u32 { 0 };
		auto pipeline = ImportPipeline {};
		pipeline.add(ImportStep { "a", 1u, [](ref<NeutralScene>, ref<const ImportSettings>, ref<StepContext> c_) { c_.fatal = engine::diag::Diagnostic::error(codes::imp("source-unreadable"), "boom"); } });
		pipeline.add(ImportStep { "b", 2u, [&ran](ref<NeutralScene>, ref<const ImportSettings>, ref<StepContext>) { ++ran; } });
		auto scene = NeutralScene {};
		auto sink = engine::diag::CollectingSink {};
		const auto result = pipeline.run(scene, ImportSettings {}, "", None, sink);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().message(), "boom");
		EXPECT_EQ(ran, 0u);
	}
}
