#pragma once

#include <cassert>
#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::scheduler::thread {
	using thread_id = std::conditional_t<sizeof(std::thread::id) == sizeof(u64), u64, u32>;
	typedef u64 affinity_mask;

	typedef std::thread* thread_handle;

	enum priority: u8 {
		eTimeCritical = 127u,
		eHigh = 32u,
		eNormal = 8u,
		eLow = 0u
	};

	class Thread final {
	public:
		Thread();

		~Thread();

		[[nodiscard]] bool start(const std::function<void(void*)>& fnc_, IN void* args_);

		[[nodiscard]] bool join();

		bool destroy();

		[[nodiscard]] thread_id getId() const noexcept;

		affinity_mask setAffinity(affinity_mask mask_);

		bool setPriority(priority priority_);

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
		 * Applies the priority to the calling thread.
		 */
		bool setPriority(priority priority_) noexcept;

		void yield();

		void sleepFor(u64 milliseconds_);

		[[nodiscard]] thread_id getId() noexcept;

		/**
		 * Get the process thread index
		 *  Warning: This is not guaranteed unique. It is just intended for speedup purpose using sparse start indexes for mapped access.
		 *
		 * @returns The index of this thread.
		 */
		[[nodiscard]] u64 getIdx() noexcept;
	}

	u32 getNativeThreadCount();
}
