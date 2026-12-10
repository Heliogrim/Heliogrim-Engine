#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	class UiQueue final {
	public:
		UiQueue();

		UiQueue(ref<const UiQueue>) = delete;

		~UiQueue();

	private:
		concurrent::SpinMutex _mtx;
		concurrent::SpinMutex _drainMtx;
		std::atomic<std::thread::id> _drainThread;

		Vector<std::function<void()>> _pending;
		Vector<std::pair<u64, std::function<void()>>> _tickers;
		u64 _nextId;
		bool _closed;

	public:
		/** Test seam: called by clear() once it found a drain running and is about to wait for it. */
		std::function<void()> onClearBlocked;

	public:
		/** Thread-safe; dropped after clear() */
		void post(mref<std::function<void()>> fn_);

		/** Returns 0 without registering after clear() */
		[[nodiscard]] u64 addTicker(mref<std::function<void()>> fn_);

		void removeTicker(const u64 id_);

		void drain();

		/** Closes the queue for good; never call from inside a ticker */
		void clear();

	public:
		[[nodiscard]] static ref<UiQueue> get();
	};
}
