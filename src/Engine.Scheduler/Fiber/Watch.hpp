#pragma once

#include "Fiber.hpp"

namespace hg::engine::scheduler::fiber::self {
	/**
	 * Marks the running task as inside a watched (allocation-sensitive) scope; nests.
	 * The counter lives on the fiber, or on the thread when there is no fiber.
	 */
	class WatchScope {
	public:
		WatchScope() noexcept;

		~WatchScope() noexcept;

		WatchScope(ref<const WatchScope>) = delete;

		WatchScope(WatchScope&&) = delete;

		ref<WatchScope> operator=(ref<const WatchScope>) = delete;

		ref<WatchScope> operator=(WatchScope&&) = delete;

	private:
		/** The counter this scope opened; closed through the same pointer wherever the fiber resumes. */
		ptr<u32> _depth;
	};

	[[nodiscard]] bool watching() noexcept;
}
