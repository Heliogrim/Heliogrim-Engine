#pragma once

/* Jolt stays textual and has to precede every import in a TU (`import std;` forbids std headers after it). */
#include <Jolt/Jolt.h>

#include <Jolt/Core/TempAllocator.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	/**
	 * Temp allocator of one world: a persistent LIFO block, with `JPH::Allocate` as fallback when the block is full.
	 *
	 * Allocate and Free are called by the stepping context and by Jolt jobs (here: fibers on any worker), never
	 * concurrently: Jolt orders them through job dependencies (Jolt/Core/TempAllocator.h). So the members are plain,
	 * with no lock, no `thread_local` and no thread id. `beginStep`, `endStep`, `overflowCount` and `peakBytes`
	 * belong to the stepping context, outside `Update`.
	 */
	class PhysicsTempAllocator final :
		public JPH::TempAllocator {
	public:
		using this_type = PhysicsTempAllocator;

	public:
		explicit PhysicsTempAllocator(const u64 blockBytes_);

		PhysicsTempAllocator(ref<const this_type>) = delete;

		PhysicsTempAllocator(mref<this_type>) = delete;

		~PhysicsTempAllocator() override;

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	private:
		ptr<u8> _base;
		u64 _size;
		u64 _top;
		u64 _peak;

		u64 _overflowCount;
		u64 _stepOverflowCount;
		u64 _stepOverflowBytes;
		/** Fallback blocks not yet freed; zero again once every Update returned. */
		u64 _liveFallbacks;

	public:
		[[nodiscard]] ptr<void> Allocate(const u32 size_) override;

		void Free(const ptr<void> address_, const u32 size_) override;

	public:
		/** Resets the per-step fallback tally. */
		void beginStep() noexcept;

		/** Warns once if this step fell back to `JPH::Allocate`. */
		void endStep();

	public:
		/** Fallback allocations over the lifetime of the allocator. */
		[[nodiscard]] u64 overflowCount() const noexcept;

		/** Highest block usage in bytes ever reached. */
		[[nodiscard]] u64 peakBytes() const noexcept;

	};
}
