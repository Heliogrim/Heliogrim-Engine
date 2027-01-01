#pragma once

#include "FoldKey.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	class PropertyTarget;
}

namespace hg::editor::ui {
	/* A built section of the panel, which may be destroyed at any time. */
	struct LiveSection {
		wptr<Collapse> section;
		/* Empty without an Advanced fold. */
		wptr<Collapse> advanced;
		/* Of the section, not of its Advanced fold; follows the shown type. Neither it nor its property is null. */
		sptr<const FoldKey> key;
		sptr<service::PropertyTarget> target;
	};
}
