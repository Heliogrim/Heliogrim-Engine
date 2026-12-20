#include "pch.h"

/**/

#include "PileScene.hpp"
#include "../Engine.Physics.Jolt/PhysicsTempAllocator.hpp"

/**/

import Engine.Common;
import Engine.Logging;
import Engine.Physics;
import Engine.Physics.Jolt;
import std;

using namespace hg::engine::physics;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto referenceThreads = 2u;

		[[nodiscard]] constexpr PhysicsWorldLimits pileLimits(const u32 bodies_, const u32 contacts_) noexcept {
			return PhysicsWorldLimits { .maxBodies = bodies_ + 16u, .maxBodyPairs = 1u << 18u, .maxContactConstraints = contacts_ };
		}

		struct PileRun {
			u64 hash;
			u64 overflow;
		};

		/** Steps a pile on the thread-pool reference with the given block; the temp allocator of PileWorld stays unused. */
		[[nodiscard]] PileRun runPile(const u32 bodies_, const u64 blockBytes_, const u32 steps_, ref<const PhysicsWorldLimits> limits_) {

			EXPECT_LE(bodies_ + 16u, limits_.maxBodies);
			auto world = PileWorld { limits_.maxBodies, referenceThreads, limits_.maxBodyPairs, limits_.maxContactConstraints };
			auto scene = PileScene::build(world.system, bodies_, false);
			auto allocator = PhysicsTempAllocator { blockBytes_ };

			for (auto step = 0u; step < steps_; ++step) {
				allocator.beginStep();
				EXPECT_EQ(world.system.Update(1.F / 60.F, 1, &allocator, world.jobs), JPH::EPhysicsUpdateError::None);
				allocator.endStep();
			}

			return PileRun { hashBodies(world.system, scene.bodies), allocator.overflowCount() };
		}
	}

	/* Jolt's factory is process-global: every test that touches Jolt holds one live backend. */
	class PhysicsTempAllocatorTest :
		public ::testing::Test {
	private:
		PhysicsBackend _backend;

	public:
		void SetUp() override {
			Logger::setup();
			_backend.setup();
		}

		void TearDown() override {
			_backend.destroy();
			Logger::destroy();
		}
	};

	/* Catches a fallback that aborts, loses a block, or changes the simulation result. */
	TEST_F(PhysicsTempAllocatorTest, UndersizedBlockFallsBackAndReports) {

		const auto small = runPile(1024u, 64u * 1024u, 30u, pileLimits(1024u, 1u << 17u));
		const auto large = runPile(1024u, 128u * 1024u * 1024u, 30u, pileLimits(1024u, 1u << 17u));

		EXPECT_GT(small.overflow, 0u);
		EXPECT_EQ(large.overflow, 0u);
		EXPECT_EQ(small.hash, large.hash);
	}

	/* Catches a block formula that is too small for the contact buffer of the 4,096 body pile, at two contact limits. */
	TEST_F(PhysicsTempAllocatorTest, SizedBlockNeverFallsBack) {

		for (const auto contacts : { 1u << 17u, 1u << 16u }) {
			const auto limits = pileLimits(4096u, contacts);
			EXPECT_EQ(runPile(4096u, limits.tempBlockBytes(), 30u, limits).overflow, 0u) << contacts;
		}
	}

	/* Catches a missing or undersized contact term, and a default floor that drifts from 10 MiB. */
	TEST(PhysicsWorldLimits, BlockFromPileCalibration) {

		EXPECT_GE(pileLimits(4096u, 1u << 17u).tempBlockBytes(), 113'995'984ull);
		EXPECT_EQ(PhysicsWorldLimits {}.tempBlockBytes(), 10uLL * 1024uLL * 1024uLL);
		EXPECT_GE(PhysicsWorldLimits { .maxBodies = 1u }.tempBlockBytes(), 10ull * 1024ull * 1024ull);
	}
}
