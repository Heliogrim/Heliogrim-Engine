#pragma once

#include "InputNode.hpp"
#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	template <class T_, class Predicate_>
	class FilterNode final :
		public InputNode<T_, T_> {
		static_assert(not std::ranges::view<T_>, "filter keeps the last passing value, so it must own its data");

	public:
		FilterNode(Source<T_> input_, Predicate_ predicate_) :
			InputNode<T_, T_>(std::move(input_)),
			_predicate(std::move(predicate_)) {}

	private:
		Predicate_ _predicate;

		T_ _scratch {};
		T_ _passed {};
		bool _hasPassed = false;

	public:
		[[nodiscard]] bool read(ref<T_> into_) override {
			if (not std::get<0>(this->_inputs).read(_scratch)) {
				return false;
			}

			if (std::invoke(_predicate, std::as_const(_scratch))) {
				std::swap(_scratch, _passed);
				_hasPassed = true;
			}

			if (not _hasPassed) {
				return false;
			}

			into_ = _passed;
			return true;
		}
	};

	template <class Predicate_>
	[[nodiscard]] auto filter(Predicate_ predicate_) {
		return [predicate = std::move(predicate_)]<class T_>(Source<T_> source_) {
			return Source<T_> { make_sptr<FilterNode<T_, Predicate_>>(std::move(source_), predicate) };
		};
	}
}
