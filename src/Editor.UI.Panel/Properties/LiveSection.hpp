#pragma once

#include "FoldKey.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI;
import Engine.Common;
import Engine.Reflow.Uikit;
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
		/* The rows, then the Advanced fold. */
		wptr<engine::reflow::uikit::FilterColumn> content;
		/* Empty without an Advanced fold. */
		wptr<engine::reflow::uikit::FilterColumn> advancedContent;
		/* Of the section, not of its Advanced fold; follows the shown type. Neither it nor its property is null. */
		sptr<const FoldKey> key;
		sptr<service::PropertyTarget> target;
		u32 hits = 0u;
		u32 advancedHits = 0u;
	};
}
