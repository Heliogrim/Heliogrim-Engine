#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct DialogHandle {
		Opt<ModalHandle> modal;
		wptr<Widget> widget;
	};
}
