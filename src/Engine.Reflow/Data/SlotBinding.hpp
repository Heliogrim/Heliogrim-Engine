#pragma once

#include "BindingBase.hpp"
#include "PollRate.hpp"
#include "SlotPollRate.hpp"
#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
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
