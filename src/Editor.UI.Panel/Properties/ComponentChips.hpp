#pragma once

#include "PropertyComponent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	struct ComponentChipsOptions {
		engine::reflow::Source<Vector<PropertyComponent>> components;
		engine::reflow::Source<engine::acs::ComponentKey> shown;
		engine::reflow::Source<String> actorName;
		engine::reflow::Source<engine::acs::ComponentKey> actorKey;
		std::function<void(ref<const engine::acs::ComponentKey>)> onShow;
		/* Gets "+N" and the chip which takes the focus while "+N" is hidden. */
		std::function<void(ref<const sptr<engine::reflow::Widget>>, ref<const sptr<engine::reflow::Widget>>)> openTree;
		wptr<engine::reflow::uikit::TooltipService> tooltips;
	};

	/**/

	/* One row with a chip for the actor and one per component; nothing while the actor name is empty. */
	[[nodiscard]] extern sptr<engine::reflow::Widget> makeComponentChips(ComponentChipsOptions options_);
}
