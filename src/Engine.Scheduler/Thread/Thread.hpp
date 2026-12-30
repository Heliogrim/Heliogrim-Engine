#pragma once

#include <assert.h>
#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::scheduler::thread {
	using thread_id = std::conditional_t<sizeof(std::thread::id) == sizeof(u64), u64, u32>;
	typedef u64 affinity_mask;

	typedef std::thread* thread_handle;

	inline constexpr u32 noWorkerSlot = ~0u;

	enum priority: u8 {
		eTimeCritical = 127u,
		eHigh = 32u,
		eNormal = 8u,
		eLow = 0u
	};

	class Thread final {
	public:
		/**
		 * Default constructor
		 *
		 * @author Julius
		 * @date 14.11.2020
		 */
		Thread();

		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 14.11.2020
		 */
		~Thread();

		/**
		 * Starts this
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @param [in,out] fnc_ The function.
		 * @param [in]     args_ If non-null, the arguments.
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		[[nodiscard]] bool start(const std::function<void(void*)>& fnc_, IN void* args_);

		/**
		 * Joins this
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		[[nodiscard]] bool join();

		/**
		 * Destroys this
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		bool destroy();

		/**
		 * Gets the identifier
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @returns The identifier.
		 */
		[[nodiscard]] thread_id getId() const noexcept;

		/**
		 * Sets an affinity
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @param  mask_ The mask.
		 *
		 * @returns An affinity_mask.
		 */
		affinity_mask setAffinity(affinity_mask mask_);

		/**
		 * Prefers the given CPU sets for this thread; the system may still run it elsewhere.
		 *
		 * @returns False if the system refuses, and always off Windows.
		 */
		[[nodiscard]] bool setCpuSets(const std::span<const u32> ids_);

		/**
		 * Sets a priority
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @param  priority_ The priority.
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		bool setPriority(priority priority_);

		/**
		 * Sets a name
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @param  name_ The name.
		 */
		void setName(cstr name_);

	private:
		thread_handle _handle;
	};

	namespace self {
		/**
		 * Marks the calling (plain, non-fiber) thread as affine; affine threads must never wait on fiber results.
		 */
		void markAffine(bool affine_) noexcept;

		[[nodiscard]] bool isAffine() noexcept;

		/**
		 * Marks the calling thread as a scheduler worker; pushes from workers skip the wake.
		 */
		void markWorker(bool worker_) noexcept;

		[[nodiscard]] bool isWorker() noexcept;

		/**
		 * Sets the dense worker slot of the calling thread (`noWorkerSlot` clears it).
		 */
		void setWorkerSlot(const u32 slot_) noexcept;

		/**
		 * Dense slot `0 .. getWorkerCount()-1` on a scheduler worker, `noWorkerSlot` elsewhere.
		 * Do not keep the result across a fiber suspend; the fiber may resume on another worker.
		 */
		[[nodiscard]] u32 workerSlot() noexcept;

		/**
		 * Applies the priority to the calling thread.
		 */
		bool setPriority(priority priority_) noexcept;

		/**
		 * Yields this
		 *
		 * @author Julius
		 * @date 14.11.2020
		 */
		void yield();

		/**
		 * Sleep for
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @param  milliseconds_ The milliseconds.
		 */
		void sleepFor(u64 milliseconds_);

		/**
		 * Gets the identifier
		 *
		 * @author Julius
		 * @date 14.11.2020
		 *
		 * @returns The identifier.
		 */
		[[nodiscard]] thread_id getId() noexcept;

		/**
		 * Get the process thread index
		 *  Warning: This is not guaranteed unique. It is just intended for speedup purpose using sparse start indexes for mapped access.
		 *
		 * @author Julius
		 * @date 17.11.2021
		 *
		 * @returns The index of this thread.
		 */
		[[nodiscard]] u64 getIdx() noexcept;
	}

	/**
	 * Gets native thread count
	 *
	 * @author Julius
	 * @date 14.11.2020
	 *
	 * @returns The native thread count.
	 */
	u32 getNativeThreadCount();
}
