#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace ReflowModule {
	// Dies with the listener which holds it, and notes what look answers by then
	struct DeathProbe {
		std::function<bool()> look {};
		bool& seen;

		~DeathProbe() {
			seen = look();
		}
	};
}
