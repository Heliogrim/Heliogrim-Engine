#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::scheduler::thread {
	/**
	 * The logical processors of this machine, grouped by the L3 cache they share.
	 */
	struct CacheTopology {
		/** CPU set ids per L3 cache, largest group first; equal sizes keep the order of Windows. */
		Vector<Vector<u32>> groups;

		/** Workers for the second group; 0 unless there are exactly two groups and each gets minWorkers_. */
		[[nodiscard]] u32 awayWorkers(const u32 workers_, const u32 minWorkers_) const noexcept;

		/** Reads SYSTEM_CPU_SET_INFORMATION records; empty off Windows. */
		[[nodiscard]] static CacheTopology fromCpuSets(const std::span<const std::byte> records_);

		/** The topology of this machine; empty if the system does not report it. */
		[[nodiscard]] static CacheTopology query();
	};
}
