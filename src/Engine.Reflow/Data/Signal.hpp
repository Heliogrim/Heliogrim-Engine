#pragma once

#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	/* Drops the expired bindings and marks the others due. */
	void notifyBindings(ref<Vector<wptr<BindingBase>>> bindings_);

	/* Drops the expired bindings and appends binding_ unless it is already there. */
	void subscribeBinding(ref<Vector<wptr<BindingBase>>> bindings_, ref<const sptr<BindingBase>> binding_);

	/* Shared by a signal and its sources, so a source may outlive the signal. */
	template <class T_>
	struct SignalState {
		T_ value;
		Vector<wptr<BindingBase>> bindings;
	};

	template <class T_>
	class SignalNode final :
		public SourceNode<T_> {
	public:
		explicit SignalNode(sptr<SignalState<T_>> state_) noexcept :
			_state(std::move(state_)) {}

	private:
		sptr<SignalState<T_>> _state;

	public:
		[[nodiscard]] bool read(ref<T_> into_) override {
			into_ = _state->value;
			return true;
		}

		[[nodiscard]] Opt<PollRate> rate(const PollRate) const noexcept override {
			return None;
		}

		void subscribe(ref<const sptr<BindingBase>> binding_) override {
			subscribeBinding(_state->bindings, binding_);
		}
	};

	template <class T_> requires std::default_initializable<T_> && std::equality_comparable<T_>
	class Signal {
		static_assert(not std::ranges::view<T_>, "a signal keeps its value, so it must own its data");

	public:
		explicit Signal(T_ value_ = {}) :
			_state(make_sptr<SignalState<T_>>(std::move(value_))) {}

		Signal(ref<const Signal>) = delete;

		Signal(mref<Signal>) = delete;

		~Signal() = default;

	public:
		ref<Signal> operator=(ref<const Signal>) = delete;

		ref<Signal> operator=(mref<Signal>) = delete;

	private:
		sptr<SignalState<T_>> _state;

	public:
		/* Call only from code serialised with the flow stage; other threads go through `UiQueue`. Returns false when equal, which a NaN never is. */
		bool set(T_ value_) {
			if (_state->value == value_) {
				return false;
			}

			_state->value = std::move(value_);
			notifyBindings(_state->bindings);
			return true;
		}

		[[nodiscard]] ref<const T_> value() const noexcept {
			return _state->value;
		}

		[[nodiscard]] Source<T_> source() const {
			return Source<T_> { make_sptr<SignalNode<T_>>(_state) };
		}
	};
}
