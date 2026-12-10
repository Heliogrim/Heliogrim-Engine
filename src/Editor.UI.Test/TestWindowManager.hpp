#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::test {
	/**
	 * WindowManager with a public install hook, so tests can own the singleton without an engine.
	 */
	struct TestWindowManager :
		public engine::reflow::WindowManager {
		static void install() {
			_instance = sptr<engine::reflow::WindowManager>(new TestWindowManager());
		}
	};
}
