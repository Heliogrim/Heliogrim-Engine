#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * The component styles of a slider track and its parts.
	 */
	struct SliderTrackNames {
		StringView track;
		StringView bar;
		Vector<StringView> fills;
		StringView handle;
		StringView handleMixed;
	};
}
