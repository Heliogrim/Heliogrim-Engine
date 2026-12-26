#pragma once

#include "InputNode.hpp"
#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	template <class T_, class Equal_>
	class DistinctNode final :
		public InputNode<T_, T_> {
		static_assert(not std::ranges::view<T_>, "distinct keeps its value, so it must own its data");

	public:
		DistinctNode(Source<T_> input_, Equal_ equal_) :
			InputNode<T_, T_>(std::move(input_)),
			_equal(std::move(equal_)) {}

	private:
		Equal_ _equal;

		T_ _scratch {};
		T_ _kept {};
		bool _hasKept = false;

	public:
		[[nodiscard]] bool read(ref<T_> into_) override {
			if (not std::get<0>(this->_inputs).read(_scratch)) {
				return false;
			}

			if (not _hasKept || not std::invoke(_equal, std::as_const(_kept), std::as_const(_scratch))) {
				std::swap(_scratch, _kept);
				_hasKept = true;
			}

			into_ = _kept;
			return true;
		}
	};

	template <class Equal_ = std::equal_to<>>
	[[nodiscard]] auto distinct(Equal_ equal_ = {}) {
		return [equal = std::move(equal_)]<class T_>(Source<T_> source_) {
			return Source<T_> { make_sptr<DistinctNode<T_, Equal_>>(std::move(source_), equal) };
		};
	}
}
