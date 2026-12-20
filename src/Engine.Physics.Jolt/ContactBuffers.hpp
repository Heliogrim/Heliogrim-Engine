#pragma once

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
import std;
#endif

namespace hg::engine::physics {
	struct ActivationRecord {
		BodyHandle body;
		bool active;
	};

	/**
	 * Per-writer record buffers of one step; `Record_` is `ContactRecord` or `ActivationRecord`.
	 *
	 * A scheduler worker writes the slot of its dense worker slot without a lock; the Debug build asserts that one thread owns it.
	 * Every other thread (the stepping caller, Jolt's own pool) shares the one extra slot under a spin lock; no callback suspends.
	 * Counters are plain integers owned by their slot and summed in `drain`, which is single-threaded and runs outside `Update`.
	 */
	template <typename Record_>
	class ContactBuffers final {
	public:
		explicit ContactBuffers(const u32 workers_, const u32 cap_ = 65'536u);

		ContactBuffers(ref<const ContactBuffers>) = delete;

		~ContactBuffers() noexcept;

	public:
		ref<ContactBuffers> operator=(ref<const ContactBuffers>) = delete;

	private:
		struct Slot {
		public:
			Vector<Record_> records;
			u64 overflow = 0uLL;
			#if not defined(NDEBUG)
			/** Single-writer check of a worker slot; not used on the extra slot, which has many writers by design. */
			std::thread::id owner;
			#endif
		};

	private:
		u32 _workers;
		u32 _cap;
		Vector<Slot> _slots;
		concurrent::UnfairSpinLock _extraLock;

	public:
		/**
		 * Appends one record to the slot of the calling thread; past the cap the record is dropped and counted.
		 */
		void push(ref<const Record_> record_) noexcept;

		/**
		 * Appends every record to `out_`, clears the slots and returns the number of dropped records since the last drain.
		 */
		[[nodiscard]] u64 drain(ref<Vector<Record_>> out_);

		[[nodiscard]] u32 cap() const noexcept;
	};

	extern template class ContactBuffers<ContactRecord>;

	extern template class ContactBuffers<ActivationRecord>;
}
