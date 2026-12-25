#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Cell;
import Engine.Common;
import Engine.Level;
#endif

namespace hg::test {
	[[nodiscard]] inline math::WorldPosition at(const f64 x_, const f64 y_, const f64 z_) noexcept {
		return math::WorldPosition { math::dvec3 { x_, y_, z_ } };
	}

	class FakeStepClock final : public engine::cell::StepClock {
	private:
		std::chrono::nanoseconds _now {};

	public:
		[[nodiscard]] std::chrono::nanoseconds now() const noexcept override {
			return _now;
		}

		void advance(const std::chrono::nanoseconds by_) noexcept {
			_now += by_;
		}
	};

	/**
	 * Loads complete `loadLatency` drains after `beginLoad`; each published group advances the clock by `groupCost`.
	 */
	class FakeCellBackend final : public engine::cell::CellBackend {
	private:
		struct Cell {
			engine::cell::CellKey key;
			u32 beganAtDrain;
			bool loading;
			u32 groupsPublished;
			u32 membersLeft;
			u32 releaseCalls;
		};

	public:
		explicit FakeCellBackend(ref<FakeStepClock> clock_) noexcept :
			_clock(clock_) {}

	private:
		ref<FakeStepClock> _clock;
		u32 _drains = 0u;
		DenseMap<engine::cell::ResidentSlot, Cell> _cells;

	public:
		u32 loadLatency = 1u;
		u32 groupsPerCell = 2u;
		u32 membersPerCell = 4u;
		u32 releaseCallsNeeded = 1u;
		/* The cell never completes, like pending assets. */
		bool holdAssets = false;
		/* Reported as the io gate's byte count. */
		u64 ioBytes = 0uLL;

		/* 1-based index of the group answered with eRejected, 0 = none. */
		u32 rejectGroup = 0u;
		u32 acceptLimit = std::numeric_limits<u32>::max();
		std::chrono::nanoseconds groupCost = std::chrono::microseconds { 300 };
		DenseSet<engine::cell::CellKey> failKeys;
		DenseSet<engine::cell::CellKey> refuseKeys;

		Vector<engine::cell::CellKey> beginLoads;
		Vector<engine::cell::ResidentSlot> beginSlots;
		Vector<engine::cell::ResidentSlot> cancels;
		bool slotReusedBeforeRelease = false;

	public:
		bool beginLoad(
			const engine::cell::CellKey key_,
			const engine::cell::ResidentSlot slot_,
			ref<const engine::cell::ManifestRow>,
			ref<const math::vec3>
		) override {
			if (beginLoads.size() >= acceptLimit || refuseKeys.contains(key_)) {
				return false;
			}

			slotReusedBeforeRelease = slotReusedBeforeRelease || _cells.contains(slot_);
			_cells.insert_or_assign(slot_, Cell { key_, _drains, true, 0u, membersPerCell, 0u });
			beginLoads.push_back(key_);
			beginSlots.push_back(slot_);
			return true;
		}

		void cancelLoad(const engine::cell::ResidentSlot slot_) override {
			cancels.push_back(slot_);
			const auto it = _cells.find(slot_);
			if (it != _cells.end()) {
				it->second.loading = false;
			}
		}

		void drainCompleted(const FnRef<void(engine::cell::ResidentSlot, bool, u64)> fn_) override {
			++_drains;
			for (auto& [slot, cell] : _cells) {
				if (cell.loading && not holdAssets && _drains - cell.beganAtDrain >= loadLatency) {
					cell.loading = false;
					fn_(slot, not failKeys.contains(cell.key), 100uLL);
				}
			}
		}

		u64 bytesInFlight() const noexcept override {
			return ioBytes;
		}

		engine::cell::GroupOutcome activateNextGroup(
			const engine::cell::ResidentSlot slot_,
			ref<const math::WorldPosition>
		) override {
			auto& cell = _cells.at(slot_);
			if (cell.groupsPublished >= groupsPerCell) {
				return engine::cell::GroupOutcome::eNone;
			}

			_clock.advance(groupCost);
			++cell.groupsPublished;
			return cell.groupsPublished == rejectGroup ? engine::cell::GroupOutcome::eRejected :
				engine::cell::GroupOutcome::ePublished;
		}

		bool destroyNextMembers(const engine::cell::ResidentSlot slot_, const u32 maxActors_) override {
			auto& cell = _cells.at(slot_);
			cell.groupsPublished = 0u;
			cell.membersLeft -= std::min(cell.membersLeft, maxActors_);
			return cell.membersLeft == 0u;
		}

		bool release(const engine::cell::ResidentSlot slot_) override {
			auto& cell = _cells.at(slot_);
			if (++cell.releaseCalls < releaseCallsNeeded) {
				return false;
			}

			_cells.erase(slot_);
			return true;
		}
	};
}
