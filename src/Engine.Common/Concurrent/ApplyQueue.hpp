#pragma once

#include "SpinLock.hpp"
#include "WithLock.hpp"
#include "../Wrapper.hpp"
#include "../Collection/Vector.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import std;
#endif

namespace hg::concurrent {
	/**
	 * Changes submitted by any thread and applied by the one consumer which owns the changed state.
	 */
	template <typename Change_>
	class ApplyQueue final {
	public:
		ApplyQueue() noexcept = default;

		ApplyQueue(ref<const ApplyQueue>) = delete;

		ApplyQueue(mref<ApplyQueue>) = delete;

		~ApplyQueue() = default;

	public:
		ref<ApplyQueue> operator=(ref<const ApplyQueue>) = delete;

		ref<ApplyQueue> operator=(mref<ApplyQueue>) = delete;

	private:
		SpinMutex _mtx;
		Vector<Change_> _queued;
		// Owned by the consumer outside the lock.
		Vector<Change_> _batch;
		std::atomic_size_t _count { 0 };
		bool _closed { false };

	public:
		/**
		 * Returns false if closed; change_ is not moved from then.
		 */
		[[nodiscard]] bool submit(mref<Change_> change_) {
			auto lock = SpinLock { _mtx };
			if (_closed) {
				return false;
			}

			_queued.push_back(std::move(change_));
			++_count;
			return true;
		}

		/**
		 * One consumer only; the caller ensures it. Not callable from inside each_.
		 * A throwing each_ releases the rest of the batch.
		 */
		template <typename Fn_>
		void apply(Fn_&& each_) {
			if (_count.load() == 0) {
				return;
			}

			withLock(
				_mtx,
				[&] {
					assertd(_batch.empty());
					_batch.swap(_queued);
				}
			);

			const auto release = [this, taken = _batch.size()] {
				_batch.clear();
				_count.fetch_sub(taken);
			};

			try {
				for (auto& change : _batch) {
					each_(std::move(change));
				}
			} catch (...) {
				release();
				throw;
			}

			release();
		}

		/**
		 * Refuses further changes, then applies the rest under the rules of apply().
		 */
		template <typename Fn_>
		void close(Fn_&& each_) {
			withLock(_mtx, [&] { _closed = true; });
			apply(std::forward<Fn_>(each_));
		}

		/**
		 * Refuses further changes, then drops the queued ones. A running batch goes on.
		 * Callable by any thread, also inside each_.
		 */
		void discard() {
			auto dropped = Vector<Change_> {};
			withLock(
				_mtx,
				[&] {
					_closed = true;
					dropped.swap(_queued);
				}
			);

			const auto taken = dropped.size();
			dropped.clear();
			_count.fetch_sub(taken);
		}

		/**
		 * True until every accepted change is destroyed; false is final only after close() or discard().
		 */
		[[nodiscard]] bool pending() const noexcept {
			return _count.load() != 0;
		}
	};
}
