#include "pch.h"

/**/


import Engine.Common;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Event;
import Engine.Level;
import Engine.Scene;
import Engine.Scheduler;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::core;

namespace Core {
	namespace {
		class StubRegisterContext final :
			public IComponentRegisterContext {
		public:
			void add(ptr<HierarchyComponent>) override {}

			void add(ref<const ComponentHierarchy>) override {}

			void remove(ptr<HierarchyComponent>) override {}

			void remove(ref<const ComponentHierarchy>) override {}
		};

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

		/* Lifecycle stays at eUndefined so ~Engine::tidy() has nothing to run. */
		class TestEngine final :
			public Engine {
		public:
			using Engine::enqueueRemovedUniverse;

			bool preInit() override { return true; }

			bool init() override { return true; }

			bool postInit() override { return true; }

			bool start() override { return true; }

			bool stop() override { return true; }

			bool shutdown() override { return true; }

			bool exit() override { return true; }

			ref<Config> getConfig() const noexcept override { std::unreachable(); }

			ref<GlobalEventEmitter> getEmitter() const noexcept override { return _emitter; }

			ref<core::Modules> getModules() const noexcept override { std::unreachable(); }

			ref<core::Timing> getTiming() const noexcept override { std::unreachable(); }

			std::span<const nmpt<core::UniverseContext>> getUniverseContexts() const noexcept override { return {}; }

			void addUniverse(mref<SharedPtr<core::Universe>>) override {}

			void removeUniverse(mref<SharedPtr<core::Universe>>) override {}

		private:
			mutable GlobalEventEmitter _emitter;
		};

		[[nodiscard]] SharedPtr<core::Universe> makeUniverse() {
			DenseSet<Arci<core::Level>> levels {};
			levels.insert(make_root_like_level());
			return std::make_shared<core::Universe>(make_uptr<StubScene>(), std::move(levels));
		}
	}

	TEST(UniverseDrain, EmitsRemoveEventInEnqueueOrder) {
		TestEngine engine {};

		auto a = makeUniverse();
		auto b = makeUniverse();
		auto c = makeUniverse();
		const std::vector<const core::Universe*> expected { a.get(), b.get(), c.get() };

		std::vector<const core::Universe*> seen {};
		engine.getEmitter().on<UniverseRemoveEvent>(
			[&seen](cref<UniverseRemoveEvent> event_) { seen.push_back(event_.getUniverse().get()); }
		);

		engine.enqueueRemovedUniverse(std::move(a));
		engine.enqueueRemovedUniverse(std::move(b));
		engine.enqueueRemovedUniverse(std::move(c));
		EXPECT_TRUE(engine.hasPendingRemovedUniverses());

		engine.drainRemovedUniverses();

		EXPECT_FALSE(engine.hasPendingRemovedUniverses());
		EXPECT_EQ(seen, expected);
	}

	TEST(UniverseDrain, StopWithPendingDrainFinishes) {
		using Identifier = scheduler::PipelineStage::identifier_type;
		using schedule::CorePipeline;

		TestEngine engine {};
		core::Modules modules {};
		auto sched = make_uptr<CompScheduler>();
		modules.addRootModule(*sched);
		sched->setup(1uL, Scheduler::default_worker_reserve, {});

		const auto pipeline = sched->getCompositePipeline();
		// TeardownStage declares itself after TickBegin.
		(void)pipeline->registerStage(
			make_uptr<scheduler::EmptyPipelineStage>(
				Identifier::from(CorePipeline::TickBegin),
				nullptr,
				scheduler::graph::StageDecl { .name = CorePipeline::TickBegin }
			)
		);
		(void)pipeline->registerStage(make_uptr<schedule::TeardownStage>(Identifier::from(CorePipeline::Teardown), nullptr));
		pipeline->setup();
		pipeline->start();

		auto universe = makeUniverse();
		const auto removed = std::weak_ptr<core::Universe> { universe };

		scheduler::Signal stopped {};
		scheduler::exec(
			[&] {
				pipeline->runBetweenFrames(
					[&] {
						engine.enqueueRemovedUniverse(std::move(universe));
						EXPECT_TRUE(engine.hasPendingRemovedUniverses());
					}
				);
				schedule::TeardownStage::waitRemovedUniversesDrained(engine);
				pipeline->runBetweenFrames([&] { EXPECT_TRUE(removed.expired()); });
				pipeline->stop();
				stopped.set();
			}
		);
		stopped.wait();

		EXPECT_FALSE(engine.hasPendingRemovedUniverses());
		pipeline->destroy();
		modules.removeRootModule(*sched);
	}

	TEST(UniverseDrain, ThrowingListenerStillReleasesBatch) {
		TestEngine engine {};

		auto a = makeUniverse();
		auto b = makeUniverse();
		std::weak_ptr<core::Universe> weakA { a };
		std::weak_ptr<core::Universe> weakB { b };

		engine.getEmitter().on<UniverseRemoveEvent>(
			[](cref<UniverseRemoveEvent>) { throw std::runtime_error { "listener" }; }
		);

		engine.enqueueRemovedUniverse(std::move(a));
		engine.enqueueRemovedUniverse(std::move(b));

		EXPECT_THROW(engine.drainRemovedUniverses(), std::runtime_error);

		EXPECT_FALSE(engine.hasPendingRemovedUniverses());
		EXPECT_TRUE(weakA.expired());
		EXPECT_TRUE(weakB.expired());
	}

	TEST(UniverseDrain, TeardownIsIdempotent) {
		const auto universe = makeUniverse();
		ASSERT_NE(universe->getRootLevel().get(), nullptr);

		universe->teardown();
		EXPECT_NO_THROW(universe->teardown());

		EXPECT_EQ(universe->getRootLevel().get(), nullptr);
		EXPECT_TRUE(universe->getLevels().empty());
	}

	TEST(UniverseDrain, LevelCallsAfterTeardownSkipCellStreaming) {
		const auto universe = makeUniverse();
		const auto level = make_root_like_level();
		universe->teardown();
		ASSERT_FALSE(universe->hasCellStreaming());

		/* An attached level reaches the cell streaming lookup in destroyActor; only the hasCellStreaming guard keeps it off the dead instance. */
		level->setOwnerUniverse(Some<ref<core::Universe>>(*universe));
		EXPECT_FALSE(level->destroyActor(nmpt<Actor> {}));

		EXPECT_FALSE(universe->removeLevel(level));
		EXPECT_NO_FATAL_FAILURE(universe->applyLevelChanges());
		EXPECT_TRUE(universe->getLevels().empty());
		universe->addLevel(clone(level));
		universe->applyLevelChanges();
		EXPECT_TRUE(universe->getLevels().empty());
		EXPECT_FALSE(universe->hasCellStreaming());
	}

	TEST(UniverseDrain, EmptyDrainIsNoOp) {
		TestEngine engine {};
		bool fired = false;
		engine.getEmitter().on<UniverseRemoveEvent>([&fired](cref<UniverseRemoveEvent>) { fired = true; });

		EXPECT_FALSE(engine.hasPendingRemovedUniverses());
		engine.drainRemovedUniverses();

		EXPECT_FALSE(engine.hasPendingRemovedUniverses());
		EXPECT_FALSE(fired);
	}

	TEST(UniverseDrain, RemovalAfterCloseIsReleasedAtOnce) {
		TestEngine engine {};

		auto a = makeUniverse();
		std::weak_ptr<core::Universe> weakA { a };
		const std::vector<ptr<const core::Universe>> expected { a.get() };

		std::vector<ptr<const core::Universe>> seen {};
		engine.getEmitter().on<UniverseRemoveEvent>(
			[&seen](ref<const UniverseRemoveEvent> event_) { seen.push_back(event_.getUniverse().get()); }
		);

		engine.closeRemovedUniverses();
		engine.enqueueRemovedUniverse(std::move(a));

		EXPECT_EQ(seen, expected);
		EXPECT_TRUE(weakA.expired());
		EXPECT_FALSE(engine.hasPendingRemovedUniverses());
	}

	TEST(UniverseDrain, CloseReleasesQueuedUniverses) {
		TestEngine engine {};

		auto a = makeUniverse();
		std::weak_ptr<core::Universe> weakA { a };
		const std::vector<ptr<const core::Universe>> expected { a.get() };

		std::vector<ptr<const core::Universe>> seen {};
		engine.getEmitter().on<UniverseRemoveEvent>(
			[&seen](ref<const UniverseRemoveEvent> event_) { seen.push_back(event_.getUniverse().get()); }
		);

		engine.enqueueRemovedUniverse(std::move(a));
		engine.closeRemovedUniverses();

		EXPECT_EQ(seen, expected);
		EXPECT_TRUE(weakA.expired());
		EXPECT_FALSE(engine.hasPendingRemovedUniverses());
	}
}
