#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	enum class WindowGlyphKind : u8 {
		eMinimize,
		eMaximize,
		eRestore,
		eClose
	};
}
