#pragma once

#include "PollRate.hpp"
#include "PollValue.hpp"
#include "Source.hpp"
#include "SourceNode.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	template <class T_, class Fn_>
	class PollNode final :
		public SourceNode<T_> {
	public:
		PollNode(Fn_ fn_, Opt<PollRate> rate_) :
			_fn(std::move(fn_)),
			_rate(std::move(rate_)) {}

	private:
		Fn_ _fn;
		Opt<PollRate> _rate;

	public:
		[[nodiscard]] bool read(ref<T_> into_) override {
			decltype(auto) result = std::invoke(_fn);
			if constexpr (IsOpt<std::remove_cvref_t<decltype(result)>>) {
				if (not result.has_value()) {
					return false;
				}

				into_ = *std::forward<decltype(result)>(result);

			} else {
				into_ = std::forward<decltype(result)>(result);
			}
			return true;
		}

		[[nodiscard]] Opt<PollRate> rate(const PollRate fallback_) const noexcept override {
			return SomeVal<PollRate>(_rate.has_value() ? *_rate : fallback_);
		}

		void subscribe(ref<const sptr<BindingBase>>) override {}
	};

	/* T_ = void deduces the value type; fn_ returns T, ref<const T> or Opt<T> (None = no value). */
	/* Sources keep values across reads, so value types must own their data. */
	template <class T_ = void, class Fn_> requires std::default_initializable<PollValueType<T_, Fn_>>
	[[nodiscard]] auto poll(Fn_&& fn_, Opt<PollRate> rate_ = None) {
		using fn_type = std::decay_t<Fn_>;
		using value_type = PollValueType<T_, Fn_>;

		return Source<value_type> { make_sptr<PollNode<value_type, fn_type>>(std::forward<Fn_>(fn_), std::move(rate_)) };
	}
}
