#include "pch.h"

/**/

#include "CellFixtures.hpp"

import Engine.Cell;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Level;
import std;

using namespace hg::engine;
using namespace hg;

namespace hg::test {
	using cell::CellState;
	using namespace std::chrono_literals;

	[[nodiscard]] static cell::CellKey cell(const s32 x_, const s32 z_) {
		return cell::CellKey { { x_, z_ }, cell::surfaceLayer };
	}

	[[nodiscard]] static cell::StreamingSource viewer(
		const s32 x_,
		const s32 z_,
		const f64 load_ = 100.0,
		const f64 active_ = 40.0,
		const u8 priorityClass_ = 0u
	) {
		return cell::StreamingSource {
			at(x_ * 64.0, 0.0, z_ * 64.0), load_, active_, cell::StreamTarget::eActive, priorityClass_
		};
	}

	[[nodiscard]] static cell::StreamingBudgets testBudgets() {
		auto budgets = cell::StreamingBudgets {};
		budgets.activationBudget = 10ms;
		budgets.streamMargin = 32.0;
		budgets.minResidentSteps = 2u;
		budgets.groupMaxActors = 2u;
		return budgets;
	}

	[[nodiscard]] static cell::CellManifest gridManifest() {
		auto manifest = cell::CellManifest { 64.0 };
		const auto level = LevelGuid { 1u, u16 { 2u }, u16 { 2u }, 3uLL };
		for (s32 z = 0; z < 9; ++z) {
			for (s32 x = 0; x < 9; ++x) {
				manifest.upsert(cell::ManifestRow { cell(x, z), level, "cell", 10uLL, 1u, -10.f, 10.f });
			}
		}
		return manifest;
	}

	struct Rig {
		explicit Rig(const cell::StreamingBudgets budgets_ = testBudgets()) :
			manifest(gridManifest()),
			index(cell::CellIndex::build(manifest)),
			backend(clock),
			streamer(manifest, index, backend, clock, budgets_, sink) {}

		cell::CellManifest manifest;
		cell::CellIndex index;
		FakeStepClock clock;
		FakeCellBackend backend;
		diag::CollectingSink sink;
		cell::CellStreamer streamer;

		void step(const u32 count_ = 1u) {
			for (u32 i = 0u; i < count_; ++i) {
				streamer.step();
			}
		}

		[[nodiscard]] CellState state(const s32 x_, const s32 z_) const {
			return streamer.state(cell(x_, z_));
		}

		[[nodiscard]] u32 countBeginLoads(const cell::CellKey key_) const {
			return static_cast<u32>(std::ranges::count(backend.beginLoads, key_));
		}
	};

	TEST(CellStreamer, SourceLoadsAndActivatesInRadius) {
		auto rig = Rig {};
		(void)rig.streamer.addSource(viewer(4, 4));
		rig.step(4u);
		EXPECT_EQ(rig.state(4, 4), CellState::eActive);
		EXPECT_EQ(rig.state(6, 4), CellState::eLoadedInactive);
		EXPECT_EQ(rig.state(8, 4), CellState::eUnloaded);
	}

	TEST(CellStreamer, ActivationSpreadByBudget) {
		auto budgets = testBudgets();
		budgets.activationBudget = 1ms;
		auto rig = Rig { budgets };
		(void)rig.streamer.addSource(viewer(4, 4, 600.0, 600.0));

		u32 total = 0u;
		for (u32 i = 0u; i < 120u; ++i) {
			rig.step();
			const auto stats = rig.streamer.stats();
			EXPECT_LE(stats.groupsThisStep, 4u);
			EXPECT_LE(stats.stageTime, budgets.activationBudget + rig.backend.groupCost);
			total += stats.groupsThisStep;
		}
		EXPECT_EQ(total, 81u * 2u);
		EXPECT_EQ(rig.state(0, 0), CellState::eActive);
	}

	TEST(CellStreamer, HysteresisNoThrash) {
		auto budgets = testBudgets();
		budgets.minResidentSteps = 60u;
		auto rig = Rig { budgets };

		/* Cells are centred on the grid: {5,4} starts at x=288, so 40 m from x=248 (active), 50 m from 238 (kept), 80 m from 208. */
		const auto id = rig.streamer.addSource(cell::StreamingSource {
			at(248.0, 0.0, 256.0), 100.0, 40.0, cell::StreamTarget::eActive, 0u
		});
		rig.step(70u);
		ASSERT_EQ(rig.state(5, 4), CellState::eActive);

		for (u32 i = 0u; i < 200u; ++i) {
			rig.streamer.updateSource(id, at(i % 2u == 0u ? 238.0 : 258.0, 0.0, 256.0));
			rig.step();
			EXPECT_EQ(rig.state(5, 4), CellState::eActive);
		}

		rig.streamer.updateSource(id, at(208.0, 0.0, 256.0));
		rig.step();
		EXPECT_EQ(rig.state(5, 4), CellState::eDeactivating);

		{
			auto held = Rig { budgets };
			const auto heldId = held.streamer.addSource(viewer(4, 4));
			held.step(5u);
			ASSERT_EQ(held.state(4, 4), CellState::eActive);

			held.streamer.updateSource(heldId, at(0.0, 0.0, 0.0));
			held.step(20u);
			EXPECT_EQ(held.state(4, 4), CellState::eActive);
			held.step(60u);
			EXPECT_NE(held.state(4, 4), CellState::eActive);
		}
	}

	TEST(CellStreamer, CancelRequestedDropsEntry) {
		auto budgets = testBudgets();
		budgets.maxCellRequests = 1u;
		auto rig = Rig { budgets };
		rig.backend.loadLatency = 5u;
		const auto id = rig.streamer.addSource(viewer(4, 4));
		rig.step();
		ASSERT_EQ(rig.state(5, 4), CellState::eRequested);

		rig.streamer.updateSource(id, at(0.0, 0.0, 0.0));
		rig.step();
		EXPECT_EQ(rig.state(5, 4), CellState::eUnloaded);
		EXPECT_EQ(rig.countBeginLoads(cell(5, 4)), 0u);
	}

	TEST(CellStreamer, SetBackendCancelsInFlightLoads) {
		auto rig = Rig {};
		rig.backend.loadLatency = 5u;
		(void)rig.streamer.addSource(viewer(4, 4));
		rig.step();
		ASSERT_FALSE(rig.backend.beginSlots.empty());
		const auto key = rig.backend.beginLoads.front();
		ASSERT_EQ(rig.streamer.state(key), CellState::eLoading);

		auto other = FakeCellBackend { rig.clock };
		rig.streamer.setBackend(other);
		EXPECT_EQ(rig.backend.cancels.size(), rig.backend.beginSlots.size());
		EXPECT_EQ(rig.streamer.state(key), CellState::eUnloaded);

		rig.step(4u);
		EXPECT_FALSE(other.beginLoads.empty());
		EXPECT_EQ(rig.backend.cancels.size(), rig.backend.beginSlots.size());
	}

	TEST(CellStreamer, CancelLoadingCallsCancelLoad) {
		auto budgets = testBudgets();
		budgets.maxCellRequests = 1u;
		auto rig = Rig { budgets };
		rig.backend.loadLatency = 5u;
		rig.backend.releaseCallsNeeded = 2u;
		const auto id = rig.streamer.addSource(viewer(4, 4));
		rig.step();
		ASSERT_EQ(rig.backend.beginLoads.size(), 1uz);
		const auto key = rig.backend.beginLoads.front();
		ASSERT_EQ(rig.streamer.state(key), CellState::eLoading);
		const auto slot = rig.backend.beginSlots.front();

		rig.streamer.updateSource(id, at(0.0, 0.0, 0.0));
		rig.step();
		ASSERT_EQ(rig.backend.cancels.size(), 1uz);
		EXPECT_EQ(rig.backend.cancels.front(), slot);
		EXPECT_EQ(rig.streamer.state(key), CellState::eUnloading);

		rig.step(10u);
		EXPECT_EQ(rig.streamer.state(key), CellState::eUnloaded);
		EXPECT_EQ(rig.backend.cancels.size(), 1uz);
		EXPECT_FALSE(rig.backend.slotReusedBeforeRelease);
	}

	TEST(CellStreamer, CancelActivatingFinishesGroup) {

		/* A 250 us budget allows one 300 us group per step. */
		auto budgets = testBudgets();
		budgets.activationBudget = 250us;
		auto slow = Rig { budgets };
		slow.backend.releaseCallsNeeded = 2u;
		const auto slowId = slow.streamer.addSource(cell::StreamingSource { at(256.0, 0.0, 256.0), 100.0, 20.0, cell::StreamTarget::eActive, 0u });
		slow.step(2u);
		ASSERT_EQ(slow.state(4, 4), CellState::eActivating);

		slow.streamer.updateSource(slowId, at(0.0, 0.0, 0.0));
		slow.step();
		EXPECT_EQ(slow.state(4, 4), CellState::eDeactivating);
		slow.step();
		EXPECT_EQ(slow.state(4, 4), CellState::eUnloading);
		slow.step();
		EXPECT_EQ(slow.state(4, 4), CellState::eUnloaded);
	}

	TEST(CellStreamer, DeactivatingBackToActivating) {
		auto budgets = testBudgets();
		budgets.activationBudget = 250us;
		budgets.groupMaxActors = 1u;
		auto rig = Rig { budgets };
		const auto id = rig.streamer.addSource(cell::StreamingSource {
			at(300.0, 0.0, 256.0), 8.0, 8.0, cell::StreamTarget::eActive, 0u
		});
		rig.step(60u);
		ASSERT_EQ(rig.state(5, 4), CellState::eActive);

		rig.streamer.updateSource(id, at(208.0, 0.0, 256.0));
		rig.step();
		ASSERT_EQ(rig.state(5, 4), CellState::eDeactivating);

		rig.streamer.updateSource(id, at(300.0, 0.0, 256.0));
		rig.step();
		EXPECT_EQ(rig.state(5, 4), CellState::eActivating);
		rig.step();
		EXPECT_EQ(rig.state(5, 4), CellState::eActivating);
		rig.step();
		EXPECT_EQ(rig.state(5, 4), CellState::eActive);
	}

	TEST(CellStreamer, ActiveCellsDoNotCountAsResidentBytes) {
		auto budgets = testBudgets();
		budgets.residentBytesBudget = 250uLL;
		budgets.maxCellRequests = 2u;
		auto rig = Rig { budgets };
		(void)rig.streamer.addSource(viewer(4, 4, 100.0, 100.0));
		rig.step(60u);

		for (const auto& [x, z] : { std::pair { 3, 4 }, std::pair { 5, 4 }, std::pair { 4, 3 }, std::pair { 4, 5 } }) {
			EXPECT_EQ(rig.state(x, z), CellState::eActive);
		}
	}

	TEST(CellStreamer, OverBudgetEvictsLowestPriorityInactive) {
		auto budgets = testBudgets();
		budgets.residentBytesBudget = 250uLL;
		budgets.minResidentSteps = 0u;
		auto rig = Rig { budgets };
		(void)rig.streamer.addSource(
			cell::StreamingSource { at(256.0, 0.0, 256.0), 100.0, 40.0, cell::StreamTarget::eLoaded, 0u }
		);

		for (u32 i = 0u; i < 30u; ++i) {
			rig.step();
			if (i >= 4u) {
				EXPECT_LE(rig.streamer.stats().residentBytes, 250uLL);
				EXPECT_EQ(rig.state(4, 4), CellState::eLoadedInactive);
			}
		}
	}

	TEST(CellStreamer, RejectedGroupMarksPartial) {
		auto rig = Rig {};
		rig.backend.rejectGroup = 2u;
		(void)rig.streamer.addSource(viewer(4, 4));
		rig.step(6u);
		EXPECT_EQ(rig.state(4, 4), CellState::eActive);
		EXPECT_TRUE(rig.streamer.flags(cell(4, 4)) & cell::CellFlag::ePartial);
	}

	TEST(CellStreamer, FailedLoadIsNotRetriedEveryStep) {
		auto rig = Rig {};
		rig.backend.failKeys.insert(cell(4, 4));
		(void)rig.streamer.addSource(viewer(4, 4, 10.0, 5.0));
		rig.step(100u);
		EXPECT_EQ(rig.state(4, 4), CellState::eUnloaded);
		EXPECT_TRUE(rig.streamer.flags(cell(4, 4)) & cell::CellFlag::eFailed);
		EXPECT_EQ(rig.countBeginLoads(cell(4, 4)), 1u);

		rig.backend.failKeys.clear();
		rig.streamer.resetFailure(cell(4, 4));
		rig.step(4u);
		EXPECT_EQ(rig.countBeginLoads(cell(4, 4)), 2u);
		EXPECT_EQ(rig.state(4, 4), CellState::eActive);
	}

	TEST(CellStreamer, CellKeptWhileAnySourceNeedsIt) {
		auto rig = Rig {};
		const auto first = rig.streamer.addSource(viewer(4, 4));
		const auto second = rig.streamer.addSource(viewer(4, 4));
		rig.step(8u);
		ASSERT_EQ(rig.state(4, 4), CellState::eActive);

		rig.streamer.removeSource(first);
		rig.step(20u);
		EXPECT_EQ(rig.state(4, 4), CellState::eActive);

		rig.streamer.removeSource(second);
		rig.step(20u);
		EXPECT_EQ(rig.state(4, 4), CellState::eUnloaded);
	}

	TEST(CellStreamer, TeleportCancelsOldAreaAndRequestsNearestFirst) {
		auto rig = Rig {};
		rig.backend.loadLatency = 5u;
		const auto id = rig.streamer.addSource(viewer(1, 1));
		rig.step();
		const auto begun = rig.backend.beginLoads.size();
		ASSERT_GT(begun, 1uz);

		rig.streamer.updateSource(id, at(540.0, 0.0, 540.0));
		rig.step();
		EXPECT_EQ(rig.backend.cancels.size(), begun);
		ASSERT_GT(rig.backend.beginLoads.size(), begun);
		EXPECT_EQ(rig.backend.beginLoads[begun], cell(8, 8));
	}

	TEST(CellStreamer, PriorityClassBeforeDistance) {
		auto budgets = testBudgets();
		budgets.maxCellRequests = 1u;
		auto rig = Rig { budgets };
		rig.backend.loadLatency = 5u;
		(void)rig.streamer.addSource(viewer(4, 4, 10.0, 5.0, 1u));
		(void)rig.streamer.addSource(viewer(0, 0, 10.0, 5.0, 0u));
		rig.step();
		ASSERT_EQ(rig.backend.beginLoads.size(), 1uz);
		EXPECT_EQ(rig.backend.beginLoads.front(), cell(0, 0));
	}

	TEST(CellStreamer, MaxResidentCellsHoldsRequests) {
		auto budgets = testBudgets();
		budgets.maxResidentCells = 4u;
		auto rig = Rig { budgets };
		(void)rig.streamer.addSource(viewer(4, 4));

		for (u32 i = 0u; i < 30u; ++i) {
			rig.step();
			u32 resident = 0u;
			for (s32 z = 0; z < 9; ++z) {
				for (s32 x = 0; x < 9; ++x) {
					const auto s = rig.state(x, z);
					resident += (s != CellState::eUnloaded && s != CellState::eRequested) ? 1u : 0u;
				}
			}
			EXPECT_LE(resident, 4u);
		}
		EXPECT_GT(rig.streamer.stats().perState[static_cast<u8>(CellState::eRequested)], 0u);
	}

	TEST(CellStreamer, TargetLoadedStopsBeforeActive) {
		auto rig = Rig {};
		auto source = viewer(4, 4);
		source.target = cell::StreamTarget::eLoaded;
		(void)rig.streamer.addSource(::hg::move(source));
		rig.step(8u);
		EXPECT_EQ(rig.state(4, 4), CellState::eLoadedInactive);
	}

	TEST(CellStreamer, PinnedCellNeverDeactivates) {
		auto rig = Rig {};
		const auto id = rig.streamer.addSource(viewer(4, 4));
		rig.step(8u);
		rig.streamer.pin(cell(4, 4));
		rig.streamer.removeSource(id);
		rig.step(30u);
		EXPECT_EQ(rig.state(4, 4), CellState::eActive);
		EXPECT_TRUE(rig.streamer.flags(cell(4, 4)) & cell::CellFlag::ePinned);

		rig.streamer.unpin(cell(4, 4));
		rig.step(30u);
		EXPECT_EQ(rig.state(4, 4), CellState::eUnloaded);
	}

	TEST(CellStreamer, BackendErrorIsDiagnosticNotThrow) {
		auto rig = Rig {};
		rig.backend.failKeys.insert(cell(4, 4));
		rig.backend.failKeys.insert(cell(5, 4));
		rig.backend.failKeys.insert(cell(3, 4));
		(void)rig.streamer.addSource(viewer(4, 4));
		EXPECT_NO_THROW(rig.step(10u));

		ASSERT_EQ(rig.sink.items().size(), 3uz);
		for (const auto& item : rig.sink.items()) {
			EXPECT_EQ(item.code()->key, "cell-load-failed");
		}
		for (const auto x : { 3, 4, 5 }) {
			EXPECT_EQ(rig.state(x, 4), CellState::eUnloaded);
			EXPECT_TRUE(rig.streamer.flags(cell(x, 4)) & cell::CellFlag::eFailed);
		}
	}

	TEST(CellStreamer, ReadsDoneFreesByteChargeWhileAssetsPend) {
	auto budgets = testBudgets();
	budgets.cellBytesInFlight = 20u;
	auto rig = Rig { budgets };
	rig.backend.holdAssets = true;
	rig.backend.acceptLimit = 2u;
	(void)rig.streamer.addSource(viewer(4, 4));
	rig.step();
	ASSERT_EQ(rig.backend.beginLoads.size(), 2uz);
	EXPECT_EQ(rig.streamer.stats().bytesInFlight, 20uLL);

	rig.step();
	EXPECT_EQ(rig.streamer.stats().bytesInFlight, 0uLL);
	for (const auto& key : rig.backend.beginLoads) {
		EXPECT_EQ(rig.streamer.state(key), CellState::eLoading);
	}

	rig.backend.acceptLimit = 4u;
	rig.step();
	EXPECT_EQ(rig.backend.beginLoads.size(), 4uz);
	for (const auto& key : rig.backend.beginLoads) {
		EXPECT_EQ(rig.streamer.state(key), CellState::eLoading);
	}
}

TEST(CellStreamer, ChargeFreedOnReadsDoneNeverUnderflows) {
	auto budgets = testBudgets();
	budgets.cellBytesInFlight = 20u;
	auto rig = Rig { budgets };
	rig.backend.holdAssets = true;
	rig.backend.acceptLimit = 2u;
	const auto id = rig.streamer.addSource(viewer(4, 4));
	rig.step(2u);
	ASSERT_EQ(rig.streamer.stats().bytesInFlight, 0uLL);

	/* Cancel after the charge was released. */
	rig.streamer.updateSource(id, at(0.0, 0.0, 0.0));
	rig.step();
	EXPECT_EQ(rig.backend.cancels.size(), 2uz);
	EXPECT_EQ(rig.streamer.stats().bytesInFlight, 0uLL);

	/* Complete after the charge was released. */
	auto other = Rig { budgets };
	other.backend.holdAssets = true;
	other.backend.acceptLimit = 2u;
	(void)other.streamer.addSource(viewer(4, 4));
	other.step(2u);
	other.backend.holdAssets = false;
	other.step();
	EXPECT_NE(other.streamer.state(other.backend.beginLoads.front()), CellState::eLoading);
	EXPECT_EQ(other.streamer.stats().bytesInFlight, 0uLL);
}

TEST(CellStreamer, SteadyClockIsMonotonic) {
		const auto clock = cell::SteadyStepClock {};
		const auto first = clock.now();
		EXPECT_GE(clock.now(), first);
	}

	TEST(CellStreamer, BudgetsAreThoseGiven) {
		auto budgets = testBudgets();
		budgets.activationBudget = 7ms;
		budgets.streamMargin = 48.0;
		budgets.minResidentSteps = 5u;
		budgets.groupMaxActors = 3u;
		auto rig = Rig { budgets };
		const auto& got = rig.streamer.budgets();
		EXPECT_EQ(got.activationBudget, 7ms);
		EXPECT_EQ(got.streamMargin, 48.0);
		EXPECT_EQ(got.minResidentSteps, 5u);
		EXPECT_EQ(got.groupMaxActors, 3u);
	}

	TEST(CellStreamer, NullBackendNeverLoads) {
		auto backend = cell::NullCellBackend {};
		const auto row = cell::ManifestRow { cell(0, 0), LevelGuid { 1u, u16 { 2u }, u16 { 2u }, 3uLL }, "cell", 10uLL, 1u, -10.f, 10.f };
		EXPECT_FALSE(backend.beginLoad(cell(0, 0), cell::ResidentSlot { 1u }, row, {}));
		backend.cancelLoad(cell::ResidentSlot { 1u });
		auto calls = 0u;
		backend.drainCompleted([&](cell::ResidentSlot, bool, u64) { ++calls; });
	backend.drainReadsDone([&](cell::ResidentSlot) { ++calls; });
		EXPECT_EQ(calls, 0u);
		EXPECT_EQ(backend.activateNextGroup(cell::ResidentSlot { 1u }, at(0.0, 0.0, 0.0)), cell::GroupOutcome::eNone);
		EXPECT_TRUE(backend.destroyNextMembers(cell::ResidentSlot { 1u }, 4u));
		EXPECT_TRUE(backend.release(cell::ResidentSlot { 1u }));
	}
}
