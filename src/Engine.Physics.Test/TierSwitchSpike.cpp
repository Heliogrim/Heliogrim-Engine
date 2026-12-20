#include "pch.h"

/**/

#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/ContactListener.h>

/**/

#include <charconv>
#include <limits>
#include <print>
#include <thread>

#include "PileScene.hpp"

/**/

import Engine.Common;
import Engine.Physics.Jolt;

using namespace hg;

namespace hg::test {
	namespace {
		inline constexpr auto settleSteps = 120u;
		inline constexpr auto stepBudgetMs = 1000.0 / 60.0;

		enum class ContactKind : u8 {
			eAdded,
			ePersisted,
			eRemoved
		};

		struct ContactEvent {
			ContactKind kind;
			JPH::BodyID lhs;
			JPH::BodyID rhs;
			u32 step;
			ptr<const char> phase;
		};

		/**
		 * Logs on the stepping thread only: the owning world uses a single threaded job system.
		 */
		class ContactLog final :
			public JPH::ContactListener {
		public:
			Vector<ContactEvent> events;
			u32 step = 0u;
			ptr<const char> phase = "settle";

		public:
			void OnContactAdded(
				const JPH::Body& lhs_,
				const JPH::Body& rhs_,
				const JPH::ContactManifold&,
				JPH::ContactSettings&
			) override {
				events.push_back(ContactEvent { ContactKind::eAdded, lhs_.GetID(), rhs_.GetID(), step, phase });
			}

			void OnContactPersisted(
				const JPH::Body& lhs_,
				const JPH::Body& rhs_,
				const JPH::ContactManifold&,
				JPH::ContactSettings&
			) override {
				events.push_back(ContactEvent { ContactKind::ePersisted, lhs_.GetID(), rhs_.GetID(), step, phase });
			}

			void OnContactRemoved(const JPH::SubShapeIDPair& pair_) override {
				events.push_back(ContactEvent { ContactKind::eRemoved, pair_.GetBody1ID(), pair_.GetBody2ID(), step, phase });
			}
		};

		/**/

		struct TransitionTimes {
			bool ok = true;
			u32 identityBreaks = 0u;

			double toKinematic = 0.0;
			double toDynamic = 0.0;
			double freezeOut = 0.0;
			double freezeIn = 0.0;
			double freezeInBatch = 0.0;

			// First world step after the respective transition.
			double stepAfterToKinematic = 0.0;
			double stepAfterToDynamic = 0.0;
			double stepAfterFreezeIn = 0.0;
			double stepAfterFreezeInBatch = 0.0;
		};

		/**/

		/**
		 * @returns The body count of the spike, or zero when HG_SPIKE_BODIES is set but not a positive integer.
		 */
		[[nodiscard]] u32 spikeBodyCount();

		[[nodiscard]] u32 spikeThreadCount();

		void report(ptr<const char> test_, ptr<const char> metric_, const double value_, ptr<const char> unit_);

		template <typename Fn_>
		[[nodiscard]] double timeMs(Fn_&& fn_);

		[[nodiscard]] Opt<double> timedStep(ref<PileWorld> world_);

		[[nodiscard]] double maxSpeed(ref<const JPH::PhysicsSystem> system_, const std::span<const JPH::BodyID> bodies_);

		[[nodiscard]] TransitionTimes runTransitions(ref<PileWorld> world_, ref<const PileScene> scene_);

		[[nodiscard]] u32 countIdentityBreaks(
			ref<const JPH::PhysicsSystem> system_,
			const std::span<const JPH::BodyID> bodies_,
			JPH::EMotionType expected_
		);

		[[nodiscard]] ptr<const char> kindName(const ContactKind kind_);

		[[nodiscard]] u64 pairKey(const JPH::BodyID lhs_, const JPH::BodyID rhs_);
	}

	/* The spike drives raw Jolt, which needs the process-wide registration the backend owns. */
	class DISABLED_TierSwitchSpike :
		public ::testing::Test {
	private:
		engine::physics::PhysicsBackend _backend;

	public:
		void SetUp() override {
			_backend.setup();
		}

		void TearDown() override {
			_backend.destroy();
		}
	};

	/**/

	TEST_F(DISABLED_TierSwitchSpike, CostPerBody) {

		const auto count = spikeBodyCount();
		ASSERT_GT(count, 0u) << "HG_SPIKE_BODIES must be a positive integer";

		// The broad phase node pool is 2 * maxBodies: count + 16 ran out of nodes with a world step between freezing out and in.
		auto world = PileWorld { count * 2u + 16u, spikeThreadCount() };
		const auto scene = PileScene::build(world.system, count, true);

		for (auto idx = 0u; idx < settleSteps; ++idx) {
			ASSERT_EQ(world.step(), JPH::EPhysicsUpdateError::None);
		}
		report("CostPerBody", "settledMaxSpeed", maxSpeed(world.system, scene.bodies), "m_per_s");

		const auto times = runTransitions(world, scene);
		ASSERT_TRUE(times.ok);
		EXPECT_EQ(times.identityBreaks, 0u);

		/**/

		const auto perBody = [&](const double ms_) { return ms_ * 1.0e6 / static_cast<double>(count); };

		report("CostPerBody", "bodies", count, "count");
		report("CostPerBody", "dynamicToKinematic", perBody(times.toKinematic), "ns_per_body");
		report("CostPerBody", "kinematicToDynamic", perBody(times.toDynamic), "ns_per_body");
		report("CostPerBody", "freezeOut", perBody(times.freezeOut), "ns_per_body");
		report("CostPerBody", "freezeIn", perBody(times.freezeIn), "ns_per_body");
		report("CostPerBody", "freezeInBatch", perBody(times.freezeInBatch), "ns_per_body");
	}

	TEST_F(DISABLED_TierSwitchSpike, ContactsAcrossSwitch) {

		// Single threaded jobs: Jolt calls the listener on the stepping thread only, so the log needs no lock.
		auto world = PileWorld { 16u, 0u };
		auto log = ContactLog {};
		world.system.SetContactListener(std::addressof(log));

		auto& bodyInterface = world.system.GetBodyInterface();
		const auto scene = PileScene::build(world.system, 0u, true);

		const auto boxShape = JPH::Ref<JPH::Shape> { new JPH::BoxShape(JPH::Vec3 { 0.5F, 0.5F, 0.5F }) };
		const auto makeBox = [&](const float y_) {
			auto settings = JPH::BodyCreationSettings {
				boxShape.GetPtr(),
				JPH::RVec3 { JPH::Vec3 { 0.F, y_, 0.F } },
				JPH::Quat::sIdentity(),
				JPH::EMotionType::Dynamic,
				pileMovingLayer
			};
			settings.mAllowDynamicOrKinematic = true;
			settings.mAllowSleeping = false;
			return bodyInterface.CreateAndAddBody(settings, JPH::EActivation::Activate);
		};

		// Stack on the pit floor: floor <-> lower <-> upper; the lower body is switched.
		const auto lower = makeBox(0.5F);
		const auto upper = makeBox(1.5F);
		world.system.OptimizeBroadPhase();

		const auto stepOnce = [&] {
			++log.step;
			return world.step() == JPH::EPhysicsUpdateError::None;
		};

		for (auto idx = 0u; idx < 60u; ++idx) {
			ASSERT_TRUE(stepOnce());
		}

		const auto stack = std::array<JPH::BodyID, 2uz> { lower, upper };
		report("ContactsAcrossSwitch", "settledMaxSpeed", maxSpeed(world.system, stack), "m_per_s");

		/**/

		const auto phases = std::array<ptr<const char>, 4uz> { "toKinematic", "toDynamic", "freezeOut", "freezeIn" };
		const auto lowerFloor = pairKey(lower, scene.floor);
		const auto lowerUpper = pairKey(lower, upper);
		auto unresolved = 0u;

		for (const auto phase : phases) {

			// Pairs alive before the switch: replay the log (Added/Persisted set, Removed clears).
			auto alive = DenseSet<u64> {};
			for (const auto& event : log.events) {
				const auto key = pairKey(event.lhs, event.rhs);
				if (event.kind == ContactKind::eRemoved) {
					alive.erase(key);

				} else {
					alive.insert(key);
				}
			}

			const auto firstEvent = log.events.size();
			log.phase = phase;

			if (phase == phases[0]) {
				bodyInterface.SetMotionType(lower, JPH::EMotionType::Kinematic, JPH::EActivation::Activate);

			} else if (phase == phases[1]) {
				bodyInterface.SetMotionType(lower, JPH::EMotionType::Dynamic, JPH::EActivation::Activate);

			} else if (phase == phases[2]) {
				bodyInterface.RemoveBody(lower);

			} else {
				bodyInterface.AddBody(lower, JPH::EActivation::Activate);
			}

			EXPECT_TRUE(bodyInterface.IsAdded(lower) == (phase != phases[2]));
			{
				auto lock = JPH::BodyLockRead { world.system.GetBodyLockInterface(), lower };
				ASSERT_TRUE(lock.Succeeded());
				EXPECT_EQ(lock.GetBody().GetID(), lower);
			}

			for (auto idx = 0u; idx < 10u; ++idx) {
				ASSERT_TRUE(stepOnce());
			}

			/**/

			auto resolved = DenseSet<u64> {};
			for (auto idx = firstEvent; idx < log.events.size(); ++idx) {
				resolved.insert(pairKey(log.events[idx].lhs, log.events[idx].rhs));
			}

			auto phaseUnresolved = 0u;
			for (const auto key : alive) {
				if (not resolved.contains(key)) {
					++phaseUnresolved;
				}
			}

			// Replay the whole log at the window end: a pair whose last event is not Removed has to be reported in the final step,
			// else it leaked.
			auto last = DenseMap<u64, ContactEvent> {};
			for (const auto& event : log.events) {
				last.insert_or_assign(pairKey(event.lhs, event.rhs), event);
			}

			auto leaked = 0u;
			for (const auto& [key, event] : last) {
				if (event.kind != ContactKind::eRemoved && event.step != log.step) {
					++leaked;
				}
			}

			// Freezing in has to bring both pairs of the lower body back as Added.
			auto missingAdded = 0u;
			if (phase == phases[3]) {
				const auto addedInWindow = [&](const u64 key_) {
					return std::ranges::any_of(
						std::span<const ContactEvent> { log.events }.subspan(firstEvent),
						[&](const ContactEvent& event_) {
							return event_.kind == ContactKind::eAdded && pairKey(event_.lhs, event_.rhs) == key_;
						}
					);
				};
				missingAdded = (addedInWindow(lowerFloor) ? 0u : 1u) + (addedInWindow(lowerUpper) ? 0u : 1u);
			}

			unresolved += phaseUnresolved + leaked + missingAdded;

			const auto prefix = std::string { phase } + "_";
			report("ContactsAcrossSwitch", (prefix + "pairsBefore").c_str(), static_cast<double>(alive.size()), "count");
			report("ContactsAcrossSwitch", (prefix + "pairsWithEvent").c_str(), static_cast<double>(resolved.size()), "count");
			report("ContactsAcrossSwitch", (prefix + "leaked").c_str(), leaked, "count");
			report("ContactsAcrossSwitch", (prefix + "missingAdded").c_str(), missingAdded, "count");
		}

		/**/

		for (const auto& event : log.events) {
			if (event.phase == std::string_view { "settle" }) {
				continue;
			}

			std::print(
				stderr,
				"ContactsAcrossSwitch event={} body1={} body2={} step={} phase={}\n",
				kindName(event.kind),
				event.lhs.GetIndexAndSequenceNumber(),
				event.rhs.GetIndexAndSequenceNumber(),
				event.step,
				event.phase
			);
		}

		std::print(
			stderr,
			"ContactsAcrossSwitch summary: {} (unresolved={})\n",
			unresolved == 0u ? "every pair resolved" : "UNRESOLVED PAIRS",
			unresolved
		);
		report("ContactsAcrossSwitch", "unresolvedPairs", unresolved, "count");
		EXPECT_EQ(unresolved, 0u);
	}

	TEST_F(DISABLED_TierSwitchSpike, BurstAgainstStep) {

		const auto count = spikeBodyCount();
		ASSERT_GT(count, 0u) << "HG_SPIKE_BODIES must be a positive integer";

		const auto threads = spikeThreadCount();

		// The broad phase node pool is 2 * maxBodies: count + 16 ran out of nodes with a world step between freezing out and in.
		auto world = PileWorld { count * 2u + 16u, threads };
		const auto scene = PileScene::build(world.system, count, true);

		for (auto idx = 0u; idx < settleSteps; ++idx) {
			ASSERT_EQ(world.step(), JPH::EPhysicsUpdateError::None);
		}
		report("BurstAgainstStep", "settledMaxSpeed", maxSpeed(world.system, scene.bodies), "m_per_s");

		auto stepMs = Vector<double> {};
		stepMs.reserve(settleSteps);
		for (auto idx = 0u; idx < settleSteps; ++idx) {
			const auto ms = timedStep(world);
			ASSERT_TRUE(ms.has_value());
			stepMs.push_back(ms.value());
		}
		std::ranges::sort(stepMs);
		const auto stepP50 = stepMs[stepMs.size() / 2uz];

		/**/

		const auto times = runTransitions(world, scene);
		ASSERT_TRUE(times.ok);
		EXPECT_EQ(times.identityBreaks, 0u);

		/**/

		report("BurstAgainstStep", "bodies", count, "count");
		report("BurstAgainstStep", "threads", threads, "count");
		report("BurstAgainstStep", "stepP50", stepP50, "ms");
		report("BurstAgainstStep", "stepBudget", stepBudgetMs, "ms");
		report("BurstAgainstStep", "burst_dynamicToKinematic", times.toKinematic, "ms");
		report("BurstAgainstStep", "burst_kinematicToDynamic", times.toDynamic, "ms");
		report("BurstAgainstStep", "burst_freezeOut", times.freezeOut, "ms");
		report("BurstAgainstStep", "burst_freezeIn", times.freezeIn, "ms");
		report("BurstAgainstStep", "firstStepAfter_dynamicToKinematic", times.stepAfterToKinematic, "ms");
		report("BurstAgainstStep", "firstStepAfter_kinematicToDynamic", times.stepAfterToDynamic, "ms");
		report("BurstAgainstStep", "burst_freezeInBatch", times.freezeInBatch, "ms");
		report("BurstAgainstStep", "firstStepAfter_freezeIn", times.stepAfterFreezeIn, "ms");
		report("BurstAgainstStep", "firstStepAfter_freezeInBatch", times.stepAfterFreezeInBatch, "ms");
	}

	/**/

	namespace {
		u32 spikeBodyCount() {
			// shortcut: smoke runs on Debug shrink the scene with HG_SPIKE_BODIES; real numbers use the 10,000 default
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
			const ptr<const char> env = std::getenv("HG_SPIKE_BODIES");
#pragma clang diagnostic pop

			if (env == nullptr) {
				return 10000u;
			}

			// The world is sized 2 * count + 16 bodies and PileWorld budgets 15 KiB of temp memory per body: both have to stay inside u32.
			constexpr auto maxCount = (std::numeric_limits<u32>::max() / (15u * 1024u) - 16u) / 2u;

			const auto text = std::string_view { env };
			auto value = 0u;
			const auto last = std::to_address(text.end());
			const auto [end, ec] = std::from_chars(text.data(), last, value);
			if (ec != std::errc {} || end != last || value > maxCount) {
				return 0u;
			}
			return value;
		}

		u32 spikeThreadCount() {
			// Half the hardware threads, at least one, at most eight.
			return std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 8u);
		}

		void report(const ptr<const char> test_, const ptr<const char> metric_, const double value_, const ptr<const char> unit_) {
			std::print(stderr, "SPIKE {} {}={:.4f} {}\n", test_, metric_, value_, unit_);
		}

		template <typename Fn_>
		double timeMs(Fn_&& fn_) {
			const auto start = std::chrono::steady_clock::now();
			fn_();
			return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		}

		Opt<double> timedStep(ref<PileWorld> world_) {
			auto ok = false;
			const auto ms = timeMs([&] { ok = world_.step() == JPH::EPhysicsUpdateError::None; });
			return ok ? SomeVal(ms) : Opt<double> { None };
		}

		double maxSpeed(ref<const JPH::PhysicsSystem> system_, const std::span<const JPH::BodyID> bodies_) {
			auto speed = 0.0;
			for (const auto& id : bodies_) {
				speed = std::max(speed, static_cast<double>(system_.GetBodyInterface().GetLinearVelocity(id).Length()));
			}
			return speed;
		}

		TransitionTimes runTransitions(ref<PileWorld> world_, ref<const PileScene> scene_) {

			auto times = TransitionTimes {};
			auto& bodyInterface = world_.system.GetBodyInterface();
			const auto& bodies = scene_.bodies;

			const auto stepTimed = [&] {
				const auto ms = timedStep(world_);
				times.ok = ms.has_value();
				return ms.value_or(0.0);
			};

			/**/

			times.toKinematic = timeMs(
				[&] {
					for (const auto& id : bodies) {
						bodyInterface.SetMotionType(id, JPH::EMotionType::Kinematic, JPH::EActivation::Activate);
					}
				}
			);
			times.identityBreaks += countIdentityBreaks(world_.system, bodies, JPH::EMotionType::Kinematic);

			times.stepAfterToKinematic = stepTimed();
			if (not times.ok) {
				return times;
			}

			// Velocity as the kinematic body carries it after its first step; restored on the way back.
			auto velocities = Vector<JPH::Vec3> {};
			velocities.reserve(bodies.size());
			for (const auto& id : bodies) {
				velocities.push_back(bodyInterface.GetLinearVelocity(id));
			}

			times.toDynamic = timeMs(
				[&] {
					for (auto idx = 0uz; idx < bodies.size(); ++idx) {
						bodyInterface.SetMotionType(bodies[idx], JPH::EMotionType::Dynamic, JPH::EActivation::Activate);
						bodyInterface.SetLinearVelocity(bodies[idx], velocities[idx]);
					}
				}
			);
			times.identityBreaks += countIdentityBreaks(world_.system, bodies, JPH::EMotionType::Dynamic);

			times.stepAfterToDynamic = stepTimed();
			if (not times.ok) {
				return times;
			}

			times.freezeOut = timeMs(
				[&] {
					for (const auto& id : bodies) {
						bodyInterface.RemoveBody(id);
					}
				}
			);

			// A frozen body stays out for at least one step before it thaws;
			// this also means freezeIn re-adds into a broad phase already stepped empty.
			std::ignore = stepTimed();
			if (not times.ok) {
				return times;
			}

			times.freezeIn = timeMs(
				[&] {
					for (const auto& id : bodies) {
						bodyInterface.AddBody(id, JPH::EActivation::Activate);
					}
				}
			);
			times.identityBreaks += countIdentityBreaks(world_.system, bodies, JPH::EMotionType::Dynamic);

			times.stepAfterFreezeIn = stepTimed();
			if (not times.ok) {
				return times;
			}

			/**/

			// Batch thaw: settle a few steps, freeze everything out again, then re-add through the batch path.
			for (auto idx = 0u; idx < 5u; ++idx) {
				std::ignore = stepTimed();
			}
			for (const auto& id : bodies) {
				bodyInterface.RemoveBody(id);
			}
			std::ignore = stepTimed();
			if (not times.ok) {
				return times;
			}

			// Prepare reorders the array and Finalize needs it unmodified, so it lives across both calls.
			auto batch = Vector<JPH::BodyID> { bodies.begin(), bodies.end() };
			times.freezeInBatch = timeMs(
				[&] {
					const auto state = bodyInterface.AddBodiesPrepare(batch.data(), static_cast<int>(batch.size()));
					bodyInterface.AddBodiesFinalize(batch.data(), static_cast<int>(batch.size()), state, JPH::EActivation::Activate);
				}
			);
			times.identityBreaks += countIdentityBreaks(world_.system, bodies, JPH::EMotionType::Dynamic);

			times.stepAfterFreezeInBatch = stepTimed();
			return times;
		}

		u32 countIdentityBreaks(
			ref<const JPH::PhysicsSystem> system_,
			const std::span<const JPH::BodyID> bodies_,
			const JPH::EMotionType expected_
		) {
			auto breaks = 0u;
			for (const auto& id : bodies_) {
				auto lock = JPH::BodyLockRead { system_.GetBodyLockInterface(), id };
				if (not lock.Succeeded() || lock.GetBody().GetID() != id || lock.GetBody().GetMotionType() != expected_
					|| not lock.GetBody().IsInBroadPhase()) {
					++breaks;
				}
			}
			return breaks;
		}

		ptr<const char> kindName(const ContactKind kind_) {
			if (kind_ == ContactKind::eAdded) {
				return "Added";

			} else if (kind_ == ContactKind::ePersisted) {
				return "Persisted";

			} else if (kind_ == ContactKind::eRemoved) {
				return "Removed";

			} else {
				std::unreachable();
			}
		}

		u64 pairKey(const JPH::BodyID lhs_, const JPH::BodyID rhs_) {
			const auto lo = std::min(lhs_.GetIndexAndSequenceNumber(), rhs_.GetIndexAndSequenceNumber());
			const auto hi = std::max(lhs_.GetIndexAndSequenceNumber(), rhs_.GetIndexAndSequenceNumber());
			return (static_cast<u64>(lo) << 32uLL) | static_cast<u64>(hi);
		}
	}
}
