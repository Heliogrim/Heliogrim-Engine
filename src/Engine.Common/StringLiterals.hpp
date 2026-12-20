#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

/* Using-directives do not cross `import`; repeats the one in `String.hpp` without re-including that owned header. */
namespace hg {
	using namespace ::std::literals::string_view_literals;
}
