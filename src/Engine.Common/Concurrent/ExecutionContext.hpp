#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

#include "../Types.hpp"
#include "../Wrapper.hpp"

namespace hg::concurrent {
	/**
	 * Hooks to let layers below the scheduler identify and yield the current execution context.
	 *
	 * @details Fibers migrate between worker threads, so a thread identity is not stable across a park.
	 *	A member left null falls back to the plain thread behaviour.
	 */
	struct ExecutionContextHooks {
		/** Identity stable for the lifetime of the running fiber or plain thread, never zero */
		ptr<u64() noexcept> id = nullptr;

		/** Give other contexts the chance to progress (fiber yield or thread yield) */
		ptr<void()> relax = nullptr;
	};

	/**
	 * Installs the hooks, call before workers start; the hooks and the hooked functions must stay valid for the process lifetime.
	 */
	void installExecutionContextHooks(ref<const ExecutionContextHooks> hooks_) noexcept;

	/** Deleted: the hooks must outlive the process, a temporary would dangle */
	void installExecutionContextHooks(mref<const ExecutionContextHooks> hooks_) = delete;

	/**
	 * Identity of the current plain thread, ignoring any installed hook
	 */
	[[nodiscard]] u64 threadExecutionContextId() noexcept;

	/**
	 * Identity of the current fiber (when hooked) or thread
	 */
	[[nodiscard]] u64 executionContextId() noexcept;

	/**
	 * Lets other contexts progress; yields the fiber (when hooked) or the thread
	 */
	void relax();
}
