#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine::scheduler {
	// Test hook: counts a task into a lane's depth without inserting it, as a push between its count and its insert.
	struct ScheduleTestAccess {
		static void countWithoutInsert(
			ref<Schedule> schedule_, const Lane lane_, const CacheGroup group_ = CacheGroup::eFirst
		) {
			// A Frame task of the second group has its own queue behind the lanes.
			const auto queue = lane_ == Lane::eFrame && group_ == CacheGroup::eSecond ? 3uLL : static_cast<u64>(lane_);
			schedule_._depth[queue].fetch_add(1uLL, std::memory_order::acq_rel);
		}

		// Sets the last start of a lower lane (0 = Interactive, 1 = Background).
		static void setLastStart(ref<Schedule> schedule_, const u64 lowerIdx_, const Schedule::time_point at_) {
			schedule_._lastStart[lowerIdx_].store(at_.time_since_epoch().count(), std::memory_order::relaxed);
		}

		// The floor reference setup stamps for both lower lanes.
		static Schedule::time_point setupStamp(ref<const Schedule> schedule_) {
			const auto ticks = schedule_._lastStart[0].load(std::memory_order::relaxed);
			return Schedule::time_point { Schedule::time_point::duration { ticks } };
		}

		// Test hook: a parked worker without its thread.
		static void countParked(ref<Schedule> schedule_, const CacheGroup group_) {
			schedule_._parked[static_cast<u64>(group_)].fetch_add(1uL, std::memory_order::seq_cst);
		}

		static u32 parked(ref<const Schedule> schedule_, const CacheGroup group_) {
			return schedule_._parked[static_cast<u64>(group_)].load(std::memory_order::seq_cst);
		}

		static u32 idle(ref<const Schedule> schedule_, const CacheGroup group_) {
			return schedule_._idle[static_cast<u64>(group_)].load(std::memory_order::seq_cst);
		}
	};
}

namespace hg::test {
	inline non_owning_rptr<const engine::scheduler::task::TaskDelegate> makeTask(const engine::scheduler::Lane lane_) {
		return engine::scheduler::task::make_task([] {}, lane_);
	}

	inline non_owning_rptr<const engine::scheduler::task::TaskDelegate> popAt(
		ref<engine::scheduler::Schedule> schedule_,
		const std::chrono::steady_clock::time_point now_
	) {
		non_owning_rptr<const engine::scheduler::task::TaskDelegate> out = nullptr;
		engine::scheduler::Lane lane {};
		return schedule_.pop(now_, out, lane) ? out : nullptr;
	}
}
