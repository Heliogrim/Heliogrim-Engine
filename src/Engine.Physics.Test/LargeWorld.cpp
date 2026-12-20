#include "pch.h"

/**/

import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;

using namespace hg::engine::physics;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto gridSide = 8u;
		constexpr auto gridSpacing = 2.0;
		constexpr auto boxHalf = 0.5;
		constexpr auto dropHeight = 2.0;
		constexpr auto steps = 600u;
		constexpr auto penetrationLimit = 0.03;

		struct SceneResult {
			u64 hash = 0uLL;
			double lowestCentre = 0.0;
			double highestCentre = 0.0;
			double maxPenetration = 0.0;
			double minUpright = 1.0;
		};

		/**
		 * Floor with its top at the local origin `base_` plus 64 dynamic boxes dropped on it, 600 steps, in a world at `origin_`.
		 * The seam carries no penetration depth: it is derived from the box centre height against the resting height (box half extent).
		 */
		[[nodiscard]] SceneResult runScene(ref<const math::WorldPosition> origin_, ref<const math::WorldPosition> base_) {

			auto result = SceneResult {};
			SchedulerModule::structuredRuntimeTest(
				8u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto boxShape = backend.shapes().acquire(
						ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 0.5F, 0.5F, 0.5F }, .radius = 0.F }
					);
					const auto floorShape = backend.shapes().acquire(
						ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 50.F, 0.5F, 50.F }, .radius = 0.F }
					);

					{
						auto world = backend.makeWorld(PhysicsWorldDesc { .origin = origin_ });

						std::ignore = world->createBody(
							BodyDesc {
								.shape = floorShape,
								.motion = MotionType::eStatic,
								.layer = ObjectLayer::eStatic,
								.position = base_ + math::dvec3 { 0.0, -0.5, 0.0 }
							}
						);

						auto boxes = Vector<BodyHandle> {};
						for (auto idx = 0u; idx < gridSide * gridSide; ++idx) {
							const auto x = (static_cast<double>(idx % gridSide) - 0.5 * gridSide) * gridSpacing;
							const auto z = (static_cast<double>(idx / gridSide) - 0.5 * gridSide) * gridSpacing;
							boxes.push_back(
								world->createBody(
									BodyDesc {
										.shape = boxShape,
										.motion = MotionType::eDynamic,
										.layer = ObjectLayer::eMoving,
										.tier = BodyTier::eFull,
										.position = base_ + math::dvec3 { x, dropHeight, z }
									}
								)
							);
						}

						for (auto step = 0u; step < steps; ++step) {
							world->step(1.F / 60.F, 1u);
						}

						auto values = Vector<double> {};
						result.lowestCentre = std::numeric_limits<double>::max();
						result.highestCentre = std::numeric_limits<double>::lowest();

						for (const auto box : boxes) {
							const auto [position, rotation] = world->transform(box);
							const auto local = position - base_;
							values.push_back(local.x);
							values.push_back(local.y);
							values.push_back(local.z);

							result.lowestCentre = std::min(result.lowestCentre, local.y);
							result.highestCentre = std::max(result.highestCentre, local.y);
							result.minUpright = std::min(result.minUpright, std::abs(static_cast<double>(rotation._quat.w)));
							result.maxPenetration = std::max(result.maxPenetration, boxHalf - local.y);
						}

						result.hash = hash::fnv1a(
							string_view { reinterpret_cast<ptr<const char>>(values.data()), values.size() * sizeof(double) }
						);
					}

					backend.shapes().release(boxShape);
					backend.shapes().release(floorShape);
					backend.destroy();
				}
			);
			return result;
		}

		void expectClean(ref<const SceneResult> result_) {
			// Tier eFull is what makes the boxes fall at all.
			EXPECT_LT(result_.highestCentre, dropHeight - 0.5);
			EXPECT_GT(result_.lowestCentre, 0.0);
			EXPECT_LT(result_.maxPenetration, penetrationLimit);
			// The derived penetration assumes every box rests flat.
			EXPECT_GT(result_.minUpright, 0.999);
		}
	}

	TEST(LargeWorld, BodyAt100KmSimulatesCleanly) {

		if (not PhysicsBackend::doublePrecision()) {
			GTEST_SKIP() << "needs a double precision build";
		}

		const auto origin = math::WorldPosition {};
		const auto base = math::WorldPosition { math::dvec3 { 100000.0, 100000.0, 0.0 } };

		const auto first = runScene(origin, base);
		expectClean(first);

		const auto second = runScene(origin, base);
		EXPECT_EQ(first.hash, second.hash);
	}

	TEST(LargeWorld, FarOriginInFloat) {

		const auto origin = math::WorldPosition { math::dvec3 { 100000.0, 100000.0, 0.0 } };

		const auto first = runScene(origin, origin);
		expectClean(first);

		const auto second = runScene(origin, origin);
		EXPECT_EQ(first.hash, second.hash);
	}
}
