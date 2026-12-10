#pragma once

/** The watch scope is compiled in for debug and allocation gate builds only. */

namespace hg::engine::scheduler::fiber::self {
#if not defined(NDEBUG) || defined(HG_ALLOC_GATE)
	/**
	 * Marks the running task as inside a watched (allocation-sensitive) scope; nests.
	 * The counter lives on the fiber, or on the thread when there is no fiber.
	 */
	class WatchScope {
	public:
		WatchScope() noexcept;

	public:
		WatchScope(const WatchScope&) = delete;

		WatchScope(WatchScope&&) = delete;

	public:
		~WatchScope() noexcept;

	public:
		WatchScope& operator=(const WatchScope&) = delete;

		WatchScope& operator=(WatchScope&&) = delete;

	private:
		/** The counter this scope opened; closed through the same pointer wherever the fiber resumes. */
		unsigned int* _depth;
	};

	[[nodiscard]] bool watching() noexcept;
#else
	class WatchScope {
	public:
		constexpr WatchScope() noexcept {}

		/** User-provided so unused scope variables do not warn. */
		constexpr ~WatchScope() noexcept {}
	};

	[[nodiscard]] constexpr bool watching() noexcept {
		return false;
	}
#endif
}
