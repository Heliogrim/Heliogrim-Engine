#pragma once

#include "PollRate.hpp"
#include "SignalBindings.hpp"
#include "SignalState.hpp"
#include "SourceNode.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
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
}
