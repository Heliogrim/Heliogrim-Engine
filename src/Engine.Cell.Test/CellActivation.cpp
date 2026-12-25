#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>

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

namespace CellModule {
	namespace {
		class StubRegisterContext final :
			public IComponentRegisterContext {
		public:
			void add(ptr<HierarchyComponent>) override {}

			void add(ref<const ComponentHierarchy>) override {}

			void remove(ptr<HierarchyComponent>) override {}

			void remove(ref<const ComponentHierarchy>) override {}
		};

		// shortcut: copy of the CellUniverse.cpp stub scene, move to a shared test header when a third test needs it
		class StubScene final :
			public scene::SceneBase {
		public:
			void prepare() override {}

			void cleanup() override {}

			void broadcast(scene::SceneBroadcastFlags) override {}

			void update(scene::SceneUpdateFlags) override {}

			void postprocess(scene::ScenePostProcessFlags) override {}

			bool add(const ptr<SceneComponent>) override { return false; }

			bool remove(const ptr<const SceneComponent>) override { return false; }

			nmpt<IComponentRegisterContext> registerContext() noexcept override { return &_ctx; }

			bool hasSceneSystem(const ptr<const MetaClass>) const noexcept override { return false; }

			nmpt<scene::SceneSystemBase> getSceneSystem(size_t) const noexcept override { return nullptr; }

			nmpt<scene::SceneSystemBase> getSceneSystem(const ptr<const MetaClass>) const noexcept override {
				return nullptr;
			}

		private:
			StubRegisterContext _ctx;
		};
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
		auto universe = make_uptr<core::Universe>(make_uptr<StubScene>(), std::move(levels));
		ASSERT_TRUE(universe->hasCellStreaming());

		size_t systems = 0uLL;
		universe->getScene()->forEachSystem([&systems](ref<scene::SceneSystemBase>) { ++systems; });
		EXPECT_EQ(systems, 0uLL);

		universe.reset();
	}
}
