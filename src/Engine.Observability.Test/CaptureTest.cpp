#include "pch.h"

/**/

#include "../Engine.Scheduler.Test/SpinUntil.hpp"
#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import std;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
import Engine.Observability;
import Engine.Scheduler;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {

	namespace {
		/* The ring-pool warning goes through the logger; the scheduler harness sets it up itself, so scope it to this test. */
		struct LoggerScope {
			LoggerScope() { Logger::setup(); }
			~LoggerScope() { Logger::destroy(); }
		};
	}
	namespace {
		struct CaptureGuard {
			explicit CaptureGuard(const u32 workers_) {
				shutdownObservability();
				initObservability(workers_, 4096u);
				(void)drain();
			}

			~CaptureGuard() {
				stopCapture();
				shutdownObservability();
			}

			/* `dropped_` receives the records lost per ring since the previous drain. */
			static Vector<std::pair<u32, Record>> drain(Vector<u64>* dropped_ = nullptr) {
				Vector<std::pair<u32, Record>> all {};
				std::array<Record, 4096> out {};
				auto index = 0u;
				for (auto& ring : rings()) {
					u64 dropped = 0uL;
					for (auto n = ring.drain(out, dropped);; n = ring.drain(out, dropped)) {
						for (auto i = 0uz; i < n; ++i) {
							all.emplace_back(index, out[i]);
						}
						if (n < out.size()) {
							break;
						}
					}
					if (dropped_ != nullptr) {
						dropped_->push_back(dropped);
					}
					++index;
				}
				return all;
			}
		};
	}

	TEST(Capture, StartWithoutInitIsDiagnostic) {
		shutdownObservability();
		const auto result = startCapture();
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().code()->code.number, 1);
		EXPECT_EQ(engine::diag::formatCode(result.error().code()->code), "OBS0001");
		EXPECT_EQ(captureEpoch.load(), 0u);

		const CaptureGuard guard { 0u };
		ASSERT_TRUE(startCapture().has_value());
		const auto again = startCapture();
		ASSERT_FALSE(again.has_value());
		EXPECT_EQ(again.error().code()->code.number, 2);
	}

	TEST(Capture, SpanMigratesKeepsOneTrack) {
		const CaptureGuard guard { 2u };
		std::atomic<u32> migrations { 0u };
		u32 rounds = 0u;
		SchedulerModule::structuredRuntimeTest(
			2u,
			[&](nmpt<engine::Scheduler> s_) {
				using namespace engine::scheduler;
				ASSERT_TRUE(startCapture().has_value());
				std::atomic<u32> finished { 0u };
				// stop at the first cross-worker wake; the rings hold a few hundred rounds
				for (u32 round = 0; round < 400u && migrations.load() == 0u; ++round) {
					++rounds;
					std::atomic<ptr<fiber::Fiber>> parked { nullptr };
					s_->exec(
						task::make_task(
							[&] {
								{
									CoarseSpan<"Migrating"> span {};
									auto& n = currentParkNode();
									n.state = ParkNode::State::eArmed;
									const auto before = std::this_thread::get_id();
									parked.store(fiber::self::current());
									parked.notify_one();
									park(n);
									if (std::this_thread::get_id() != before) { ++migrations; }
								}
								finished.fetch_add(1u);
								finished.notify_one();
							}
						)
					);
					parked.wait(nullptr);
					// no notifier for the park handshake
					ASSERT_TRUE(test::spinUntil([&] { return parked.load()->parkNode.state.load() == ParkNode::State::eParked; }));
					unpark(parked.load()->parkNode);
					finished.wait(round);
				}
				stopCapture();
			}
		);

		const auto records = CaptureGuard::drain();
		bool migrated = false;
		u32 spans = 0u;
		for (const auto& [beginRing, begin] : records) {
			if (begin.kind != RecordKind::eBegin) { continue; }
			++spans;
			EXPECT_EQ(std::string_view { std::bit_cast<ptr<const SpanSite>>(begin.payload)->name }, "Migrating");
			EXPECT_EQ(begin.track & 0x8000'0000u, 0u) << "span must sit on a fiber track";
			for (const auto& [endRing, end] : records) {
				if (end.kind != RecordKind::eEnd || end.id != begin.id) { continue; }
				EXPECT_EQ(end.track, begin.track);
				if (endRing == beginRing) { continue; }
				// migrated: the span was parked (payload 0) on this track between begin and end
				for (const auto& [_, s] : records) {
					migrated = migrated || (s.kind == RecordKind::eSuspend && s.payload == 0uLL && s.track == begin.track
						&& s.time >= begin.time && s.time <= end.time);
				}
			}
		}
		EXPECT_EQ(spans, rounds);
		// The scheduler gives no way to pin a wake to another worker; without a migration there is nothing to check.
		if (migrations.load() == 0u) { GTEST_SKIP() << "no cross-worker wake in 400 rounds"; }
		EXPECT_TRUE(migrated);
	}

	TEST(Capture, ThreadsBeyondRingCountAreRinglessAndReported) {
		// the ring-pool warning goes through the logger
		const LoggerScope logger {};
		const CaptureGuard guard { 2u };
		EXPECT_EQ(ringlessThreads(), 0u);
		ASSERT_TRUE(startCapture().has_value());

		// every thread stays alive until all have emitted, so none can hand its slot back
		const auto alive = rings().size() + 1uz;
		std::atomic<std::size_t> emitted { 0uz };
		std::vector<std::thread> threads {};
		for (auto i = 0uz; i < alive; ++i) {
			threads.emplace_back(
				[&] {
					CoarseSpan<"Beyond"> span {};
					emitted.fetch_add(1uz);
					emitted.notify_all();
					for (auto seen = emitted.load(); seen < alive; seen = emitted.load()) { emitted.wait(seen); }
				}
			);
		}
		for (auto& thread : threads) { thread.join(); }

		stopCapture();
		EXPECT_EQ(ringlessThreads(), 1u);
	}

	TEST(Capture, ExitedThreadReleasesItsRingSlot) {
		const CaptureGuard guard { 2u };
		ASSERT_TRUE(startCapture().has_value());

		// far more short-lived threads than slots, one after another
		for (auto i = 0uz; i < rings().size() * 3uz; ++i) {
			std::thread {
				[] { CoarseSpan<"Short"> span {}; }
			}.join();
		}

		stopCapture();
		EXPECT_EQ(ringlessThreads(), 0u);
	}

	TEST(Capture, ToggleUnderLoadBalanced) {
		const CaptureGuard guard { 4u };
		std::atomic<bool> stop { false };
		std::unordered_map<u64, std::pair<u32, u32>> count {};
		Vector<u64> dropped(rings().size(), 0uLL);
		SchedulerModule::structuredRuntimeTest(
			4u,
			[&](nmpt<engine::Scheduler> s_) {
				for (auto t = 0; t < 8; ++t) {
					s_->exec(
						engine::scheduler::task::make_task(
							[&] {
								while (not stop.load()) {
									CoarseSpan<"Outer"> a {};
									CoarseSpan<"Inner"> b {};
									engine::scheduler::fiber::self::yield();
								}
							}
						)
					);
				}
				std::thread controller {
					[&] {
						for (auto i = 0; i < 40; ++i) {
							ASSERT_TRUE(startCapture().has_value());
							std::this_thread::sleep_for(std::chrono::microseconds { 200 });
							stopCapture();
							Vector<u64> lost {};
							for (const auto& [ring, r] : CaptureGuard::drain(&lost)) {
								if (r.kind == RecordKind::eBegin) { ++count[r.id].first; }
								if (r.kind == RecordKind::eEnd) { ++count[r.id].second; }
							}
							for (auto ring = 0uz; ring < lost.size(); ++ring) {
								dropped[ring] += lost[ring];
							}
						}
					}
				};
				controller.join();
				stop.store(true);
			}
		);

		// an End is only emitted for a live token, so with nothing overwritten ends never exceed begins per id
		for (const auto& [id, c] : count) {
			if (dropped[id >> 48uLL] == 0uLL) {
				EXPECT_LE(c.second, c.first) << id;
				EXPECT_LE(c.first, 1u) << id;
			}
		}
	}
}
