#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>

#include "EditFrames.hpp"

import Editor.Action;
import Engine.Common;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Input.Schedule;
import Engine.Scheduler;
import Heliogrim;
import std;

using namespace hg::editor;
using namespace hg;

namespace EditorAction {
	TEST(Edit, CallerWakesAfterTheEdit) {
		auto engine = HeliogrimApi::test_engine::SpawnEngine {};
		auto frames = test::EditFrames {};

		frames.run(
			[] {
				auto edited = 0;
				EXPECT_TRUE(applyEdit([&edited] { edited = 7; }).has_value());
				EXPECT_EQ(edited, 7);
			}
		);
	}

	TEST(Edit, ExceptionReachesOnlyItsCaller) {
		auto engine = HeliogrimApi::test_engine::SpawnEngine {};
		auto frames = test::EditFrames {};

		frames.run(
			[] {
				const auto failed = applyEdit([] { throw std::runtime_error { "edit a" }; });
				ASSERT_FALSE(failed.has_value());
				EXPECT_STREQ(failed.error().what(), "edit a");

				EXPECT_TRUE(applyEdit([] {}).has_value());
			}
		);
	}

	TEST(Edit, EditsRunOneByOneInOrder) {
		auto engine = HeliogrimApi::test_engine::SpawnEngine {};
		auto frames = test::EditFrames {};

		auto order = Vector<int> {};
		auto inside = std::atomic_int { 0 };
		const auto edit = [&](const int id_) {
			EXPECT_EQ(++inside, 1);
			::hg::yield();
			order.push_back(id_);
			--inside;
		};

		// Queued before the first frame, so both land in one batch.
		EXPECT_TRUE(frames.manager().submitEdit([&] { edit(1); }));
		EXPECT_TRUE(frames.manager().submitEdit([&] { edit(2); }));
		frames.run([] { EXPECT_TRUE(applyEdit([] {}).has_value()); });

		EXPECT_EQ(order, (Vector<int> { 1, 2 }));
	}

	TEST(Edit, StopRunsWaitingEditsAndRefusesLaterOnes) {
		auto engine = HeliogrimApi::test_engine::SpawnEngine {};
		auto manager = ActionManager { engine };
		auto runs = 0;
		auto late = std::function<void()> { [&runs] { ++runs; } };

		EXPECT_TRUE(manager.submitEdit([&runs] { ++runs; }));
		EXPECT_EQ(runs, 0);

		manager.stop();
		EXPECT_EQ(runs, 1);

		EXPECT_FALSE(manager.submitEdit(std::move(late)));
		EXPECT_EQ(runs, 1);
		EXPECT_TRUE(late);
	}

	TEST(Edit, DestroyWithoutStopRunsWaitingEdits) {
		auto engine = HeliogrimApi::test_engine::SpawnEngine {};
		auto manager = ActionManager { engine };
		auto runs = 0;
		manager.setup();

		EXPECT_TRUE(manager.submitEdit([&runs] { ++runs; }));
		manager.destroy();

		EXPECT_EQ(runs, 1);
	}

	TEST(Edit, RefusedWithoutAManager) {
		auto engine = HeliogrimApi::test_engine::SpawnEngine {};
		auto ran = false;

		EXPECT_FALSE(applyEdit([&ran] { ran = true; }).has_value());
		EXPECT_FALSE(ran);
	}

	TEST(Edit, StageRunsBetweenTeardownAndInput) {
		using Identifier = engine::scheduler::PipelineStage::identifier_type;
		using engine::core::schedule::CorePipeline;
		using engine::input::schedule::InputPipeline;

		const auto teardown = engine::core::schedule::TeardownStage { Identifier::from(CorePipeline::Teardown), nullptr };
		const auto input = engine::input::schedule::InputTickStage { InputPipeline::InputTick, nullptr };
		const auto edit = EditStage { Identifier::from(EditPipeline::Edit), nullptr };

		// All three write the actor registry, so the graph refuses them without an order.
		const auto decls = Vector<engine::scheduler::graph::StageDecl> {
			{ .name = CorePipeline::TickBegin }, input.decl(), edit.decl(), teardown.decl()
		};
		const auto graph = engine::scheduler::graph::build(decls);
		ASSERT_TRUE(graph.has_value());

		const auto indexOf = [&](const string_view name_) {
			return std::ranges::find(graph->nodes, name_, [](const auto& node_) { return string_view { node_.name }; }) - graph->nodes.begin();
		};
		const auto next = [&](const string_view from_, const string_view to_) {
			return std::ranges::contains(graph->nodes[indexOf(from_)].successors, indexOf(to_));
		};
		EXPECT_TRUE(next(CorePipeline::Teardown, EditPipeline::Edit));
		EXPECT_TRUE(next(EditPipeline::Edit, InputPipeline::InputTick));
	}
}
