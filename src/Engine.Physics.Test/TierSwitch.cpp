#include "pch.h"

/**/

import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;
import std;

using namespace hg::engine::physics;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto dt = 1.F / 60.F;

		[[nodiscard]] PhysicsWorldLimits tierLimits() {
			return PhysicsWorldLimits {
				.maxBodies = 2048u,
				.maxBodyPairs = 1u << 18u,
				.maxContactConstraints = 1u << 15u
			};
		}

		struct TierShapes {
			ShapeHandle box;
			ShapeHandle floor;
			ShapeHandle huge;
		};

		/** Runs `body_` with a started backend, a world at the pile limits and the shapes of the tier tests. */
		template <typename Fn_>
		void inWorld(Fn_&& body_) {
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto shapes = TierShapes {
						.box = backend.shapes().acquire(ShapeDesc {}),
						.floor = backend.shapes().acquire(
							ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 50.F, 0.5F, 50.F }, .radius = 0.F }
						),
						.huge = backend.shapes().acquire(
							ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 200.F, 200.F, 200.F }, .radius = 0.F }
						)
					};

					{
						auto world = backend.makeWorld(PhysicsWorldDesc { .limits = tierLimits() });
						body_(*world, shapes);
					}

					backend.shapes().release(shapes.box);
					backend.shapes().release(shapes.floor);
					backend.shapes().release(shapes.huge);
					backend.destroy();
				}
			);
		}

		[[nodiscard]] BodyHandle makeFloor(ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
			return world_.createBody(
				BodyDesc {
					.shape = shapes_.floor,
					.motion = MotionType::eStatic,
					.layer = ObjectLayer::eStatic,
					.position = math::WorldPosition {} + math::dvec3 { 0.0, -0.5, 0.0 }
				}
			);
		}

		[[nodiscard]] BodyHandle makeSwitchBox(
			ref<PhysicsWorld> world_,
			ref<const TierShapes> shapes_,
			ref<const math::dvec3> at_,
			const bool events_
		) {
			return world_.createBody(
				BodyDesc {
					.shape = shapes_.box,
					.motion = MotionType::eDynamic,
					.layer = ObjectLayer::eMoving,
					.tier = BodyTier::eFull,
					.position = math::WorldPosition {} + at_,
					.contactEvents = events_,
					.allowTierSwitch = true
				}
			);
		}

		[[nodiscard]] Vector<BodyHandle> everyBody(ref<const PhysicsWorld> world_, ref<const TierShapes> shapes_) {
			auto found = Vector<BodyHandle> {};
			world_.overlap(shapes_.huge, math::WorldPosition {}, math::fquaternion::make_identity(), found);
			std::ranges::sort(found);
			return found;
		}

		[[nodiscard]] double heightOf(ref<const PhysicsWorld> world_, const BodyHandle body_) {
			return world_.transform(body_).first.asDouble().y;
		}

		void stepOnce(ref<PhysicsWorld> world_) {
			world_.step(dt, 1u);
		}

		using PairKey = std::pair<BodyHandle, BodyHandle>;

		struct PairHash {
			[[nodiscard]] std::size_t operator()(ref<const PairKey> key_) const noexcept {
				return std::hash<u64> {}(key_.first.bits) * 31uz + std::hash<u64> {}(key_.second.bits);
			}
		};

		[[nodiscard]] PairKey keyOf(ref<const ContactRecord> record_) {
			return record_.a < record_.b ? PairKey { record_.a, record_.b } : PairKey { record_.b, record_.a };
		}
	}

	TEST(TierSwitch, HandleSurvivesEverySwitch) {
		inWorld(
			[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
				const auto floor = makeFloor(world_, shapes_);
				auto boxes = Vector<BodyHandle> {};
				for (auto i = 0; i < 6; ++i) {
					boxes.push_back(makeSwitchBox(world_, shapes_, math::dvec3 { static_cast<double>(i) * 4.0 - 10.0, 3.0, 0.0 }, false));
				}
				// Several bodies thaw in one boundary next to bodies that stayed in the world.
				const auto walkers = std::array { boxes[0], boxes[2], boxes[4] };
				const auto stayers = std::array { boxes[1], boxes[3], boxes[5] };

				stepOnce(world_);
				const auto all = everyBody(world_, shapes_);
				ASSERT_EQ(all.size(), 7uz);

				constexpr std::array sequence {
					BodyTier::eProxy, BodyTier::eFrozen, BodyTier::eFull, BodyTier::eFrozen, BodyTier::eProxy, BodyTier::eFull
				};

				for (const auto next : sequence) {
					for (const auto body : walkers) {
						world_.requestTier(body, next);
						// A queued request is not applied before the boundary.
						EXPECT_NE(world_.tier(body), next);
					}
					stepOnce(world_);

					for (const auto body : walkers) {
						EXPECT_TRUE(world_.alive(body));
						EXPECT_EQ(world_.tier(body), next);
					}
					for (const auto body : stayers) {
						EXPECT_TRUE(world_.alive(body));
						EXPECT_EQ(world_.tier(body), BodyTier::eFull);
					}

					// The same handles come back from the broad phase; a frozen body is outside of it.
					const auto found = everyBody(world_, shapes_);
					auto expected = Vector<BodyHandle> { floor };
					expected.insert(expected.end(), stayers.begin(), stayers.end());
					if (next != BodyTier::eFrozen) {
						expected.insert(expected.end(), walkers.begin(), walkers.end());
					}
					std::ranges::sort(expected);
					EXPECT_EQ(found, expected);
				}

				for (auto i = 0uz; i < boxes.size(); ++i) {
					EXPECT_NEAR(world_.transform(boxes[i]).first.asDouble().x, static_cast<double>(i) * 4.0 - 10.0, 1e-3);
				}
			}
		);
	}

	TEST(TierSwitch, StaticBodyFreezesAndThawsWithoutWaking) {
		inWorld(
			[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
				const auto wall = world_.createBody(
					BodyDesc {
						.shape = shapes_.box,
						.motion = MotionType::eStatic,
						.layer = ObjectLayer::eStatic,
						.tier = BodyTier::eFull,
						.position = math::WorldPosition {} + math::dvec3 { 0.0, 5.0, 0.0 },
						.allowTierSwitch = true
					}
				);

				for (const auto next : std::array { BodyTier::eFrozen, BodyTier::eFull }) {
					world_.requestTier(wall, next);
					stepOnce(world_);
					EXPECT_EQ(world_.tier(wall), next);
				}
				EXPECT_NEAR(heightOf(world_, wall), 5.0, 1e-4);
			}
		);
	}

	TEST(TierSwitch, RequestTierWithoutAllowSwitchAsserts) {

		GTEST_FLAG_SET(death_test_style, "threadsafe");

		EXPECT_DEATH(
			inWorld(
				[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
					world_.requestTier(makeFloor(world_, shapes_), BodyTier::eFrozen);
				}
			),
			""
		);
	}

	TEST(TierSwitch, EventsResolveAcrossSwitch) {
		inWorld(
			[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
				const auto floor = makeFloor(world_, shapes_);
				const auto movers = std::array {
					makeSwitchBox(world_, shapes_, math::dvec3 { -6.0, 0.6, 0.0 }, true),
					makeSwitchBox(world_, shapes_, math::dvec3 { 0.0, 0.6, 0.0 }, true),
					makeSwitchBox(world_, shapes_, math::dvec3 { 6.0, 0.6, 0.0 }, true)
				};
				const auto stayer = makeSwitchBox(world_, shapes_, math::dvec3 { 12.0, 0.6, 0.0 }, true);
				const auto silent = makeSwitchBox(world_, shapes_, math::dvec3 { -12.0, 0.6, 0.0 }, false);

				auto live = DenseSet<PairKey, PairHash> {};
				auto removedOf = DenseMap<u64, u32> {};
				auto addedOf = DenseMap<u64, u32> {};

				// Strict replay: an eAdded of a live pair or an eRemoved of an absent pair is a leak.
				const auto drain = [&]() {
					auto events = PhysicsEvents {};
					world_.drainEvents(events);
					EXPECT_EQ(events.overflowCount, 0u);
					for (const auto& record : events.records) {
						EXPECT_NE(record.a, silent);
						EXPECT_NE(record.b, silent);
						const auto key = keyOf(record);
						if (record.kind == ContactKind::eAdded) {
							EXPECT_TRUE(live.insert(key).second) << "eAdded of a live pair";
							++addedOf[(record.a == floor ? record.b : record.a).bits];

						} else {
							EXPECT_EQ(live.erase(key), 1uz) << "eRemoved of an absent pair";
							++removedOf[(record.a == floor ? record.b : record.a).bits];
						}
					}
				};

				for (auto i = 0; i < 12; ++i) {
					stepOnce(world_);
					drain();
				}
				for (const auto body : movers) {
					ASSERT_TRUE(live.contains(PairKey { std::min(body, floor), std::max(body, floor) }));
				}

				for (const auto body : movers) {
					world_.requestTier(body, BodyTier::eFrozen);
				}
				world_.requestTier(silent, BodyTier::eFrozen);
				stepOnce(world_);
				drain();
				for (const auto body : movers) {
					EXPECT_EQ(removedOf[body.bits], 1u) << "a frozen body ends its pairs";
					EXPECT_FALSE(live.contains(PairKey { std::min(body, floor), std::max(body, floor) }));
				}

				for (auto i = 0; i < 5; ++i) {
					stepOnce(world_);
					drain();
				}

				// One boundary thaws all of them, next to the stayer.
				const auto addedBefore = addedOf;
				for (const auto body : movers) {
					world_.requestTier(body, BodyTier::eFull);
				}
				world_.requestTier(silent, BodyTier::eFull);
				for (auto i = 0; i < 12; ++i) {
					stepOnce(world_);
					drain();
				}

				for (const auto body : movers) {
					EXPECT_GT(addedOf[body.bits], addedBefore.contains(body.bits) ? addedBefore.at(body.bits) : 0u)
						<< "a thawed body reports eAdded again";
					EXPECT_TRUE(live.contains(PairKey { std::min(body, floor), std::max(body, floor) }));
				}
				EXPECT_EQ(removedOf[stayer.bits], 0u);
				EXPECT_TRUE(live.contains(PairKey { std::min(stayer, floor), std::max(stayer, floor) }));
				EXPECT_EQ(addedOf[silent.bits], 0u);
				EXPECT_EQ(removedOf[silent.bits], 0u);
			}
		);
	}

	TEST(TierSwitch, ProxyToFullKeepsVelocity) {
		inWorld(
			[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
				const auto body = makeSwitchBox(world_, shapes_, math::dvec3 { 0.0, 200.0, 0.0 }, false);

				auto last = heightOf(world_, body);
				const auto delta = [&]() {
					stepOnce(world_);
					const auto now = heightOf(world_, body);
					const auto d = now - last;
					last = now;
					return d;
				};

				auto speed = 0.0;
				for (auto i = 0; i < 20; ++i) {
					speed = delta();
				}
				ASSERT_LT(speed, -0.05);

				world_.requestTier(body, BodyTier::eProxy);
				auto proxy = 0.0;
				for (auto i = 0; i < 5; ++i) {
					proxy = delta();
				}
				// Kinematic keeps the velocity: no gravity, so the delta stays.
				EXPECT_NEAR(proxy, speed, 2e-3);

				world_.requestTier(body, BodyTier::eFull);
				const auto resumed = delta();
				// Dynamic again with the last velocity: it keeps falling at least that fast, a reset would start near zero.
				EXPECT_LE(resumed, proxy + 1e-4);
				EXPECT_GT(std::abs(resumed), std::abs(proxy) * 0.9);
			}
		);
	}

	TEST(TierSwitch, MotionCeilingHolds) {
		inWorld(
			[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
				const auto kinematic = world_.createBody(
					BodyDesc {
						.shape = shapes_.box,
						.motion = MotionType::eKinematic,
						.layer = ObjectLayer::eMoving,
						.tier = BodyTier::eProxy,
						.position = math::WorldPosition {} + math::dvec3 { 0.0, 10.0, 0.0 },
						.allowTierSwitch = true
					}
				);
				const auto fixed = world_.createBody(
					BodyDesc {
						.shape = shapes_.box,
						.motion = MotionType::eStatic,
						.layer = ObjectLayer::eStatic,
						.tier = BodyTier::eProxy,
						.position = math::WorldPosition {} + math::dvec3 { 20.0, 0.0, 0.0 },
						.allowTierSwitch = true
					}
				);
				const auto faller = makeSwitchBox(world_, shapes_, math::dvec3 { 20.0, 3.0, 0.0 }, false);

				world_.requestTier(kinematic, BodyTier::eFull);
				world_.requestTier(fixed, BodyTier::eFull);
				for (auto i = 0; i < 90; ++i) {
					stepOnce(world_);
				}

				EXPECT_EQ(world_.tier(kinematic), BodyTier::eFull);
				EXPECT_NEAR(heightOf(world_, kinematic), 10.0, 1e-4);
				EXPECT_NEAR(heightOf(world_, fixed), 0.0, 1e-4);
				EXPECT_EQ(world_.tier(fixed), BodyTier::eFull);
				// The dynamic box lands on the static one and stays above it.
				EXPECT_GT(heightOf(world_, faller), 0.9);
			}
		);
	}

	TEST(TierSwitch, MixedFreezeThawAtLimits) {
		inWorld(
			[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
				const auto limit = tierLimits().maxBodies;
				std::ignore = makeFloor(world_, shapes_);

				auto boxes = Vector<BodyHandle> {};
				for (auto i = 0u; i + 1u < limit; ++i) {
					const auto x = static_cast<double>(i % 46u) * 2.0 - 45.0;
					const auto z = static_cast<double>(i / 46u) * 2.0 - 45.0;
					boxes.push_back(makeSwitchBox(world_, shapes_, math::dvec3 { x, 0.6, z }, false));
				}
				stepOnce(world_);

				// Odd boxes start frozen; every boundary swaps the halves, so thaw and freeze share one add.
				for (auto i = 1uz; i < boxes.size(); i += 2uz) {
					world_.requestTier(boxes[i], BodyTier::eFrozen);
				}
				stepOnce(world_);

				auto frozenParity = 1uz;
				for (auto boundary = 0; boundary < 10; ++boundary) {
					for (auto i = 0uz; i < boxes.size(); ++i) {
						world_.requestTier(boxes[i], i % 2uz == frozenParity ? BodyTier::eFull : BodyTier::eFrozen);
					}
					stepOnce(world_);
					frozenParity = 1uz - frozenParity;
				}

				// The parity flips after each boundary, so it names the half frozen by the last one.
				const auto frozen = frozenParity;
				auto thawed = 0uz;
				for (auto i = 0uz; i < boxes.size(); ++i) {
					ASSERT_TRUE(world_.alive(boxes[i]));
					const auto expected = i % 2uz == frozen ? BodyTier::eFrozen : BodyTier::eFull;
					EXPECT_EQ(world_.tier(boxes[i]), expected);
					thawed += expected == BodyTier::eFull ? 1uz : 0uz;
				}
				EXPECT_EQ(everyBody(world_, shapes_).size(), thawed + 1uz);
			}
		);
	}

	TEST(TierSwitch, MassFreezeThawAtLimits) {
		inWorld(
			[](ref<PhysicsWorld> world_, ref<const TierShapes> shapes_) {
				const auto limit = tierLimits().maxBodies;
				std::ignore = makeFloor(world_, shapes_);

				auto boxes = Vector<BodyHandle> {};
				for (auto i = 0u; i + 1u < limit; ++i) {
					const auto x = static_cast<double>(i % 46u) * 2.0 - 45.0;
					const auto z = static_cast<double>(i / 46u) * 2.0 - 45.0;
					boxes.push_back(makeSwitchBox(world_, shapes_, math::dvec3 { x, 0.6, z }, false));
				}
				ASSERT_EQ(everyBody(world_, shapes_).size(), static_cast<std::size_t>(limit));

				for (auto i = 0; i < 3; ++i) {
					stepOnce(world_);
				}

				for (const auto body : boxes) {
					world_.requestTier(body, BodyTier::eFrozen);
				}
				stepOnce(world_);
				EXPECT_EQ(everyBody(world_, shapes_).size(), 1uz);

				for (const auto body : boxes) {
					world_.requestTier(body, BodyTier::eFull);
				}
				stepOnce(world_);
				stepOnce(world_);
				EXPECT_EQ(everyBody(world_, shapes_).size(), static_cast<std::size_t>(limit));
			}
		);
	}
}
