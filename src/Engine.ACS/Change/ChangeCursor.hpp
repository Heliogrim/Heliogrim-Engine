#pragma once

#include "ChangeKinds.hpp"
#include "ChangeNumber.hpp"
#include "ChangeReaderId.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg {
	class HierarchyComponent;
}

namespace hg::engine::acs {
	/** What one reader has seen, and its buffers. One per reader and scene; one fiber at a time. */
	class ChangeCursor {
		friend class Registry;

	public:
		explicit ChangeCursor(const ChangeReaderId reader_) noexcept;

	private:
		/** A component of an actor that is visited as a whole. */
		struct ChangedComponent {
		public:
			u32 depth = 0u;
			ptr<HierarchyComponent> component = nullptr;
			ChangeKinds kinds {};
		};

		ChangeReaderId _reader;
		ChangeNumber _seen {};
		// Before the first read everything is new to it, whatever `_seen` holds.
		bool _read = false;
		// Scratch for visiting shared actors.
		Vector<ChangedComponent> _family {};

	public:
		/**
		 * Leaves out everything up to `number_`, such as the reader's own writes. Never goes back.
		 * No-op before the first read, which reports everything.
		 */
		void skipTo(const ChangeNumber number_) noexcept;

	public:
		/** Test-only: as if the cursor had read up to `number_`. */
		void debugReadUpTo(const ChangeNumber number_) noexcept;
	};
}
