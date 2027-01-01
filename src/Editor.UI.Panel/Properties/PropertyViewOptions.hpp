#pragma once

#include "PropertyComponent.hpp"
#include "PropertySection.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	struct PropertyViewOptions {
		/* The sections. */
		sptr<PropertySectionList> sections;

		/* The head and the lock bar. */
		engine::reflow::Source<String> name;
		engine::reflow::Source<String> type;
		engine::reflow::Source<bool> locked;
		/* Gets the panel, whose open edits an unlock settles. */
		std::function<void(ref<const sptr<engine::reflow::Widget>>)> toggleLock;
		/* Gets the button of the head which asked. */
		std::function<void(ref<const sptr<engine::reflow::Widget>>)> openMore;

		/* The component chips. */
		engine::reflow::Source<Vector<PropertyComponent>> components;
		engine::reflow::Source<engine::acs::ComponentKey> shown;
		/* Shows the key, gets the panel whose open edits it settles. */
		std::function<void(ref<const engine::acs::ComponentKey>, ref<const sptr<engine::reflow::Widget>>)> show;
		/* Gets "+N" and the chip which takes the focus while "+N" is hidden. */
		std::function<void(ref<const sptr<engine::reflow::Widget>>, ref<const sptr<engine::reflow::Widget>>)> openTree;

		wptr<engine::reflow::uikit::TooltipService> tooltips;
	};
}
