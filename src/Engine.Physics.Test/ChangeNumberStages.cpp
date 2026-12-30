#include "pch.h"

/**/

#include <Heliogrim.Test/TestSupport.hpp>

#include "SceneHarness.hpp"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Physics;
import Engine.Physics.Components;
import Engine.Physics.Scene;
import Engine.Physics.Schedule;
import Engine.Reflect;
import Engine.Scene;
import Engine.Scene.Schedule;
import Engine.Scheduler;
import std;

using namespace hg::engine::acs;
using namespace hg::engine::physics;
using namespace hg::engine::scheduler;
using namespace hg::engine::scene;
using namespace hg::engine;
using namespace hg;

/**/

namespace hg::test {
	namespace {
		class ContextEngine final :
			public TestSchedulerEngine {
		public:
			using TestSchedulerEngine::TestSchedulerEngine;

		public:
			Vector<nmpt<core::UniverseContext>> contexts;

			[[nodiscard]] std::span<const nmpt<core::UniverseContext>> getUniverseContexts() const noexcept override {
				return contexts;
			}
		};

		class CountingScene final :
			public Scene<PhysicsSceneSystem> {
		public:
			~CountingScene() override {
				if (destroyed != nullptr) {
					*destroyed = true;
				}
			}

		public:
			// The change number of each broadcast; one worker broadcasts a scene at a time.
			Vector<u64> numbers;
			StubRegisterContext context;

			// Set both to release the universe of this scene from within its broadcast.
			ptr<core::UniverseContext> release = nullptr;
			ptr<bool> aliveAfterRelease = nullptr;
			ptr<bool> destroyed = nullptr;

			void broadcast(SceneBroadcastFlags) override {
				numbers.push_back(engine::ActorModule::get()->getRegistry()->changes().now().value);
				if (release != nullptr) {
					// Locals only: a released universe takes this scene with it.
					auto* const alive = aliveAfterRelease;
					const auto* const gone = destroyed;
					std::exchange(release, nullptr)->setCurrentUniverse(nullptr);
					*alive = not *gone;
				}
			}

			[[nodiscard]] nmpt<IComponentRegisterContext> registerContext() noexcept override {
				return &context;
			}
		};

		/* Keeps what a stage enqueues, so the test runs it on this thread. */
		struct Capture {
			const task::RepetitiveTask* task = nullptr;

			void enqueue(mref<non_owning_rptr<const task::TaskDelegate>> task_) {
				task = static_cast<ptr<const task::RepetitiveTask>>(task_);
			}
		};

		void run(ref<PipelineStage> stage_) {
			auto capture = Capture {};
			stage_.staticDispatch(StaticStageDispatcher { &capture, &Capture::enqueue });
			const auto owned = uptr<const task::RepetitiveTask> { capture.task };
			owned->invoke();
		}
	}

	class ChangeNumberStages :
		public ::testing::Test {
	private:
		ptr<ContextEngine> _engine = new ContextEngine(4u);
		SceneHarness _harness { UniquePtr<TestSchedulerEngine> { _engine } };
		uptr<engine::ActorModule> _actors;

	protected:
		Vector<uptr<core::Session>> _sessions;
		// Written by a scene, which may outlive the test body.
		bool _aliveAfterRelease = false;
		bool _destroyed = false;

	protected:
		void SetUp() override {
			_actors = make_uptr<engine::ActorModule>(*_engine);
			_actors->setup();
			_engine->getModules().addCoreModule(*_actors, engine::core::ActorDepKey);
		}

		void TearDown() override {
			_engine->contexts.clear();
			for (const auto& session : _sessions) {
				session->getUniverseContext().setCurrentUniverse(nullptr);
			}
			_engine->getModules().removeCoreModule(*_actors);
			_actors.reset();
		}

		[[nodiscard]] std::pair<ref<core::Universe>, ref<CountingScene>> addUniverse() {
			DenseSet<Arci<core::Level>> levels {};
			levels.insert(core::make_root_like_level());
			auto scene = make_uptr<CountingScene>();
			auto& sceneRef = *scene;
			auto universe = make_sptr<core::Universe>(std::move(scene), std::move(levels));
			auto& universeRef = *universe;
			sceneRef.prepare();

			auto& session = *_sessions.emplace_back(make_uptr<core::Session>());
			session.getUniverseContext().setCurrentUniverse(std::move(universe));
			_engine->contexts.push_back(nmpt<core::UniverseContext> { std::addressof(session.getUniverseContext()) });
			return { universeRef, sceneRef };
		}

		[[nodiscard]] static ref<Registry> registry() {
			return *engine::ActorModule::get()->getRegistry();
		}

		[[nodiscard]] static bool changedAfter(const ChangeNumber seen_, ref<const HierarchyComponent> component_) {
			auto found = false;
			const auto reader = registry().addChangeReader(
				std::array {
					ChangeWish { .kind = ::hg::refl::query_type_id<HierarchyComponent>::result {}(), .values = { .transform = true, .render = true } }
				}
			);
			ChangeCursor cursor { reader };
			cursor.debugReadUpTo(seen_);
			registry().forEachChanged(
				cursor,
				[&](ref<HierarchyComponent> changed_, const ChangeKinds) {
					found = found || std::addressof(changed_) == std::addressof(component_);
				}
			);
			registry().removeChangeReader(reader);
			return found;
		}
	};

	TEST_F(ChangeNumberStages, BroadcastAdvancesOnceForTwoUniverses) {

		auto [firstUniverse, first] = addUniverse();
		auto [secondUniverse, second] = addUniverse();
		auto prePhysics = scene::schedule::SceneBroadcastStage {
			scene::schedule::ScenePipeline::SceneBroadcastPrePhysics, nullptr,
			{ .flags = SceneBroadcastFlagBits::ePrePhysics }
		};
		auto postPhysics = scene::schedule::SceneBroadcastStage {
			scene::schedule::ScenePipeline::SceneBroadcastPostPhysics, nullptr,
			{ .flags = SceneBroadcastFlagBits::ePostPhysics }
		};
		const auto start = registry().changes().now();

		run(prePhysics);

		EXPECT_EQ(registry().changes().now().value, start.value + 1uLL);
		EXPECT_EQ(first.numbers, (Vector<u64> { start.value + 1uLL }));
		EXPECT_EQ(second.numbers, (Vector<u64> { start.value + 1uLL }));

		run(postPhysics);

		EXPECT_EQ(registry().changes().now().value, start.value + 2uLL);
		EXPECT_EQ(first.numbers, (Vector<u64> { start.value + 1uLL, start.value + 2uLL }));
		EXPECT_EQ(second.numbers, (Vector<u64> { start.value + 1uLL, start.value + 2uLL }));
	}

	TEST_F(ChangeNumberStages, BroadcastPrunesTeleportsAfterWindow) {

		auto postPhysics = scene::schedule::SceneBroadcastStage {
			scene::schedule::ScenePipeline::SceneBroadcastPostPhysics, nullptr,
			{ .flags = SceneBroadcastFlagBits::ePostPhysics }
		};
		auto* const actor = registry().createActor<Actor>(registry().acquireDomain(), ActorInitializer { registry() });
		auto& component = *actor->addComponent<HierarchyComponent>();

		component.teleportTo(Transform {});
		const auto teleported = registry().changes().now();
		// Asking as of an early `now` shows whether the entry is still there.
		const auto before = ChangeNumber { teleported.value - 1uLL };
		const auto early = ChangeNumber { before.value + TeleportList::window };

		for (u32 step = 0u; step < TeleportList::window; ++step) {
			run(postPhysics);
		}

		EXPECT_TRUE(registry().teleports().teleportedSince(component, before, early));

		run(postPhysics);

		EXPECT_FALSE(registry().teleports().teleportedSince(component, before, early));

		auto* owner = actor;
		registry().destroyActor(std::move(owner));
	}

	TEST_F(ChangeNumberStages, BroadcastReachesEverySceneOnce) {

		auto prePhysics = scene::schedule::SceneBroadcastStage {
			scene::schedule::ScenePipeline::SceneBroadcastPrePhysics, nullptr,
			{ .flags = SceneBroadcastFlagBits::ePrePhysics }
		};
		Vector<ptr<CountingScene>> scenes {};
		scenes.push_back(std::addressof(addUniverse().second));

		run(prePhysics);

		EXPECT_EQ(scenes.front()->numbers.size(), 1uLL);

		// More scenes than the four workers of the harness.
		while (scenes.size() < 9uLL) {
			scenes.push_back(std::addressof(addUniverse().second));
		}

		run(prePhysics);

		EXPECT_EQ(scenes.front()->numbers.size(), 2uLL);
		for (const auto* const scene : scenes | std::views::drop(1)) {
			EXPECT_EQ(scene->numbers.size(), 1uLL);
		}
	}

	TEST_F(ChangeNumberStages, BroadcastKeepsItsUniverseAlive) {

		auto postPhysics = scene::schedule::SceneBroadcastStage {
			scene::schedule::ScenePipeline::SceneBroadcastPostPhysics, nullptr,
			{ .flags = SceneBroadcastFlagBits::ePostPhysics }
		};
		auto [universe, scene] = addUniverse();
		// A second universe takes the broadcast onto the parallel path.
		static_cast<void>(addUniverse());
		scene.release = std::addressof(_sessions.front()->getUniverseContext());
		scene.aliveAfterRelease = &_aliveAfterRelease;
		scene.destroyed = &_destroyed;

		run(postPhysics);

		EXPECT_TRUE(_aliveAfterRelease);
		EXPECT_TRUE(_destroyed);
	}

	TEST_F(ChangeNumberStages, ReadbackAdvancesAfterItsWrites) {

		auto [universe, scene] = addUniverse();
		auto* const actor = registry().createActor<Actor>(registry().acquireDomain(), ActorInitializer { registry() });
		auto& sphere = *actor->addComponent<SphereShapeCollisionComponent>();
		sphere.radius = math::Vector1f32 { 0.5F };
		sphere.setRelativeLocationAndRotator(math::Location { 0.F, 10.F, 0.F }, math::Rotator {});
		actor->registerComponents(universe, scene.context);

		auto& system = *scene.getSceneSystem<PhysicsSceneSystem>();
		auto batch = std::array<ptr<SceneComponent>, 1> { &sphere };
		system.add(sphere.getMetaClass(), batch);
		system.world()->step(1.F / 60.F, 1u);

		auto readback = physics::schedule::PhysicsReadbackStage {
			physics::schedule::PhysicsPipeline::PhysicsReadback, nullptr
		};
		static_cast<void>(registry().closeChanges());
		const auto open = registry().changes().now();

		run(readback);

		EXPECT_LT(sphere.getUniverseLocation().into().y, 10.F);
		EXPECT_EQ(registry().changes().now().value, open.value + 1uLL);
		EXPECT_TRUE(changedAfter(ChangeNumber { open.value - 1uLL }, sphere));
		EXPECT_FALSE(changedAfter(open, sphere));

		sphere.setRelativeLocationAndRotator(math::Location { 1.F, 2.F, 3.F }, math::Rotator {});

		EXPECT_TRUE(changedAfter(open, sphere));

		auto* owner = actor;
		owner->unregisterComponents(scene.context);
		registry().destroyActor(std::move(owner));
	}
}
