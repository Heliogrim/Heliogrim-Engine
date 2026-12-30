#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::test {
	// Popups and focus go through the manager, which the engine would install
	struct TestWindowManager :
		public engine::reflow::WindowManager {
	public:
		static void install() {
			_instance = sptr<engine::reflow::WindowManager>(new TestWindowManager());
		}

		static void install(ref<const sptr<engine::reflow::Window>> window_) {
			install();
			get()->registerWindow(window_);
		}

		static void uninstall(ref<const sptr<engine::reflow::Window>> window_) {
			get()->unregisterWindow(window_.get());
			destroy();
		}
	};
}
