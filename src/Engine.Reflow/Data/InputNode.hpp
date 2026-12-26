#pragma once

#include "PollRate.hpp"
#include "Source.hpp"
#include "SourceNode.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	/* A node fed by other sources; it is polled as fast as its fastest input. */
	template <class T_, class... Inputs_>
	class InputNode :
		public SourceNode<T_> {
	protected:
		explicit InputNode(Source<Inputs_>... inputs_) :
			_inputs(std::move(inputs_)...) {}

	protected:
		std::tuple<Source<Inputs_>...> _inputs;

	public:
		[[nodiscard]] Opt<PollRate> rate(const PollRate fallback_) const noexcept override {
			Opt<PollRate> fastest = None;
			std::apply(
				[&](const auto&... inputs_) {
					const auto merge = [&fastest](const Opt<PollRate> rate_) {
						if (rate_.has_value() && (not fastest.has_value() || *rate_ < *fastest)) {
							fastest = rate_;
						}
					};
					(merge(inputs_.rate(fallback_)), ...);
				},
				_inputs
			);
			return fastest;
		}

		void subscribe(ref<const sptr<BindingBase>> binding_) override {
			std::apply([&binding_](const auto&... inputs_) { (inputs_.subscribe(binding_), ...); }, _inputs);
		}
	};
}
