#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Resource;
import std;
#endif

namespace hg::engine::graphics {
	/**
	 * @details Defers destruction until the graphics timeline value that could last have read the item completed.
	 *	Protocol model: RetireQueue.tla beside this header.
	 *
	 *	An entry starts pending with `newest`, the highest frame id begun at `defer` time. extract() stamps it
	 *	once every frame up to `newest` has ended; the tag is the reserved timeline value read after that guard holds,
	 *	so every frame that could have read the item has reserved a value <= tag. Stamped entries are appended,
	 *	so the ripe list stays sorted by tag and only its head is popped. Items run outside the lock.
	 *
	 *	Locks: `_lock` guards frames and entry lists, `_stagedLock` guards the publish list. publishAll() calls
	 *	publish() under `_stagedLock` (publish may call defer, which takes `_lock`; never the reverse).
	 */
	class RetireQueue final :
		public resource::RetireSink {
	public:
		using this_type = RetireQueue;
		using item_type = std::move_only_function<void()>;

	private:
		struct Pending {
			item_type item;
			u64 owner;
			u64 newest;
		};

		struct Ripe {
			item_type item;
			u64 owner;
			u64 tag;
		};

	public:
		RetireQueue() = default;

		RetireQueue(ref<const this_type>) = delete;

		RetireQueue(mref<this_type>) = delete;

		~RetireQueue() override = default;

	private:
		mutable concurrent::SpinMutex _lock;
		u64 _lastId = 0uLL;
		// Frame ids begun and not yet ended, ascending.
		Vector<u64> _open;
		Vector<Pending> _pending;
		Vector<Ripe> _ripe;
		u64 _deferred = 0uLL;
		u64 _ran = 0uLL;
		bool _closed = false;
		// Threads running a taken batch, one entry per batch; drain(owner) waits for it to empty.
		Vector<std::thread::id> _running;
		// Threads inside drain(); their nested defers are accepted after close().
		Vector<std::thread::id> _draining;
		// Set before concurrent use; called outside the lock.
		std::function<void(const u64, const u64)> _observer;

		concurrent::SpinMutex _stagedLock;
		Vector<nmpt<resource::CopyOnWriteBase>> _staged;

	private:
		void settle(std::size_t ran_);

	public:
		/** Any thread. */
		void defer(mref<item_type> item_, const u64 owner_);

		void defer(mref<item_type> item_) override;

		void staged(nmpt<resource::CopyOnWriteBase> res_) override;

		void unstaged(nmpt<resource::CopyOnWriteBase> res_) override;

		/** @returns The frame id, monotonic. */
		[[nodiscard]] u64 begin();

		/** The frame submitted or failed. */
		void end(const u64 id_);

		/**
		 * Stamps ripe-guard pending entries (tag = reserved_(), read after the guard holds), then runs the heads
		 * with tag <= completed_.
		 */
		void extract(FnRef<u64()> reserved_, const u64 completed_);

		/** Device idle only: runs everything, including items the run items defer. */
		void drain();

		/**
		 * Device idle, the owner records no frame: runs the owner's entries, then waits until no batch is in flight,
		 * so an entry another thread's extract() already took has run before this returns.
		 * Calling it from inside a running item asserts in debug and does not wait (it would wait on itself).
		 */
		void drain(const u64 owner_);

		/** After the final drain; a later defer asserts in debug and runs the item at once, except one made by an item a drain() runs. */
		void close();

		/** Tick thread, first step of the queue's extract. */
		void publishAll();

		/** Inside a drain(), or closed: items must not wait on locks the draining thread may hold. */
		[[nodiscard]] bool draining() const noexcept;

		[[nodiscard]] u64 deferred() const;

		[[nodiscard]] u64 ran() const;

		/** Test hook, called per run. */
		void observe(std::function<void(const u64 tag_, const u64 completed_)> observer_);
	};
}
