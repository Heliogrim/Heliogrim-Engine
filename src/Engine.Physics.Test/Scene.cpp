#include "pch.h"

/**/

#include "SceneHarness.hpp"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Physics;
import Engine.Physics.Components;
import Engine.Physics.Jolt;
import Engine.Physics.Scene;
import Engine.Reflect;
import Engine.Scene;
import Engine.Scheduler;
import std;

using namespace hg::engine::physics;
using namespace hg;

/**/

namespace hg::test {
	class PhysicsSceneTest :
		public ::testing::Test {
	protected:
		SceneHarness _harness;
		PhysicsSceneSystem _system;
		BoxShapeCollisionComponent _box = BoxShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };
		SphereShapeCollisionComponent _sphere = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };

		SphereShapeCollisionComponent _child = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, &_sphere };
		BoxShapeCollisionComponent _middle = BoxShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, &_sphere };
		SphereShapeCollisionComponent _grandchild = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, &_middle };
		SphereShapeCollisionComponent _greatChild = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, &_child };

	protected:
		void TearDown() override {
			// every exit path of a test must release bodies, shapes and the world before the harness destroys the backend
			_system.cleanup();
		}

	protected:
		void addBox() {
			_box.extent = math::Vector3f32 { 2.F, 2.F, 2.F };
			auto batch = std::array<ptr<SceneComponent>, 1> { &_box };
			_system.add(_box.getMetaClass(), batch);
		}

		void addSphere(ref<SphereShapeCollisionComponent> sphere_, const float x_, const float y_) {
			sphere_.radius = math::Vector1f32 { 0.5F };
			sphere_.setRelativeLocationAndRotator(math::Location { x_, y_, 0.F }, math::Rotator {});
			auto batch = std::array<ptr<SceneComponent>, 1> { &sphere_ };
			_system.add(sphere_.getMetaClass(), batch);
		}

	protected:
		void step() {
			_system.world()->step(1.F / 60.F, 1u);
		}

		void runUntilAsleep(const BodyHandle resting_, const BodyHandle falling_) {
			const auto moved = [this](const BodyHandle body_) { return std::ranges::contains(_system.world()->movedBodies(), body_); };

			auto steps = 0u;
			do {
				step();
				_system.readback();
			} while (++steps < 480u && moved(resting_));

			ASSERT_FALSE(moved(resting_));
			ASSERT_TRUE(moved(falling_));

			step();
			_system.readback();
			ASSERT_FALSE(moved(resting_));
		}

	protected:
		[[nodiscard]] BodyHandle bodyAt(const float x_, const float y_) {
			const auto from = math::WorldPosition { math::dvec3 { static_cast<double>(x_), static_cast<double>(y_), -10.0 } };
			const auto hit = _system.world()->rayCast(from, math::fvec3 { 0.F, 0.F, 20.F });
			EXPECT_TRUE(hit.has_value());
			return hit.has_value() ? hit->body : BodyHandle {};
		}

		void expectAtBody(ref<const SceneComponent> component_, const BodyHandle body_) {
			const auto position = _system.world()->transform(body_).first.asDouble();
			const auto location = component_.getUniverseLocation().into();
			EXPECT_NEAR(location.x, position.x, 1e-3);
			EXPECT_NEAR(location.y, position.y, 1e-3);
			EXPECT_NEAR(location.z, position.z, 1e-3);
		}

	protected:
		static void measureReadback(const u32 active_) {
			auto box = BoxShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };
			auto spheres = std::deque<SphereShapeCollisionComponent> {};
			auto system = PhysicsSceneSystem {};
			system.prepare();

			box.extent = math::Vector3f32 { 80.F, 2.F, 80.F };
			auto boxes = std::array<ptr<SceneComponent>, 1> { &box };
			system.add(box.getMetaClass(), boxes);

			for (auto i = 0u; i < 1000u; ++i) {
				auto& sphere = spheres.emplace_back(ComponentGuid {}, CachedActorPointer {}, nullptr);
				sphere.radius = math::Vector1f32 { 0.5F };
				const auto x = static_cast<float>(i % 32u) * 2.F - 31.F;
				const auto y = i < active_ ? 1000.F : 1.5F;
				const auto row = i / 32u;
				const auto z = static_cast<float>(row) * 2.F - 31.F;
				sphere.setRelativeLocationAndRotator(math::Location { x, y, z }, math::Rotator {});
				auto batch = std::array<ptr<SceneComponent>, 1> { &sphere };
				system.add(sphere.getMetaClass(), batch);
			}

			// no update: it writes the narrowed pose back to every body, so none would fall asleep
			auto frame = [&system] {
				system.world()->step(1.F / 60.F, 1u);
				const auto begin = std::chrono::steady_clock::now();
				system.readback();
				return std::chrono::duration<double, std::micro> { std::chrono::steady_clock::now() - begin }.count();
			};

			auto steps = 0u;
			do {
				frame();
			} while (++steps < 480u && system.world()->movedBodies().size() != active_);

			auto times = std::array<double, 60> {};
			for (auto& time : times) {
				time = frame();
				EXPECT_EQ(system.world()->movedBodies().size(), active_);
			}

			std::ranges::sort(times);
			std::printf(
				"[ BENCH    ] ReadbackCost share=%u moved=%zu median_us=%.2f\n",
				active_ / 10u,
				system.world()->movedBodies().size(),
				times[times.size() / 2]
			);

			system.cleanup();
		}
	};

	TEST_F(PhysicsSceneTest, PrepareCreatesWorldAndCleanupReleasesEverything) {

		auto& backend = _harness.physics().backend();

		EXPECT_FALSE(_system.world().has_value());

		_system.prepare();
		ASSERT_TRUE(_system.world().has_value());

		addBox();

		EXPECT_EQ(backend.shapes().liveShapes(), 1u);
		const auto hit = _system.world()->rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());

		const auto body = hit->body;
		auto removed = std::array<ptr<const SceneComponent>, 1> { &_box };
		_system.remove(_box.getMetaClass(), removed);
		EXPECT_FALSE(_system.world()->alive(body));
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		addBox();
		EXPECT_EQ(backend.shapes().liveShapes(), 1u);

		_system.readback();
		EXPECT_EQ(_system.events().epoch, 1u);

		_system.cleanup();

		EXPECT_EQ(backend.shapes().liveShapes(), 0u);
		EXPECT_FALSE(_system.world().has_value());
		EXPECT_EQ(_system.events().epoch, 0u);

		// the harness destroys the backend afterwards, which asserts on any live world or shape
	}

	TEST_F(PhysicsSceneTest, PrepareAfterCleanupAddsOneBodyPerComponent) {

		_system.prepare();
		_system.cleanup();
		_system.prepare();
		addBox();

		auto& shapes = _harness.physics().backend().shapes();
		const auto probe = shapes.acquire(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.5F });
		auto bodies = Vector<BodyHandle> {};
		_system.world()->overlap(probe, math::WorldPosition {}, math::fquaternion { 0.F, 0.F, 0.F, 1.F }, bodies);
		shapes.release(probe);

		EXPECT_EQ(bodies.size(), 1u);
	}

	TEST_F(PhysicsSceneTest, UpdateMovesTheBody) {

		_system.prepare();
		addBox();

		_box.setRelativeLocationAndRotator(math::Location { 5.F, 6.F, 7.F }, math::Rotator {});
		_system.update(engine::scene::SceneUpdateFlags {});

		auto& world = _system.world().value();
		const auto from = math::WorldPosition { math::dvec3 { 5.0, 6.0, -10.0 } };
		const auto hit = world.rayCast(from, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());

		const auto [position, rotation] = world.transform(hit->body);
		EXPECT_NEAR(position.asDouble().x, 5.0, 1e-4);
		EXPECT_NEAR(position.asDouble().y, 6.0, 1e-4);
		EXPECT_NEAR(position.asDouble().z, 7.0, 1e-4);

		const auto stale = world.rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		EXPECT_FALSE(stale.has_value());
	}

	TEST_F(PhysicsSceneTest, SphereModelFallsAndReadsBack) {

		_system.prepare();

		_sphere.radius = math::Vector1f32 { 0.5F };
		_sphere.setRelativeLocationAndRotator(math::Location { 0.F, 10.F, 0.F }, math::Rotator {});
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);

		auto& world = _system.world().value();
		const auto hit = world.rayCast(math::WorldPosition { math::dvec3 { 0.0, 10.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		const auto before = world.transform(hit->body).first.asDouble().y;

		for (auto i = 0u; i < 30u; ++i) {
			world.step(1.F / 60.F, 1u);
		}

		const auto after = world.transform(hit->body).first.asDouble().y;
		EXPECT_LT(after, before);

		_system.readback();
		EXPECT_LT(_sphere.getUniverseLocation().into().y, 10.F);
		EXPECT_NEAR(_sphere.getUniverseLocation().into().y, static_cast<float>(after), 1e-3);
	}

	TEST_F(PhysicsSceneTest, BackendWidthIsClampedToWorkers) {

		const auto width = _harness.physics().backend().width();
		EXPECT_GE(width, 1u);
		EXPECT_LE(width, static_cast<u32>(engine::Scheduler::get().value().getWorkerCount()));
	}

	TEST_F(PhysicsSceneTest, FrameLoopFallsUnderGravity) {

		_system.prepare();

		_sphere.radius = math::Vector1f32 { 0.5F };
		_sphere.setRelativeLocationAndRotator(math::Location { 0.F, 10.F, 0.F }, math::Rotator {});
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);

		constexpr auto frames = 60u;
		constexpr auto dt = 1.F / 60.F;

		auto previous = _sphere.getUniverseLocation().into().y;
		for (auto i = 0u; i < frames; ++i) {
			_system.update(engine::scene::SceneUpdateFlags {});
			_system.world()->step(dt, 1u);
			_system.readback();

			const auto height = _sphere.getUniverseLocation().into().y;
			EXPECT_LT(height, previous) << "frame " << i;
			previous = height;
		}

		// free fall over one second, 20 % tolerance
		const auto fallen = 10.F - previous;
		EXPECT_NEAR(fallen, 0.5F * 9.81F * frames * dt * frames * dt, 0.2F * 4.905F);
	}

	TEST_F(PhysicsSceneTest, BoxWithoutWorldCreatesNoBody) {

		auto& backend = _harness.physics().backend();

		addBox();
		_box.setRelativeLocationAndRotator(math::Location { 1.F, 2.F, 3.F }, math::Rotator {});
		_system.update(engine::scene::SceneUpdateFlags {});
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		auto removed = std::array<ptr<const SceneComponent>, 1> { &_box };
		_system.remove(_box.getMetaClass(), removed);
		EXPECT_FALSE(_system.world().has_value());
	}

	TEST_F(PhysicsSceneTest, ZeroExtentBoxIsClamped) {

		_system.prepare();
		_box.extent = math::Vector3f32 { 0.F, 0.F, 0.F };
		auto batch = std::array<ptr<SceneComponent>, 1> { &_box };
		_system.add(_box.getMetaClass(), batch);

		const auto hit = _system.world()->rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		EXPECT_TRUE(_system.world()->alive(hit->body));
	}

	TEST_F(PhysicsSceneTest, SphereWithoutWorldCreatesNoBody) {

		auto& backend = _harness.physics().backend();

		_sphere.radius = math::Vector1f32 { 0.5F };
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);
		_system.update(engine::scene::SceneUpdateFlags {});
		_system.readback();
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		auto removed = std::array<ptr<const SceneComponent>, 1> { &_sphere };
		_system.remove(_sphere.getMetaClass(), removed);
		EXPECT_FALSE(_system.world().has_value());
	}

	TEST_F(PhysicsSceneTest, ZeroRadiusSphereIsClamped) {

		_system.prepare();
		_sphere.radius = math::Vector1f32 { 0.F };
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);

		const auto hit = _system.world()->rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		EXPECT_TRUE(_system.world()->alive(hit->body));
	}

	TEST_F(PhysicsSceneTest, ReadbackVisitsOnlyMovedBodies) {

		_system.prepare();
		addBox();
		addSphere(_sphere, 5.F, 10.F);

		// without an update the box body stays at the origin, so a write would move the component back there
		_box.setRelativeLocationAndRotator(math::Location { 9.F, 9.F, 9.F }, math::Rotator {});

		step();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 1u);
		EXPECT_LT(_sphere.getUniverseLocation().into().y, 10.F);
		EXPECT_EQ(_box.getUniverseLocation().into().y, 9.F);
	}

	TEST_F(PhysicsSceneTest, ReadbackVisitsNothingWhenAllRest) {

		_system.prepare();
		addBox();
		step();
		_system.readback();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 0u);
	}

	TEST_F(PhysicsSceneTest, ReadbackAfterRemoveIsSafe) {

		_system.prepare();
		addSphere(_sphere, 0.F, 10.F);
		step();

		auto removed = std::array<ptr<const SceneComponent>, 1> { &_sphere };
		_system.remove(_sphere.getMetaClass(), removed);
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 0u);
		EXPECT_EQ(_sphere.getUniverseLocation().into().y, 10.F);
	}

	TEST_F(PhysicsSceneTest, ReadbackAfterGrowthFindsEveryBody) {

		constexpr auto count = 100u;
		auto spheres = std::deque<SphereShapeCollisionComponent> {};

		_system.prepare();
		for (auto i = 0u; i < count; ++i) {
			auto& sphere = spheres.emplace_back(ComponentGuid {}, CachedActorPointer {}, nullptr);
			addSphere(sphere, 2.F * static_cast<float>(i), static_cast<float>(i));
		}

		auto removed = std::array<ptr<const SceneComponent>, 1> { &spheres.front() };
		_system.remove(_sphere.getMetaClass(), removed);
		_system.postprocess(engine::scene::ScenePostProcessFlags {});

		step();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, count - 1u);

		auto& world = _system.world().value();
		for (auto i = 1u; i < count; ++i) {
			const auto from = math::WorldPosition { math::dvec3 { 2.0 * i, 1.0 * i, -10.0 } };
			const auto hit = world.rayCast(from, math::fvec3 { 0.F, 0.F, 20.F });
			ASSERT_TRUE(hit.has_value()) << "sphere " << i;

			const auto position = world.transform(hit->body).first.asDouble();
			const auto location = spheres[i].getUniverseLocation().into();
			EXPECT_NEAR(location.x, position.x, 1e-3) << "sphere " << i;
			EXPECT_NEAR(location.y, position.y, 1e-3) << "sphere " << i;
			EXPECT_LT(location.y, static_cast<float>(i)) << "sphere " << i;
		}
	}

	TEST_F(PhysicsSceneTest, ReadbackAfterCleanupStartsEmpty) {

		auto other = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };

		_system.prepare();
		addSphere(_sphere, 0.F, 10.F);
		step();
		_system.cleanup();
		const auto first = _sphere.getUniverseLocation().into().y;

		_system.prepare();
		addSphere(other, 5.F, 10.F);
		step();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 1u);
		EXPECT_EQ(_sphere.getUniverseLocation().into().y, first);
		EXPECT_LT(other.getUniverseLocation().into().y, 10.F);
	}

	TEST_F(PhysicsSceneTest, ReadbackAfterRelocateWritesNewComponent) {

		_system.prepare();
		addSphere(_sphere, 0.F, 10.F);
		auto kept = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };
		addSphere(kept, 20.F, 10.F);
		step();

		auto moved = SphereShapeCollisionComponent { ::hg::move(_sphere) };
		auto entries = Vector<engine::acs::RelocationEntry> {};
		entries.emplace_back(
			reinterpret_cast<ptr<std::byte>>(&_sphere),
			reinterpret_cast<ptr<std::byte>>(&moved)
		);
		_system.relocate(engine::acs::RelocationTable { sizeof(SphereShapeCollisionComponent), ::hg::move(entries) });

		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 2u);
		EXPECT_LT(moved.getUniverseLocation().into().y, 10.F);
		EXPECT_LT(kept.getUniverseLocation().into().y, 10.F);

		// `moved` and `kept` die before the fixture tears down
		_system.cleanup();
	}

	TEST_F(PhysicsSceneTest, ReadbackSkipsABodyThatReusesAnUntrackedHandle) {

		_system.prepare();
		addSphere(_sphere, 0.F, 10.F);
		const auto from = math::WorldPosition { math::dvec3 { 0.0, 10.0, -10.0 } };
		const auto hit = _system.world()->rayCast(from, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		const auto tracked = hit->body;

		_system.cleanup();
		_system.prepare();

		auto& shapes = _harness.physics().backend().shapes();
		const auto shape = shapes.acquire(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.5F });
		const auto body = _system.world()->createBody(
			BodyDesc {
				.shape = shape,
				.motion = MotionType::eDynamic,
				.layer = ObjectLayer::eMoving,
				.tier = BodyTier::eFull,
				.position = math::WorldPosition { math::dvec3 { 3.0, 0.0, 0.0 } },
				.rotation = math::fquaternion { 0.F, 0.F, 0.F, 1.F }
			}
		);
		EXPECT_EQ(body, tracked);

		step();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 0u);
		EXPECT_EQ(_sphere.getUniverseLocation().into().y, 10.F);

		_system.world()->destroyBody(body);
		shapes.release(shape);
	}

	TEST_F(PhysicsSceneTest, SleepingChildKeepsItsPlace) {

		_system.prepare();
		addBox();
		addSphere(_sphere, 20.F, 500.F);
		addSphere(_child, 0.F, 3.F);
		const auto parent = bodyAt(20.F, 500.F);
		const auto child = bodyAt(0.F, 3.F);

		runUntilAsleep(child, parent);

		EXPECT_EQ(_system.readbackStats().visited, 2u);
		expectAtBody(_sphere, parent);
		expectAtBody(_child, child);
	}

	TEST_F(PhysicsSceneTest, SleepingGrandchildBelowStaticKeepsItsPlace) {

		_system.prepare();
		addBox();
		addSphere(_sphere, 20.F, 500.F);
		_middle.extent = math::Vector3f32 { 2.F, 2.F, 2.F };
		_middle.setRelativeLocationAndRotator(math::Location { -20.F, 0.F, 0.F }, math::Rotator {});
		auto batch = std::array<ptr<SceneComponent>, 1> { &_middle };
		_system.add(_middle.getMetaClass(), batch);
		addSphere(_grandchild, 0.F, 3.F);
		const auto parent = bodyAt(20.F, 500.F);
		const auto grandchild = bodyAt(0.F, 3.F);

		runUntilAsleep(grandchild, parent);

		EXPECT_EQ(_system.readbackStats().visited, 2u);
		expectAtBody(_grandchild, grandchild);
	}

	TEST_F(PhysicsSceneTest, NestedBodiesAreWrittenParentFirst) {

		_system.prepare();
		// the child's pose is stored relative to where its parent already is
		_sphere.setRelativeLocationAndRotator(math::Location { 20.F, 10.F, 0.F }, math::Rotator {});
		addSphere(_child, 0.F, 10.F);
		addSphere(_sphere, 20.F, 10.F);
		const auto child = bodyAt(0.F, 10.F);
		const auto parent = bodyAt(20.F, 10.F);

		for (auto i = 0u; i < 30u; ++i) {
			step();
		}
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 2u);
		expectAtBody(_sphere, parent);
		expectAtBody(_child, child);
	}

	TEST_F(PhysicsSceneTest, NestedChainIsWrittenParentFirst) {

		_system.prepare();
		// set top down; the rolled top puts its children below a rotated parent
		_sphere.setRelativeLocationAndRotator(math::Location { 20.F, 30.F, 0.F }, math::Rotator { 0.F, 0.F, 1.F });
		_child.setRelativeLocationAndRotator(math::Location { 10.F, 30.F, 0.F }, math::Rotator {});
		_greatChild.setRelativeLocationAndRotator(math::Location { 0.F, 30.F, 0.F }, math::Rotator {});

		const auto components = std::array<ptr<SphereShapeCollisionComponent>, 3> { &_greatChild, &_child, &_sphere };
		auto bodies = std::array<BodyHandle, 3> {};
		for (auto i = 0uz; i < components.size(); ++i) {

			components[i]->radius = math::Vector1f32 { 0.5F };
			auto batch = std::array<ptr<SceneComponent>, 1> { components[i] };
			_system.add(components[i]->getMetaClass(), batch);
			bodies[i] = bodyAt(components[i]->getUniverseLocation().into().x, components[i]->getUniverseLocation().into().y);

			// bodies of different age fall by different amounts, so a wrong write order shows
			for (auto j = 0u; j < 30u; ++j) {
				step();
			}
		}

		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 3u);
		for (auto i = 0uz; i < components.size(); ++i) {

			expectAtBody(*components[i], bodies[i]);

			const auto q = _system.world()->transform(bodies[i]).second._quat;
			const auto expected = math::Rotator { math::fquaternion { q.x, q.y, q.z, q.w } }.asRotationMatrix();
			const auto actual = components[i]->getUniverseRotator().asRotationMatrix();
			for (auto k = 0uz; k < expected.size(); ++k) {
				EXPECT_NEAR(actual[k], expected[k], 1e-3F);
			}
		}
	}

	TEST_F(PhysicsSceneTest, RestingNestedBodiesAreNotWritten) {

		_system.prepare();
		addBox();
		addSphere(_sphere, 0.6F, 1.6F);
		addSphere(_child, -0.6F, 1.6F);
		for (auto i = 0u; i < 480u; ++i) {
			step();
			_system.readback();
		}
		ASSERT_TRUE(_system.world()->movedBodies().empty());

		_child.setRelativeLocationAndRotator(math::Location { -0.6F, 100.F, 0.F }, math::Rotator {});
		step();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 0u);
		EXPECT_NEAR(_child.getUniverseLocation().into().y, 100.F, 1e-3F);
	}

	TEST_F(PhysicsSceneTest, ReadbackAfterRemovingANestedBody) {

		_system.prepare();
		addSphere(_sphere, 20.F, 10.F);
		addSphere(_child, 0.F, 10.F);
		const auto parent = bodyAt(20.F, 10.F);
		auto batch = std::array<ptr<const SceneComponent>, 1> { &_child };
		_system.remove(_child.getMetaClass(), batch);

		step();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 1u);
		expectAtBody(_sphere, parent);
	}

	TEST_F(PhysicsSceneTest, NestedBodyAfterParentRemovalIsReadBack) {

		_system.prepare();
		addSphere(_sphere, 20.F, 10.F);
		addSphere(_child, 0.F, 10.F);
		const auto child = bodyAt(0.F, 10.F);
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		// builds the nested list once with the parent in it
		_system.readback();
		_system.remove(_sphere.getMetaClass(), batch);

		step();
		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 1u);
		expectAtBody(_child, child);
	}

	TEST_F(PhysicsSceneTest, ReadbackAfterRelocateWritesNestedPair) {

		_system.prepare();
		_sphere.setRelativeLocationAndRotator(math::Location { 20.F, 10.F, 0.F }, math::Rotator {});
		addSphere(_child, 0.F, 10.F);
		addSphere(_sphere, 20.F, 10.F);
		const auto child = bodyAt(0.F, 10.F);
		const auto parent = bodyAt(20.F, 10.F);
		for (auto i = 0u; i < 30u; ++i) {
			step();
		}

		auto movedParent = SphereShapeCollisionComponent { ::hg::move(_sphere) };
		auto movedChild = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, &movedParent };
		auto entries = Vector<engine::acs::RelocationEntry> {};
		entries.emplace_back(
			reinterpret_cast<ptr<std::byte>>(&_sphere),
			reinterpret_cast<ptr<std::byte>>(&movedParent)
		);
		entries.emplace_back(
			reinterpret_cast<ptr<std::byte>>(&_child),
			reinterpret_cast<ptr<std::byte>>(&movedChild)
		);
		_system.relocate(engine::acs::RelocationTable { sizeof(SphereShapeCollisionComponent), ::hg::move(entries) });

		_system.readback();

		EXPECT_EQ(_system.readbackStats().visited, 2u);
		expectAtBody(movedParent, parent);
		expectAtBody(movedChild, child);

		// `movedParent` and `movedChild` die before the fixture tears down
		_system.cleanup();
	}

	// disabled: `update` writes the float pose back into the double world each frame, which keeps every body awake
	TEST_F(PhysicsSceneTest, DISABLED_RestingSpheresFallAsleep) {

		_system.prepare();
		// away from the origin and not exact in float, where a pose narrowed by readback differs from the body's
		_box.setRelativeLocationAndRotator(math::Location { 1000.1F, 0.F, 1000.1F }, math::Rotator {});
		addBox();

		auto spheres = std::deque<SphereShapeCollisionComponent> {};
		for (const auto x : { 999.5F, 1000.7F }) {
			auto& sphere = spheres.emplace_back(ComponentGuid {}, CachedActorPointer {}, nullptr);
			sphere.radius = math::Vector1f32 { 0.5F };
			sphere.setRelativeLocationAndRotator(math::Location { x, 1.6F, 1000.1F }, math::Rotator {});
			auto batch = std::array<ptr<SceneComponent>, 1> { &sphere };
			_system.add(sphere.getMetaClass(), batch);
		}

		for (auto i = 0u; i < 300u; ++i) {
			_system.update(engine::scene::SceneUpdateFlags {});
			_system.world()->step(1.F / 60.F, 1u);
			_system.readback();
		}

		for (const auto& sphere : spheres) {
			EXPECT_NEAR(sphere.getUniverseLocation().into().y, 1.5F, 0.05F);
		}
		EXPECT_TRUE(_system.world()->movedBodies().empty());

		// the components must outlive their models
		_system.cleanup();
	}

	TEST_F(PhysicsSceneTest, FallingAsleepStillWritesTheLastPose) {

		_system.prepare();
		addBox();
		addSphere(_sphere, 0.F, 1.6F);
		const auto body = bodyAt(0.F, 1.6F);

		// without a drain in between, the sphere is asleep and no longer active when readback first runs
		for (auto i = 0u; i < 480u; ++i) {
			step();
		}

		_sphere.setRelativeLocationAndRotator(math::Location { 0.F, 100.F, 0.F }, math::Rotator {});
		_system.readback();
		EXPECT_EQ(_system.readbackStats().visited, 1u);
		expectAtBody(_sphere, body);

		_sphere.setRelativeLocationAndRotator(math::Location { 0.F, 100.F, 0.F }, math::Rotator {});
		_system.readback();
		EXPECT_EQ(_system.readbackStats().visited, 0u);
		EXPECT_EQ(_sphere.getUniverseLocation().into().y, 100.F);
	}

	TEST_F(PhysicsSceneTest, DISABLED_ReadbackCost) {
		for (const auto active : { 0u, 100u, 1000u }) {
			measureReadback(active);
		}
	}

}
