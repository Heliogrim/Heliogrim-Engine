#pragma once

#include <Engine.Common/Sal.hpp>

#include "Fiber.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::scheduler::fiber {
	/**
	 * Global overflow list of idle fibers; each worker holds a lock-free `Local` list in front of it.
	 * Idle fibers are retained at most `globalCap + localCap` per Local (worker).
	 * Each Local is trimmed to `reserve` when its worker idles; the global list itself is never trimmed.
	 */
	class FiberPool {
	public:
		using value_type = FiberPool;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

		constexpr static u32 localCap = 64;
		constexpr static u32 batch = 32;
		/** Fibers a worker keeps when it idles */
		constexpr static u32 reserve = 8;

	public:
		/** Owner-only free list: no lock, no atomic; drains into the pool on destruction. */
		class Local {
		public:
			explicit Local(ref<FiberPool> pool_) noexcept;

			Local(ref<const Local>) = delete;

			Local(mref<Local>) noexcept = delete;

			~Local();

		public:
			ref<Local> operator=(ref<const Local>) = delete;

			ref<Local> operator=(mref<Local>) noexcept = delete;

		private:
			ptr<FiberPool> _pool;
			u32 _count;
			std::array<ptr<Fiber>, localCap> _fibers;

		public:
			/** Pops the newest local fiber, refills a batch from the pool, or creates one */
			[[nodiscard]] ptr<Fiber> acquire();

			/** Pushes a finished fiber; a full list spills its oldest half to the pool first */
			void release(_In_ mref<ptr<Fiber>> fiber_);

			/** Spills all but the newest `reserve` fibers to the pool; called when the worker runs out of work */
			void idle() noexcept;
		};

	public:
		/**
		 * Constructor
		 *
		 * @author Julius
		 * @date 21.10.2021
		 *
		 * @param  globalCap_ (Optional) The capacity of the global list; 0 selects native thread count * localCap.
		 */
		explicit FiberPool(_In_opt_ size_t globalCap_ = 0uL);

		/**
		 * Copy Constructor
		 *
		 * @author Julius
		 * @date 21.10.2021
		 */
		FiberPool(const_reference_type) = delete;

		/**
		 * Move Constructor
		 *
		 * @author Julius
		 * @date 21.10.2021
		 */
		FiberPool(mref<value_type>) noexcept = delete;

		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 21.10.2021
		 */
		~FiberPool();

	public:
		/**
		 * Copy Assignment operator
		 *
		 * @author Julius
		 * @date 21.10.2021
		 *
		 * @returns A shallow copy of this.
		 */
		reference_type operator=(const_reference_type) = delete;

		/**
		 * Move Assignment operator
		 *
		 * @author Julius
		 * @date 21.10.2021
		 *
		 * @returns A shallow copy of this.
		 */
		reference_type operator=(mref<FiberPool>) noexcept = delete;

	public:
		/**
		 * Tidies this
		 *
		 * @author Julius
		 * @date 22.10.2021
		 */
		void tidy();

	private:
		concurrent::SpinMutex _mtx;
		Vector<ptr<Fiber>> _free;
		size_t _cap;
		std::atomic<u64> _created;

	public:
		/** Fibers created over the lifetime of this pool */
		[[nodiscard]] u64 created() const noexcept;

	protected:
		[[nodiscard]] _Success_(return != nullptr) ptr<Fiber> acquireNew() noexcept;

	private:
		/** Moves up to out_.size() fibers from the global list into out_ (one locked batch) */
		[[nodiscard]] u32 refill(std::span<ptr<Fiber>> out_) noexcept;

		/** Appends in_ to the global list up to its capacity (one locked batch) and destroys the rest */
		void spill(std::span<const ptr<Fiber>> in_) noexcept;
	};
}
