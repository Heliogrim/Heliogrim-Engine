#pragma once

#include "InputNode.hpp"
#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	template <class T_, class Fn_, class... Inputs_>
	class ComputedNode final :
		public InputNode<T_, Inputs_...> {
		static_assert(
			(not std::ranges::view<T_> && ... && not std::ranges::view<Inputs_>),
			"a computed source keeps its inputs and result across reads, so they must own their data"
		);

	public:
		explicit ComputedNode(Fn_ fn_, Source<Inputs_>... inputs_) :
			InputNode<T_, Inputs_...>(std::move(inputs_)...),
			_fn(std::move(fn_)) {}

	private:
		Fn_ _fn;

		/* Inputs are read into the scratch and swapped on change, so both keep their buffers. */
		std::tuple<Inputs_...> _scratch {};
		std::tuple<Inputs_...> _last {};
		T_ _result {};
		bool _valid = false;

	public:
		[[nodiscard]] bool read(ref<T_> into_) override {
			/* Every input is read, so that stateful ones do not miss a value while another has none. */
			const auto present = [this]<std::size_t... Idx_>(std::index_sequence<Idx_...>) {
				auto all = true;
				((all = std::get<Idx_>(this->_inputs).read(std::get<Idx_>(_scratch)) && all), ...);
				return all;
			}(std::index_sequence_for<Inputs_...> {});

			if (not present) {
				_valid = false;
				return false;
			}

			/* A NaN never equals itself, so it counts as changed on every read. */
			if (not _valid || _scratch != _last) {
				std::swap(_scratch, _last);
				_valid = false;
				_result = std::apply(_fn, std::as_const(_last));
				_valid = true;
			}

			into_ = _result;
			return true;
		}
	};

	/* fn_ reruns only when an input differs from the last one; without every input there is no value. */
	template <class Fn_, class... Inputs_> requires ((std::default_initializable<Inputs_> && std::equality_comparable<Inputs_>) && ...)
		&& std::default_initializable<std::remove_cvref_t<std::invoke_result_t<ref<std::decay_t<Fn_>>, ref<const Inputs_>...>>>
	[[nodiscard]] auto computed(Fn_&& fn_, Source<Inputs_>... inputs_) {
		using fn_type = std::decay_t<Fn_>;
		using value_type = std::remove_cvref_t<std::invoke_result_t<ref<fn_type>, ref<const Inputs_>...>>;

		return Source<value_type> {
			make_sptr<ComputedNode<value_type, fn_type, Inputs_...>>(std::forward<Fn_>(fn_), std::move(inputs_)...)
		};
	}
}
