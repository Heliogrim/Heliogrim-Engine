#pragma once

#include "ChangeNumber.hpp"
#include "StoredNumber.hpp"
#include "../Handle/Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class HierarchyComponent;
}

namespace hg::engine::acs {
	/** The components that teleported lately, so a reader does not interpolate across the jump. */
	class TeleportList {
	public:
		// Up to three change numbers per step and two per frame, and a frame without a step adds numbers too.
		constexpr static u32 window = 256u;
		static_assert(window >= changeWindow);

	private:
		struct Entry {
			ComponentSerial serial;
			ChangeNumber number;
		};

		// Setters record from parallel tick stages.
		mutable concurrent::SpinMutex _lck;
		DenseMap<Uid, Vector<Entry>> _entries;
		// Entries over all actors, so a reader of an empty list skips the lock.
		std::atomic<u32> _count = 0u;

	public:
		void record(const ChangeNumber number_, const Uid actor_, const ComponentSerial serial_);

		/** Drops entries older than the window; sync points only. */
		void prune(const ChangeNumber now_);

		/**
		 * Whether the component or one above it teleported after `seen_`; always true for a reader further
		 * behind than the window.
		 */
		[[nodiscard]] bool teleportedSince(
			ref<const HierarchyComponent> component_,
			const ChangeNumber seen_,
			const ChangeNumber now_
		) const;
	};
}
