#pragma once

#include "InputNode.hpp"
#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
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

	/* Takes one "{}" argument; a malformed format_ panics on read, the value type is not known here to check it earlier. */
	[[nodiscard]] inline auto format(const std::string_view format_) {
		return [format = String { format_ }]<class T_>(Source<T_> source_) {
			return Source<String> { make_sptr<FormatNode<T_>>(std::move(source_), format) };
		};
	}
}
