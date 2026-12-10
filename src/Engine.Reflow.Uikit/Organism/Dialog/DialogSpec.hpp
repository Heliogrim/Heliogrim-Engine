#pragma once

#include "DialogButton.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct DialogSpec {
		String title;
		sptr<Widget> body;
		Vector<DialogButton> buttons;
		u32 defaultButton = 0u;
		u32 cancelButton = 0u;
		bool modal = true;
	};
}
