#include "pch.h"

/**/

#include "TestSupport.hpp"
#include "../Engine.Physics.Test/SceneHarness.hpp"
#include "../Engine.Scheduler.Test/StageTaskCapture.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Physics.Components;
import Engine.Physics.Jolt;
import Engine.Physics.Scene;
import Engine.Physics.Schedule;
import Engine.Reflect;
import Engine.Resource.Archive;
import Engine.Scene;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim;
import Heliogrim.Actors;
import std;

using namespace hg::engine::acs;
using namespace hg::engine::physics;
using namespace hg::engine::physics::schedule;
using namespace hg::engine::resource;
using namespace hg::engine::serialization;
using namespace hg;

namespace hg::test {
	class PhysicsStubScene final :
		public StubScene {
	public:
		mutable PhysicsSceneSystem system;

	public:
		using StubScene::getSceneSystem;

		nmpt<engine::scene::SceneSystemBase> getSceneSystem(const ptr<const MetaClass>) const noexcept override {
			return &system;
		}
	};

	/* A level with one rotated sphere at (0, 10, 0), run by the real physics stages. */
	class HaltedUniverseTest :
		public ::testing::Test {
	protected:
		// outlives the harness, whose engine unregisters it
		engine::SerializationModule _serialization;
		SceneHarness _harness;
		engine::ActorModule _actors { _harness.engine() };
		engine::core::Session _session;

		Arci<engine::core::Level> _level;
		ptr<engine::core::Universe> _universe = nullptr;
		ptr<PhysicsSceneSystem> _system = nullptr;

	protected:
		void SetUp() override {
			_harness.engine().getModules().addRootModule(_serialization);
			_serialization.addActorScheme(
				SphereShapeGeometryActor::typeId,
				MakeArchetypeFnSet(&SphereShapeGeometryActor::actorClass())
			);
			_actors.setup();
			_harness.engine().getModules().addCoreModule(_actors, engine::core::ActorDepKey);

			auto scene = make_uptr<PhysicsStubScene>();
			_system = &scene->system;
			_system->prepare();
			_level = engine::core::make_root_like_level();
			auto universe = make_sptr<engine::core::Universe>(std::move(scene), DenseSet<Arci<engine::core::Level>> { _level });
			_universe = universe.get();
			_session.getUniverseContext().setCurrentUniverse(std::move(universe));
			_harness.engine().addUniverseContext(std::addressof(_session.getUniverseContext()));

			auto actor = CreateActor<SphereShapeGeometryActor>();
			// a rotation the readback does not reproduce bit for bit
			actor->getRootComponent()->setRelativeLocationAndRotator(
				math::Location { 0.F, 10.F, 0.F },
				math::Rotator { math::fquaternion { 0.0223F, 0.4397F, 0.3604F, 0.8224F } }
			);
			std::ignore = _level->addActor(std::move(actor));
			auto batch = std::array<ptr<SceneComponent>, 1> { sphereOf(*_level) };
			_system->add(batch[0]->getMetaClass(), batch);

			// gives the tick stage a non zero delta time
			_harness.engine().getTiming().updateTimings();
		}

		void TearDown() override {
			destroyUniverse();
			_harness.engine().getModules().removeCoreModule(_actors);
		}

	protected:
		void destroyUniverse() {
			if (_universe == nullptr) {
				return;
			}

			_system->cleanup();
			_universe->uncommitLevel(*_level);
			_session.getUniverseContext().setCurrentUniverse(nullptr);
			_system = nullptr;
			_universe = nullptr;
			_level = {};
		}

		[[nodiscard]] static ptr<SphereShapeCollisionComponent> sphereOf(ref<const engine::core::Level> level_) {
			const auto actor = Cast<SphereShapeGeometryActor>(std::addressof(*level_.getActors()[0]));
			return std::addressof(*actor->getSphereShapeCollisionComponent());
		}

		template <class StageType_>
		static void runStage() {
			auto stage = StageType_ { "stage", nullptr };
			std::ignore = StageTaskCapture::from(stage)->invoke();
		}

		void runFrames() {
			for (auto i = 0u; i < 120u; ++i) {
				_system->update(engine::scene::SceneUpdateFlags {});
				runStage<PhysicsTickStage>();
				runStage<PhysicsReadbackStage>();
			}
		}

		static void expectSamePose(
			ref<const HierarchyComponent::UniverseTransform> actual_,
			ref<const HierarchyComponent::UniverseTransform> expected_
		) {
			const auto location = actual_.location.into();
			const auto expectedLocation = expected_.location.into();
			EXPECT_EQ(location.x, expectedLocation.x);
			EXPECT_EQ(location.y, expectedLocation.y);
			EXPECT_EQ(location.z, expectedLocation.z);

			const auto rotation = actual_.rotator.into()._quat;
			const auto expectedRotation = expected_.rotator.into()._quat;
			EXPECT_EQ(rotation.x, expectedRotation.x);
			EXPECT_EQ(rotation.y, expectedRotation.y);
			EXPECT_EQ(rotation.z, expectedRotation.z);
			EXPECT_EQ(rotation.w, expectedRotation.w);
		}
	};

	TEST_F(HaltedUniverseTest, SimulatingUniverseMovesTheSphere) {

		runFrames();

		EXPECT_LT(sphereOf(*_level)->getUniverseLocation().into().y, 10.F);
	}

	TEST_F(HaltedUniverseTest, HaltedUniverseKeepsPoseAndBody) {

		const auto placed = sphereOf(*_level)->getUniverseTransform();
		_universe->setSimulating(false);

		runFrames();

		expectSamePose(sphereOf(*_level)->getUniverseTransform(), placed);
		const auto from = math::WorldPosition { math::dvec3 { 0.0, 10.0, -10.0 } };
		const auto hit = _system->world()->rayCast(from, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		EXPECT_EQ(_system->world()->transform(hit->body).first.asDouble().y, 10.0);
	}

	TEST_F(HaltedUniverseTest, EditingWhileHaltedMovesTheBody) {

		_universe->setSimulating(false);
		runFrames();

		sphereOf(*_level)->setRelativeLocationAndRotator(math::Location { 5.F, 6.F, 0.F }, math::Rotator {});
		runFrames();

		const auto from = math::WorldPosition { math::dvec3 { 5.0, 6.0, -10.0 } };
		const auto hit = _system->world()->rayCast(from, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		const auto position = _system->world()->transform(hit->body).first.asDouble();
		EXPECT_EQ(position.x, 5.0);
		EXPECT_EQ(position.y, 6.0);
		EXPECT_EQ(position.z, 0.0);
	}

	TEST_F(HaltedUniverseTest, SwappingBodiesWhileHaltedHasNoLimit) {

		_universe->setSimulating(false);
		auto& shapes = _harness.physics().backend().shapes();
		const auto shape = shapes.acquire(engine::physics::ShapeDesc {});
		auto world = _system->world();

		auto bodies = std::deque<BodyHandle> {};
		for (auto i = 0u; i < 20'000u; ++i) {
			if (bodies.size() == 200uz) {
				world->destroyBody(bodies.front());
				bodies.pop_front();
			}
			bodies.push_back(
				world->createBody(
					BodyDesc {
						.shape = shape,
						.motion = MotionType::eDynamic,
						.layer = ObjectLayer::eMoving,
						.tier = BodyTier::eFull,
						.position = math::WorldPosition { math::dvec3 { 3.0 * static_cast<double>(i % 1009u), 0.0, 0.0 } }
					}
				)
			);

			if (i % 100u == 0u) {
				runStage<PhysicsTickStage>();
			}
		}

		EXPECT_EQ(world->transform(bodies.front()).first.asDouble().y, 0.0);

		destroyUniverse();
		shapes.release(shape);
	}

	TEST_F(HaltedUniverseTest, SavesThePlacedPose) {

		const auto placed = sphereOf(*_level)->getUniverseTransform();
		_universe->setSimulating(false);
		runFrames();

		auto archive = BufferArchive {};
		{
			auto structured = StructuredArchive { archive };
			_serialization.serialize(*_level, structured);
		}
		destroyUniverse();
		archive.seek(0);
		auto sink = engine::diag::CollectingSink {};
		const auto loaded = engine::core::loadLevel(archive, "halted", sink, nullptr);

		ASSERT_TRUE(loaded.has_value());
		ASSERT_FALSE(sink.hasErrors());
		ASSERT_EQ(loaded.value()->getActors().size(), 1uz);
		expectSamePose(sphereOf(*loaded.value())->getUniverseTransform(), placed);
	}
}
