#pragma once

#include "PollRate.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	class BindingScheduler;
	class Widget;
}

namespace hg::engine::reflow {
	/* Owned by its widget, one per slot. */
	class BindingBase :
		public std::enable_shared_from_this<BindingBase> {
	private:
		friend class BindingScheduler;
		friend class Widget;

	protected:
		BindingBase(ref<Widget> widget_, const StringView slot_) noexcept;

	public:
		BindingBase(ref<const BindingBase>) = delete;

		BindingBase(mref<BindingBase>) = delete;

		virtual ~BindingBase();

	public:
		ref<BindingBase> operator=(ref<const BindingBase>) = delete;

		ref<BindingBase> operator=(mref<BindingBase>) = delete;

	private:
		ptr<Widget> _widget;
		StringView _slot;

		ptr<BindingScheduler> _scheduler = nullptr;
		Opt<std::chrono::steady_clock::time_point> _next = None;
		u32 _order = 0u;
		bool _queued = false;

		bool _missing = false;

	public:
		[[nodiscard]] StringView slot() const noexcept;

	public:
		/* From a signal; queues it once when mounted. */
		void markDue();

	protected:
		/* False once a read or a slot write has replaced or unmounted the binding. */
		[[nodiscard]] bool isAttached() const noexcept;

		void reportMissing(const bool missing_);

	protected:
		virtual void evaluate() = 0;

		[[nodiscard]] virtual Opt<PollRate> rate() const noexcept = 0;

	private:
		/* Forgets the scheduler and everything it scheduled. */
		void unschedule() noexcept;
	};
}
