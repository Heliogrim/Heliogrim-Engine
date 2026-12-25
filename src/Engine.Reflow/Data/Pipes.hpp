#pragma once

#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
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

	template <class T_>
	class FormatNode final :
		public InputNode<String, T_> {
	public:
		FormatNode(Source<T_> input_, String format_) :
			InputNode<String, T_>(std::move(input_)),
			_format(std::move(format_)) {}

	private:
		String _format;

		T_ _scratch {};
		String _text;

	public:
		[[nodiscard]] bool read(ref<String> into_) override {
			if (not std::get<0>(this->_inputs).read(_scratch)) {
				return false;
			}

			_text.clear();
			try {
				std::vformat_to(std::back_inserter(_text), _format, std::make_format_args(_scratch));
			} catch (ref<const std::format_error>) {
				::hg::panic(std::format("invalid format string of a data source: \"{}\"", _format));
			}
			into_ = _text;
			return true;
		}
	};

	/* Applies a pipe to a source. */
	template <class T_, std::invocable<Source<T_>> Pipe_>
	[[nodiscard]] auto operator|(Source<T_> source_, Pipe_&& pipe_) {
		return std::invoke(std::forward<Pipe_>(pipe_), std::move(source_));
	}

	template <class Fn_>
	[[nodiscard]] auto map(Fn_ fn_) {
		return [fn = std::move(fn_)]<class T_>(Source<T_> source_) { return computed(fn, std::move(source_)); };
	}

	template <class Predicate_>
	[[nodiscard]] auto filter(Predicate_ predicate_) {
		return [predicate = std::move(predicate_)]<class T_>(Source<T_> source_) {
			return Source<T_> { make_sptr<FilterNode<T_, Predicate_>>(std::move(source_), predicate) };
		};
	}

	/* fn_ takes the piped value first, then the other. */
	template <class U_, class Fn_>
	[[nodiscard]] auto combine(Source<U_> other_, Fn_ fn_) {
		return [other = std::move(other_), fn = std::move(fn_)]<class T_>(Source<T_> source_) {
			return computed(fn, std::move(source_), other);
		};
	}

	template <class Equal_ = std::equal_to<>>
	[[nodiscard]] auto distinct(Equal_ equal_ = {}) {
		return [equal = std::move(equal_)]<class T_>(Source<T_> source_) {
			return Source<T_> { make_sptr<DistinctNode<T_, Equal_>>(std::move(source_), equal) };
		};
	}

	/* Takes one "{}" argument; a malformed format_ panics on read, the value type is not known here to check it earlier. */
	[[nodiscard]] inline auto format(const std::string_view format_) {
		return [format = String { format_ }]<class T_>(Source<T_> source_) {
			return Source<String> { make_sptr<FormatNode<T_>>(std::move(source_), format) };
		};
	}
}
