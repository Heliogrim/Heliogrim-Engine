#pragma once

#include "Fiber.hpp"
#include "../Waitable/ParkQueue.hpp"

namespace hg::engine::scheduler {
	enum class SwitchEvent : u8 {
		eResume,
		eSuspendPark,
		eSuspendYield,
		eSuspendDone
	};

	using TraceSwitchHook = void (*)(SwitchEvent, ptr<fiber::Fiber>);

	/**
	 * Null when no capture runs. Atomic because it is installed and cleared while workers run; read relaxed at call sites
	 * (a stale null or non-null for one switch is harmless, the hook itself is immutable code).
	 */
	extern std::atomic<TraceSwitchHook> traceSwitchHook;

	/**
	 * The fiber's embedded node (fiber set), or this plain thread's node (fiber null).
	 * Callers arm the node, push it into a queue, then call park().
	 */
	[[nodiscard]] ref<ParkNode> currentParkNode() noexcept;

	/**
	 * Fiber: yields to the worker and returns once unparked. Thread: blocks on threadFlag.
	 * Leaves node_ in eIdle.
	 */
	void park(ref<ParkNode> node_);

	// Callers must read node_.next before calling this; the waiter may reuse the node immediately.
	void unpark(ref<ParkNode> node_) noexcept;

	#ifdef _DEBUG
	namespace worker {
		using PostSwitchHook = void(*)(ptr<fiber::Fiber>);
		extern PostSwitchHook debugPostSwitchHook;
	}
	#endif
}
