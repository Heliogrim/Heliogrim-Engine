#pragma once

#include <Engine.Reflow.Attributes/Data/Base/InputDataAttributes.hpp>

#include "Source.hpp"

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

	private:
		/* Forgets the scheduler and everything it scheduled. */
		void unschedule() noexcept;

	public:
		[[nodiscard]] StringView slot() const noexcept;

		/* From a signal; queues it once when mounted. */
		void markDue();

	protected:
		/* False once a read or a slot write has replaced or unmounted the binding. */
		[[nodiscard]] bool isAttached() const noexcept;

		void reportMissing(const bool missing_);

		virtual void evaluate() = 0;

		[[nodiscard]] virtual Opt<PollRate> rate() const noexcept = 0;
	};

	/**/

	template <ref<const StringView> Name_>
	constexpr PollRate slotPollRate = PollRate::eHz4;

	template <>
	inline constexpr PollRate slotPollRate<attr::InputData::value> = PollRate::eHz30;

	/**/

	template <ref<const StringView> Name_, class Widget_>
	class SlotBinding final :
		public BindingBase {
	public:
		using value_type = typename Widget_::template SlotType<Name_>;

	public:
		SlotBinding(ref<Widget_> widget_, Source<value_type> source_) :
			BindingBase(widget_, Name_),
			_target(widget_),
			_source(std::move(source_)) {}

	private:
		ref<Widget_> _target;
		Source<value_type> _source;
		/* Kept across reads, so its buffers are reused. */
		value_type _value {};

	protected:
		void evaluate() override {
			const auto present = _source.read(_value);
			if (not isAttached()) {
				return;
			}

			if (present) {
				_target.template set<Name_>(std::as_const(_value));
			}
			reportMissing(not present);
		}

		[[nodiscard]] Opt<PollRate> rate() const noexcept override {
			return _source.rate(slotPollRate<Name_>);
		}
	};

	/** Binds the slot; replaces the binding it had. */
	template <ref<const StringView> Name_, class Widget_>
	void bindSlot(ref<Widget_> widget_, Source<typename Widget_::template SlotType<Name_>> source_) {
		auto binding = make_sptr<SlotBinding<Name_, Widget_>>(widget_, source_);
		source_.subscribe(binding);
		widget_.setBinding(std::move(binding));
	}
}
