#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>
#include <Heliogrim.Test/TestSupport.hpp>

#include "CellRows.hpp"
#include "FakeStreaming.hpp"

import Engine.ACS.Schedule;
import Engine.Cell;
import Engine.Cell.Schedule;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Scene;
import Engine.Scene.Schedule;
import Engine.Scheduler;

using namespace hg::engine::scheduler;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		/* SpawnEngine that hands the stage a set of universe contexts. */
		class ContextEngine final :
			public HeliogrimApi::test_engine::SpawnEngine {
		public:
			Vector<nmpt<core::UniverseContext>> contexts;

			[[nodiscard]] std::span<const nmpt<core::UniverseContext>> getUniverseContexts() const noexcept override {
				return contexts;
			}
		};

		/* Keeps what a stage enqueues, so the test runs it on this thread. */
		struct Capture {
			const task::RepetitiveTask* task = nullptr;

			void enqueue(mref<non_owning_rptr<const task::TaskDelegate>> task_) {
				task = static_cast<const task::RepetitiveTask*>(task_);
			}
		};

		[[nodiscard]] SharedPtr<core::Universe> makeUniverse(ref<const Arci<core::Level>> level_) {
			DenseSet<Arci<core::Level>> levels {};
			levels.insert(core::make_root_like_level());
			auto universe = make_sptr<core::Universe>(make_uptr<test::StubScene>(), std::move(levels));
			universe->addLevel(clone(level_));
			universe->applyLevelChanges();
			return universe;
		}
	}

	class CellActivation : public testing::Test {
	protected:
		[[nodiscard]] static uptr<PipelineStage> anchor(const string_view name_) {
			return make_uptr<EmptyPipelineStage>(
				PipelineStage::identifier_type::from(string { name_ }),
				nullptr,
				graph::StageDecl { .name = name_ }
			);
		}
	};

	TEST_F(CellActivation, StageRunsBetweenTickAndBroadcast) {
		using acs::schedule::ActorPipeline;
		using scene::schedule::ScenePipeline;
		using cell::schedule::CellStreamingPipeline;

		auto stages = Vector<uptr<PipelineStage>> {};
		stages.push_back(anchor(ScenePipeline::SceneBroadcastPrePhysics));
		stages.push_back(make_uptr<cell::schedule::CellStreamingStage>(CellStreamingPipeline::CellStreaming, nullptr));
		stages.push_back(anchor(ActorPipeline::ActorTickPrePhysics));

		auto decls = Vector<graph::StageDecl> {};
		for (const auto& stage : stages) {
			decls.push_back(stage->decl());
		}

		const auto result = graph::build(decls);
		ASSERT_TRUE(result.has_value());

		auto names = Vector<string> {};
		for (const auto idx : result->order) {
			names.emplace_back(result->nodes[idx].name);
		}
		const auto expected = Vector<string> {
			string { ActorPipeline::ActorTickPrePhysics },
			string { CellStreamingPipeline::CellStreaming },
			string { ScenePipeline::SceneBroadcastPrePhysics }
		};
		EXPECT_EQ(names, expected);
	}

	TEST_F(CellActivation, StreamerIsNoSceneSystem) {
		static_assert(not std::derived_from<cell::CellStreamer, scene::SceneSystemBase>);
		static_assert(not std::derived_from<cell::schedule::CellStreamingStage, scene::SceneSystemBase>);

		const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		DenseSet<Arci<core::Level>> levels {};
		levels.insert(core::make_root_like_level());
		auto universe = make_uptr<core::Universe>(make_uptr<test::StubScene>(), std::move(levels));
		ASSERT_TRUE(universe->hasCellStreaming());

		size_t systems = 0uLL;
		universe->getScene()->forEachSystem([&systems](ref<scene::SceneSystemBase>) { ++systems; });
		EXPECT_EQ(systems, 0uLL);

		universe.reset();
	}

	TEST_F(CellActivation, StageSkipsUniversesWithoutCellStreaming) {
		const auto engine = make_uptr<ContextEngine>();
		const auto level = Arci<core::Level>::create(generate_level_guid());
		auto clock = test::FakeStepClock {};
		auto backend = test::FakeCellBackend { clock };

		/* A torn down universe is the one without cell streaming. */
		auto torn = makeUniverse(level);
		torn->teardown();
		auto live = makeUniverse(level);
		auto manifest = cell::CellManifest {};
		manifest.upsert(rowOf(keyOf(0, 0), level->guid()));
		live->getCellStreaming().setManifest(std::move(manifest));
		live->getCellStreaming().setBackend(backend);
		live->getCellStreaming().pin(keyOf(0, 0));

		auto none = core::Session {};
		auto first = core::Session {};
		auto second = core::Session {};
		first.getUniverseContext().setCurrentUniverse(std::move(torn));
		second.getUniverseContext().setCurrentUniverse(std::move(live));
		for (const auto* session : { &none, &first, &second }) {
			engine->contexts.push_back(nmpt<core::UniverseContext> { std::addressof(session->getUniverseContext()) });
		}

		auto capture = Capture {};
		auto stage = cell::schedule::CellStreamingStage { cell::schedule::CellStreamingPipeline::CellStreaming, nullptr };
		stage.staticDispatch(StaticStageDispatcher { &capture, &Capture::enqueue });
		ASSERT_NE(capture.task, nullptr);
		const auto owned = uptr<const task::RepetitiveTask> { capture.task };

		EXPECT_TRUE(owned->invoke());
		EXPECT_EQ(backend.beginLoads.size(), 1uz);

		engine->contexts.clear();
		first.getUniverseContext().setCurrentUniverse(nullptr);
		second.getUniverseContext().setCurrentUniverse(nullptr);
	}
}
