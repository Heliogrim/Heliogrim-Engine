#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	/** The secret a call carries. Only SessionTable makes tokens; never log one. */
	class SessionToken final {
	public:
		friend class SessionTable;

	private:
		explicit SessionToken(String value_) noexcept :
			_value(std::move(value_)) {}

	private:
		String _value;

	public:
		[[nodiscard]] ref<const String> value() const noexcept {
			return _value;
		}
	};
}
