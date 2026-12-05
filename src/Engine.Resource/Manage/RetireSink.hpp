#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::resource {
	/**
	 * Publish-list entry: a resource that may hold a staged value.
	 */
	class CopyOnWriteBase {
	public:
		virtual ~CopyOnWriteBase() = default;

		/**
		 * Called by extract only; must never block.
		 *
		 * @returns true when nothing remains staged (published or nothing staged); false when the lock was
		 *  contended and a value stays staged, so the publish list keeps this entry while false is returned.
		 */
		[[nodiscard]] virtual bool publish() = 0;
	};

	/**
	 * Receives replaced values and tracks resources with a staged value (implemented by the graphics retire queue).
	 */
	class RetireSink {
	public:
		virtual ~RetireSink() = default;

		/** Any thread. */
		virtual void defer(mref<std::move_only_function<void()>> item_) = 0;

		/** Add to the publish list (idempotent). */
		virtual void staged(nmpt<CopyOnWriteBase> res_) = 0;

		/** Remove from the publish list (destructor). */
		virtual void unstaged(nmpt<CopyOnWriteBase> res_) = 0;
	};
}
