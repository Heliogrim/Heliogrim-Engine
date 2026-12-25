#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Cell;
import Engine.Common;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Resource.Package;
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
			bool readsReported = false;
		};

	private:
		ref<FakeStepClock> _clock;
		u32 _drains = 0u;
		DenseMap<engine::cell::ResidentSlot, Cell> _cells;

	public:
		explicit FakeCellBackend(ref<FakeStepClock> clock_) noexcept :
			_clock(clock_) {}

	public:
		u32 loadLatency = 1u;
		u32 groupsPerCell = 2u;
		u32 membersPerCell = 4u;
		u32 releaseCallsNeeded = 1u;
	/* Reads finish after loadLatency but the cell never completes, like pending assets. */
	bool holdAssets = false;

		/* 1-based index of the group answered with eRejected, 0 = none. */
		u32 rejectGroup = 0u;
		u32 acceptLimit = std::numeric_limits<u32>::max();
		std::chrono::nanoseconds groupCost = std::chrono::microseconds { 300 };
		DenseSet<engine::cell::CellKey> failKeys;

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
			if (beginLoads.size() >= acceptLimit) {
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

		void drainCompleted(FnRef<void(engine::cell::ResidentSlot, bool, u64)> fn_) override {
			++_drains;
			for (auto& [slot, cell] : _cells) {
				if (cell.loading && not holdAssets && _drains - cell.beganAtDrain >= loadLatency) {
					cell.loading = false;
					fn_(slot, not failKeys.contains(cell.key), 100uLL);
				}
			}
		}

		void drainReadsDone(FnRef<void(engine::cell::ResidentSlot)> fn_) override {
		for (auto& [slot, cell] : _cells) {
			if (cell.loading && not cell.readsReported && _drains - cell.beganAtDrain >= loadLatency) {
				cell.readsReported = true;
				fn_(slot);
			}
		}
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

	/**/

	struct DensityMix {
		u32 sparseActors = 3u;
		u32 denseActors = 600u;
		f32 denseShare = 0.1f;
	};

	struct SyntheticCellSetDesc {
		s32 leavesX = 13;
		s32 leavesZ = 13;
		f64 leafSize = 256.0;
		f32 caveShare = 0.25f;
		u32 seed = 42u;
		DensityMix density;
	};

	/* Packages on disk, opened through the real storage system. */
	class PackageStore {
	public:
		explicit PackageStore(std::filesystem::path scratch_);

		~PackageStore();

	private:
		struct Impl;
		uptr<Impl> _impl;

	public:
		/* False when the commit was refused. */
		[[nodiscard]] bool mutate(const std::filesystem::path& file_, const std::function<bool(engine::resource::ReadWritePackage&)>& fn_);

		/* False when the archive could not be queried. */
		[[nodiscard]] bool read(
			const std::filesystem::path& file_,
			const engine::resource::ArchiveGuid& guid_,
			const std::function<void(engine::resource::Archive&)>& fn_
		);
	};

	/* Removes its directory on destruction. */
	struct TempCellSet {
		std::filesystem::path root;
		engine::cell::CellManifest manifest;
		Vector<engine::cell::ManifestRow> rows;

		TempCellSet() = default;
		TempCellSet(TempCellSet&& other_) noexcept;
		TempCellSet(const TempCellSet&) = delete;
		~TempCellSet();
	};

	[[nodiscard]] std::filesystem::path makeTempDir(std::string_view name_);

	[[nodiscard]] inline std::filesystem::path manifestPath(const TempCellSet& cells_) {
		return cells_.root / "cells.hgpkg";
	}

	[[nodiscard]] TempCellSet makeSyntheticCellSet(const SyntheticCellSetDesc& desc_);
}
