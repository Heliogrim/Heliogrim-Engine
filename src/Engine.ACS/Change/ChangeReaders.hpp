#pragma once

#include "ChangeKinds.hpp"
#include "ChangeReaderId.hpp"
#include "ChangeWish.hpp"
#include "KindReaders.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
import std;
#endif

namespace hg {
	class HierarchyComponent;
}

namespace hg::engine::acs {
	/** The registered readers and, per class of component, who wants it. Never locks a store. */
	class ChangeReaders {
	public:
		constexpr static u32 capacity = 32u;

		struct Added {
		public:
			ChangeReaderId id;
			// Stores have to fill their masks for it.
			bool fresh;
		};

	private:
		struct Reader {
		public:
			Vector<ChangeWish> wishes;
			u32 uses = 0u;
		};

		struct Kind {
		public:
			ptr<const MetaClass> meta = nullptr;
			KindReaders readers {};
		};

	private:
		// Lock order: the lock of a store, then this one. `add` releases it before the stores fill their masks.
		concurrent::SpinMutex _lck;
		std::array<Reader, capacity> _readers {};
		DenseMap<type_id, Kind> _kinds;
		std::atomic<u32> _registered = 0u;

	private:
		static void apply(ref<Kind> kind_, const u32 reader_, const std::span<const ChangeWish> wishes_) noexcept;

	public:
		/** @returns what `wishes_` want of a component of the class `meta_` */
		[[nodiscard]] static ChangeKinds wantedOf(
			const std::span<const ChangeWish> wishes_,
			ref<const MetaClass> meta_
		) noexcept;

		/** Equal wishes share one id, whatever their order. */
		[[nodiscard]] Added add(const std::span<const ChangeWish> wishes_);

		/** @returns whether that was the last use of the id, so stores have to drop their masks */
		bool remove(const ChangeReaderId reader_) noexcept;

		/** Ask under the lock of the store, else a new reader can miss a place. */
		[[nodiscard]] bool any() const noexcept {
			// Relaxed: a creator locking its store after `fill` sees the count, an earlier one leaves a place `fill` sees.
			return _registered.load(std::memory_order::relaxed) != 0u;
		}

		/** @param out_ one empty entry per component */
		void wantedBy(const std::span<const ptr<HierarchyComponent>> components_, const std::span<KindReaders> out_);
	};
}
