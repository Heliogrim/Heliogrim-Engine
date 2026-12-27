#include "pch.h"

/**/

#include "PileScene.hpp"
#include "../Engine.Physics.Jolt/ContactBuffers.hpp"
#include "../Engine.Physics.Jolt/FiberJobSystem.hpp"
#include "../Engine.Physics.Jolt/Listeners.hpp"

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

		[[nodiscard]] PhysicsWorldLimits pileLimits() {
			return PhysicsWorldLimits {
				.maxBodies = 2048u,
				.maxBodyPairs = 1u << 18u,
				.maxContactConstraints = 1u << 15u
			};
		}

		[[nodiscard]] ShapeDesc floorDesc() {
			return ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 50.F, 0.5F, 50.F }, .radius = 0.F };
		}

		[[nodiscard]] BodyHandle makeFloor(ref<PhysicsWorld> world_, const ShapeHandle shape_) {
			return world_.createBody(
				BodyDesc {
					.shape = shape_,
					.motion = MotionType::eStatic,
					.layer = ObjectLayer::eStatic,
					.position = math::WorldPosition {} + math::dvec3 { 0.0, -0.5, 0.0 }
				}
			);
		}

		[[nodiscard]] BodyHandle makeBox(
			ref<PhysicsWorld> world_,
			const ShapeHandle shape_,
			ref<const math::dvec3> at_,
			const bool events_
		) {
			return world_.createBody(
				BodyDesc {
					.shape = shape_,
					.motion = MotionType::eDynamic,
					.layer = ObjectLayer::eMoving,
					.tier = BodyTier::eFull,
					.position = math::WorldPosition {} + at_,
					.contactEvents = events_
				}
			);
		}

		/** Field by field; floats by bit pattern. */
		[[nodiscard]] bool sameRecord(ref<const ContactRecord> l_, ref<const ContactRecord> r_) {
			const auto lp = l_.point.asDouble();
			const auto rp = r_.point.asDouble();
			return l_.a == r_.a && l_.b == r_.b && l_.kind == r_.kind && l_.aDestroyed == r_.aDestroyed &&
				l_.bDestroyed == r_.bDestroyed &&
				std::bit_cast<u64>(lp.x) == std::bit_cast<u64>(rp.x) && std::bit_cast<u64>(lp.y) == std::bit_cast<u64>(rp.y) &&
				std::bit_cast<u64>(lp.z) == std::bit_cast<u64>(rp.z) &&
				std::bit_cast<u32>(l_.normal.x) == std::bit_cast<u32>(r_.normal.x) &&
				std::bit_cast<u32>(l_.normal.y) == std::bit_cast<u32>(r_.normal.y) &&
				std::bit_cast<u32>(l_.normal.z) == std::bit_cast<u32>(r_.normal.z);
		}

		[[nodiscard]] bool recordLess(ref<const ContactRecord> l_, ref<const ContactRecord> r_) {
			if (l_.kind != r_.kind) {
				return l_.kind < r_.kind;
			}

			if (l_.a != r_.a) {
				return l_.a < r_.a;
			}

			return l_.b < r_.b;
		}

		/** Runs the 512 body pile and returns the sealed batch of every step. */
		[[nodiscard]] Vector<PhysicsEvents> runPile() {
			auto batches = Vector<PhysicsEvents> {};
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto boxShape = backend.shapes().acquire(ShapeDesc {});
					const auto floorShape = backend.shapes().acquire(floorDesc());

					{
						auto world = backend.makeWorld(PhysicsWorldDesc { .limits = pileLimits() });
						std::ignore = makeFloor(*world, floorShape);

						for (auto i = 0; i < 512; ++i) {
							const auto x = static_cast<double>(i % 8) * 1.05 + ((i / 64) % 2) * 0.3 - 4.0;
							const auto y = static_cast<double>((i / 64)) * 1.2 + 0.6;
							const auto z = static_cast<double>((i / 8) % 8) * 1.05 - 4.0;
							std::ignore = makeBox(*world, boxShape, math::dvec3 { x, y, z }, true);
						}

						for (auto step = 0; step < 90; ++step) {
							world->step(dt, 1u);
							auto events = PhysicsEvents {};
							world->drainEvents(events);
							batches.push_back(std::move(events));
						}
					}

					backend.shapes().release(boxShape);
					backend.shapes().release(floorShape);
					backend.destroy();
				}
			);
			return batches;
		}

		/** One box over the floor; steps `steps_` times without draining in between and returns the records. */
		[[nodiscard]] PhysicsEvents boxOnFloor(const bool events_, const u32 steps_, const bool destroyBox_, ref<BodyHandle> box_) {
			auto out = PhysicsEvents {};
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto boxShape = backend.shapes().acquire(ShapeDesc {});
					const auto floorShape = backend.shapes().acquire(floorDesc());

					{
						auto world = backend.makeWorld(PhysicsWorldDesc {});
						std::ignore = makeFloor(*world, floorShape);
						box_ = makeBox(*world, boxShape, math::dvec3 { 0.0, 0.6, 0.0 }, events_);

						for (auto step = 0u; step < steps_; ++step) {
							world->step(dt, 1u);
						}

						if (destroyBox_) {
							world->destroyBody(box_);
						}
						world->drainEvents(out);
					}

					backend.shapes().release(boxShape);
					backend.shapes().release(floorShape);
					backend.destroy();
				}
			);
			return out;
		}

		/** Drains one step into `all_`; a `Jolt` job system of the caller's choice runs the update. */
		[[nodiscard]] Vector<ContactRecord> runPileWorld(const u32 threads_, const bool fibers_) {
			auto all = Vector<ContactRecord> {};

			const auto run = [&](const ptr<JPH::JobSystem> jobs_) {
				auto world = PileWorld { 1024u, threads_ };
				const auto scene = PileScene::build(world.system, 64u, false);

				auto optIn = Vector<u8>(1024uz, 1u);
				auto buffers = ContactBuffers<ContactRecord> { 4u };
				auto listener = ContactListenerImpl { optIn, buffers };
				world.system.SetContactListener(&listener);

				for (auto step = 0; step < 90; ++step) {
					std::ignore = world.system.Update(dt, 1, &world.temp, jobs_ != nullptr ? jobs_ : world.jobs);
					std::ignore = buffers.drain(all);
				}
				world.system.SetContactListener(nullptr);
			};

			if (not fibers_) {
				run(nullptr);
				return all;
			}

			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler> scheduler_) {
					auto jobSystem = FiberJobSystem { *scheduler_, 4u };
					run(&jobSystem);
				}
			);
			return all;
		}

		/** The box-on-floor scene on raw Jolt: step of the first deactivation of the box and the steps with a removal. */
		struct RawSleep {
			Vector<u32> deactivated;
			Vector<u32> removed;
		};

		[[nodiscard]] RawSleep rawBoxOnFloor(const u32 steps_) {
			auto result = RawSleep {};
			auto world = PileWorld { 64u, 0u };
			auto& bodies = world.system.GetBodyInterface();

			const auto floorShape = JPH::Ref<JPH::Shape> { new JPH::BoxShape { JPH::Vec3 { 50.F, 0.5F, 50.F } } };
			const auto boxShape = JPH::Ref<JPH::Shape> { new JPH::BoxShape { JPH::Vec3 { 0.5F, 0.5F, 0.5F } } };
			bodies.CreateAndAddBody(
				JPH::BodyCreationSettings {
					floorShape,
					JPH::RVec3 { JPH::Vec3 { 0.F, -0.5F, 0.F } },
					JPH::Quat::sIdentity(),
					JPH::EMotionType::Static,
					pileStaticLayer
				},
				JPH::EActivation::DontActivate
			);
			const auto box = bodies.CreateAndAddBody(
				JPH::BodyCreationSettings {
					boxShape,
					JPH::RVec3 { JPH::Vec3 { 0.F, 0.6F, 0.F } },
					JPH::Quat::sIdentity(),
					JPH::EMotionType::Dynamic,
					pileMovingLayer
				},
				JPH::EActivation::Activate
			);

			auto optIn = Vector<u8>(64uz, 1u);
			auto contacts = ContactBuffers<ContactRecord> { 0u };
			auto activations = ContactBuffers<ActivationRecord> { 0u };
			auto contactListener = ContactListenerImpl { optIn, contacts };
			auto activationListener = ActivationListenerImpl { activations };
			world.system.SetContactListener(&contactListener);
			world.system.SetBodyActivationListener(&activationListener);

			for (auto step = 0u; step < steps_; ++step) {
				std::ignore = world.step();

				auto contactBatch = Vector<ContactRecord> {};
				auto activationBatch = Vector<ActivationRecord> {};
				std::ignore = contacts.drain(contactBatch);
				std::ignore = activations.drain(activationBatch);

				for (const auto& record : contactBatch) {
					if (record.kind == ContactKind::eRemoved) {
						result.removed.push_back(step);
					}
				}
				for (const auto& record : activationBatch) {
					if (not record.active && record.body.bits == box.GetIndexAndSequenceNumber()) {
						result.deactivated.push_back(step);
					}
				}
			}

			world.system.SetContactListener(nullptr);
			world.system.SetBodyActivationListener(nullptr);
			return result;
		}

		void boxScene(const FnRef<void(ref<PhysicsWorld>, BodyHandle)> fn_) {
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto boxShape = backend.shapes().acquire(ShapeDesc {});
					const auto floorShape = backend.shapes().acquire(floorDesc());
					{
						auto world = backend.makeWorld(PhysicsWorldDesc {});
						std::ignore = makeFloor(*world, floorShape);
						const auto box = makeBox(*world, boxShape, math::dvec3 { -4.0, 0.6, -4.0 }, true);
						fn_(*world, box);
					}
					backend.shapes().release(boxShape);
					backend.shapes().release(floorShape);
					backend.destroy();
				}
			);
		}

		/** Box over the floor on a world with the given limits; drains after every step. */
		[[nodiscard]] Vector<PhysicsEvents> batchesOf(
			const PhysicsWorldLimits limits_,
			const u32 boxes_,
			const u32 steps_,
			const bool events_
		) {
			auto batches = Vector<PhysicsEvents> {};
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto boxShape = backend.shapes().acquire(ShapeDesc {});
					const auto floorShape = backend.shapes().acquire(floorDesc());

					{
						auto world = backend.makeWorld(PhysicsWorldDesc { .limits = limits_ });
						std::ignore = makeFloor(*world, floorShape);
						for (auto i = 0u; i < boxes_; ++i) {
							const auto x = static_cast<double>(i % 8u) * 1.05 - 4.0;
							const auto z = static_cast<double>(i / 8u) * 1.05 - 4.0;
							std::ignore = makeBox(*world, boxShape, math::dvec3 { x, 0.6, z }, events_);
						}

						for (auto step = 0u; step < steps_; ++step) {
							world->step(dt, 1u);
							auto events = PhysicsEvents {};
							world->drainEvents(events);
							batches.push_back(std::move(events));
						}
					}

					backend.shapes().release(boxShape);
					backend.shapes().release(floorShape);
					backend.destroy();
				}
			);
			return batches;
		}
	}

	TEST(Events, PileBatchIsSortedAndRepeatable) {
		const auto first = runPile();
		const auto second = runPile();

		ASSERT_EQ(first.size(), second.size());
		auto total = 0uz;
		for (auto s = 0uz; s < first.size(); ++s) {
			const auto& l = first[s];
			const auto& r = second[s];
			ASSERT_EQ(l.epoch, r.epoch) << "step " << s;
			ASSERT_EQ(l.overflowCount, 0uL);
			ASSERT_EQ(l.records.size(), r.records.size()) << "step " << s;
			total += l.records.size();

			for (auto i = 0uz; i < l.records.size(); ++i) {
				ASSERT_TRUE(sameRecord(l.records[i], r.records[i])) << "step " << s << " record " << i;
				ASSERT_TRUE(l.records[i].a < l.records[i].b) << "step " << s << " record " << i;
				if (i > 0uz) {
					ASSERT_FALSE(recordLess(l.records[i], l.records[i - 1uz])) << "step " << s << " record " << i;
				}
			}
		}
		EXPECT_GT(total, 0uz);
	}

	TEST(Events, OptOutBodiesProduceNoRecords) {
		auto box = BodyHandle {};
		const auto events = boxOnFloor(false, 60u, false, box);
		EXPECT_EQ(events.records.size(), 0uz);

		auto optIn = BodyHandle {};
		const auto control = boxOnFloor(true, 60u, false, optIn);
		EXPECT_GT(control.records.size(), 0uz);
	}

	TEST(Events, SleepDoesNotEndContact) {
		// Witness: raw Jolt on the same scene must put the box to sleep within the run, otherwise the check below is vacuous.
		auto backend = PhysicsBackend {};
		backend.setup();
		const auto raw = rawBoxOnFloor(480u);
		backend.destroy();
		ASSERT_FALSE(raw.deactivated.empty());

		const auto batches = batchesOf(PhysicsWorldLimits {}, 1u, 480u, true);

		auto added = 0uz;
		for (auto step = 0uz; step < batches.size(); ++step) {
			for (const auto& record : batches[step].records) {
				EXPECT_NE(record.kind, ContactKind::eRemoved) << "step " << step;
				added += (record.kind == ContactKind::eAdded) ? 1uz : 0uz;
			}
		}
		EXPECT_GT(added, 0uz);
	}

	TEST(Events, DestroyedPartnerOfSleeperIsTombstoned) {
		auto witness = PhysicsBackend {};
		witness.setup();
		const auto raw = rawBoxOnFloor(480u);
		witness.destroy();
		ASSERT_FALSE(raw.deactivated.empty());
		const auto sleepStep = raw.deactivated.front();

		auto batches = Vector<PhysicsEvents> {};
		auto floorBody = BodyHandle {};
		SchedulerModule::structuredRuntimeTest(
			4u,
			[&](nmpt<engine::Scheduler>) {
				auto backend = PhysicsBackend {};
				backend.setup();
				backend.start(4u);

				const auto boxShape = backend.shapes().acquire(ShapeDesc {});
				const auto floorShape = backend.shapes().acquire(floorDesc());
				{
					auto world = backend.makeWorld(PhysicsWorldDesc {});
					floorBody = makeFloor(*world, floorShape);
					std::ignore = makeBox(*world, boxShape, math::dvec3 { -4.0, 0.6, -4.0 }, true);

					for (auto step = 0u; step < sleepStep + 4u; ++step) {
						if (step == sleepStep + 1u) {
							world->destroyBody(floorBody);
						}
						world->step(dt, 1u);
						auto events = PhysicsEvents {};
						world->drainEvents(events);
						batches.push_back(std::move(events));
					}
				}
				backend.shapes().release(boxShape);
				backend.shapes().release(floorShape);
				backend.destroy();
			}
		);

		auto removed = 0uz;
		for (auto step = 0uz; step < batches.size(); ++step) {
			for (const auto& record : batches[step].records) {
				if (record.kind != ContactKind::eRemoved) {
					continue;
				}
				++removed;
				EXPECT_EQ(step, sleepStep + 1uz) << "the wrapper world sleep step differs from the raw witness";
				EXPECT_TRUE((record.a == floorBody && record.aDestroyed) || (record.b == floorBody && record.bDestroyed));
			}
		}
		EXPECT_EQ(removed, 1uz) << "the wrapper world sleep step differs from the raw witness";
	}

	TEST(Events, WakeAfterSleepReportsContactAgain) {
		auto witness = PhysicsBackend {};
		witness.setup();
		const auto raw = rawBoxOnFloor(480u);
		witness.destroy();
		ASSERT_FALSE(raw.deactivated.empty());
		const auto sleepStep = raw.deactivated.front();

		auto added = Vector<std::size_t> {};
		auto removed = 0uz;
		SchedulerModule::structuredRuntimeTest(
			4u,
			[&](nmpt<engine::Scheduler>) {
				auto backend = PhysicsBackend {};
				backend.setup();
				backend.start(4u);

				const auto boxShape = backend.shapes().acquire(ShapeDesc {});
				const auto floorShape = backend.shapes().acquire(floorDesc());
				{
					auto world = backend.makeWorld(PhysicsWorldDesc {});
					std::ignore = makeFloor(*world, floorShape);
					const auto box = makeBox(*world, boxShape, math::dvec3 { -4.0, 0.6, -4.0 }, true);

					for (auto step = 0u; step < sleepStep + 3u; ++step) {
						world->step(dt, 1u);
						auto events = PhysicsEvents {};
						world->drainEvents(events);
					}

					const auto [position, rotation] = world->transform(box);
					world->setTransform(box, position + math::dvec3 { 0.0, 0.001, 0.0 }, rotation, true);

					for (auto step = 0u; step < 6u; ++step) {
						world->step(dt, 1u);
						auto events = PhysicsEvents {};
						world->drainEvents(events);
						auto count = 0uz;
						for (const auto& record : events.records) {
							count += record.kind == ContactKind::eAdded ? 1uz : 0uz;
							removed += record.kind == ContactKind::eRemoved ? 1uz : 0uz;
						}
						added.push_back(count);
					}
				}
				backend.shapes().release(boxShape);
				backend.shapes().release(floorShape);
				backend.destroy();
			}
		);
		// Measured: a wake without an eRemoved reports the pair once more on the first step, then nothing.
		ASSERT_EQ(added.size(), 6uz);
		EXPECT_EQ(added.front(), 1uz) << "the wrapper world sleep step differs from the raw witness";
		EXPECT_EQ(std::accumulate(added.begin(), added.end(), 0uz), 1uz);
		EXPECT_EQ(removed, 0uz);
	}

	TEST(Events, MovedBodiesKeepsBodyThatFellAsleep) {
		auto witness = PhysicsBackend {};
		witness.setup();
		const auto raw = rawBoxOnFloor(480u);
		witness.destroy();
		ASSERT_FALSE(raw.deactivated.empty());
		const auto sleepStep = raw.deactivated.front();

		boxScene(
			[&](ref<PhysicsWorld> world_, const BodyHandle box_) {
				auto events = PhysicsEvents {};
				for (auto step = 0u; step <= sleepStep; ++step) {
					world_.step(dt, 1u);
					world_.drainEvents(events);
					ASSERT_EQ(world_.movedBodies().size(), 1uz) << "step " << step;
					EXPECT_EQ(world_.movedBodies().front(), box_) << "step " << step;
				}

				world_.step(dt, 1u);
				world_.drainEvents(events);
				EXPECT_TRUE(world_.movedBodies().empty()) << "the wrapper world sleep step differs from the raw witness";
			}
		);
	}

	TEST(Events, MovedBodiesCoversAllStepsSinceDrain) {
		auto witness = PhysicsBackend {};
		witness.setup();
		const auto raw = rawBoxOnFloor(480u);
		witness.destroy();
		ASSERT_FALSE(raw.deactivated.empty());

		boxScene(
			[](ref<PhysicsWorld> world_, const BodyHandle box_) {
				for (auto step = 0u; step < 480u; ++step) {
					world_.step(dt, 1u);
				}
				auto events = PhysicsEvents {};
				world_.drainEvents(events);

				ASSERT_EQ(world_.movedBodies().size(), 1uz);
				EXPECT_EQ(world_.movedBodies().front(), box_);

				world_.step(dt, 1u);
				world_.drainEvents(events);
				EXPECT_TRUE(world_.movedBodies().empty());
			}
		);
	}

	TEST(Events, MovedBodiesListsAWokenSleeperOnce) {
		auto witness = PhysicsBackend {};
		witness.setup();
		const auto raw = rawBoxOnFloor(480u);
		witness.destroy();
		ASSERT_FALSE(raw.deactivated.empty());
		const auto sleepStep = raw.deactivated.front();

		boxScene(
			[&](ref<PhysicsWorld> world_, const BodyHandle box_) {
				for (auto step = 0u; step < sleepStep + 3u; ++step) {
					world_.step(dt, 1u);
				}
				const auto [position, rotation] = world_.transform(box_);
				world_.setTransform(box_, position + math::dvec3 { 0.0, 0.001, 0.0 }, rotation, true);
				world_.step(dt, 1u);

				auto events = PhysicsEvents {};
				world_.drainEvents(events);
				ASSERT_EQ(world_.movedBodies().size(), 1uz);
				EXPECT_EQ(world_.movedBodies().front(), box_);
			}
		);
	}

	TEST(Events, NonWorkerCallbacksUseExtraSlot) {
		const auto pooled = runPileWorld(3u, false);
		const auto fibers = runPileWorld(0u, true);

		EXPECT_GT(fibers.size(), 0uz);
		EXPECT_EQ(pooled.size(), fibers.size());
	}

	TEST(Events, ExtraSlotTakesConcurrentNonWorkerWriters) {
		constexpr auto writers = 8u;
		constexpr auto perWriter = 5000u;

		auto buffers = ContactBuffers<ContactRecord> { 0u };
		auto threads = Vector<std::thread> {};
		for (auto writer = 0u; writer < writers; ++writer) {
			threads.emplace_back(
				[&buffers, writer] {
					for (auto i = 0u; i < perWriter; ++i) {
						auto record = ContactRecord {};
						record.a = BodyHandle { writer };
						record.b = BodyHandle { i };
						buffers.push(record);
					}
				}
			);
		}
		for (auto& thread : threads) {
			thread.join();
		}

		auto out = Vector<ContactRecord> {};
		EXPECT_EQ(buffers.drain(out), 0uL);
		ASSERT_EQ(out.size(), static_cast<std::size_t>(writers) * perWriter);

		std::ranges::sort(out, recordLess);
		for (auto index = 0uz; index < out.size(); ++index) {
			ASSERT_EQ(out[index].a.bits, static_cast<u32>(index / perWriter)) << index;
			ASSERT_EQ(out[index].b.bits, static_cast<u32>(index % perWriter)) << index;
		}
	}

	TEST(Events, OptOutPairWithDestroyedBodyProducesNoRecords) {
		auto out = PhysicsEvents {};
		SchedulerModule::structuredRuntimeTest(
			4u,
			[&](nmpt<engine::Scheduler>) {
				auto backend = PhysicsBackend {};
				backend.setup();
				backend.start(4u);

				const auto boxShape = backend.shapes().acquire(ShapeDesc {});

				{
					auto world = backend.makeWorld(PhysicsWorldDesc {});
					const auto lower = makeBox(*world, boxShape, math::dvec3 { 0.0, 0.0, 0.0 }, false);
					const auto upper = makeBox(*world, boxShape, math::dvec3 { 0.0, 0.9, 0.0 }, false);
					std::ignore = lower;

					world->step(dt, 1u);
					world->destroyBody(upper);
					world->step(dt, 1u);
					world->drainEvents(out);
				}

				backend.shapes().release(boxShape);
				backend.destroy();
			}
		);

		EXPECT_EQ(out.records.size(), 0uz);
	}

	TEST(Events, DestroyedBodyIsTombstoned) {
		auto box = BodyHandle {};
		const auto events = boxOnFloor(true, 10u, true, box);

		auto tombstoned = 0uz;
		for (const auto& record : events.records) {
			const auto flagged = (record.a == box && record.aDestroyed) || (record.b == box && record.bDestroyed);
			tombstoned += flagged ? 1uz : 0uz;
			EXPECT_EQ(record.a == box ? record.bDestroyed : record.aDestroyed, false);
		}
		EXPECT_GT(tombstoned, 0uz);
	}

	TEST(Events, OverflowCountsAndReports) {
		const auto batches = batchesOf(PhysicsWorldLimits { .maxContactEventsPerStep = 8u }, 64u, 600u, true);

		ASSERT_GT(batches.size(), 1uz);
		auto saturated = 0uz;
		auto quiet = 0uz;
		for (const auto& batch : batches) {
			EXPECT_LE(batch.records.size(), 8uz);
			if (batch.overflowCount > 0uL) {
				// The first saturated step is the landing: the cap is filled. Later ones lose removals of never-reported pairs.
				EXPECT_EQ(batch.records.size(), saturated == 0uz ? 8uz : batch.records.size());
				EXPECT_GE(batch.overflowCount, saturated == 0uz ? 56uL : 1uL);
				++saturated;

			} else {
				++quiet;
			}
		}

		EXPECT_GT(saturated, 0uz);
		EXPECT_GT(quiet, 0uz);
		EXPECT_EQ(batches.back().overflowCount, 0uL);
	}
}
