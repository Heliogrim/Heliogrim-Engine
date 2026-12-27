#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

/**
 * clang-cl loses the copy constructor of an exception thrown by code from a module or PCH (llvm/llvm-project#53486).
 * `std::exception_ptr` then copies the object byte by byte and its members are freed twice.
 * A `throw` written in the compiled file itself is described correctly, and the linker keeps the first description it meets.
 * So these objects lead every link line; `tools/check-exception-copy.py` reports a type that is missing here.
 */
namespace hg::engine {
	template <typename Type_>
	[[noreturn]] void describe(ref<const Type_> exception_) {
		throw exception_;
	}
}
