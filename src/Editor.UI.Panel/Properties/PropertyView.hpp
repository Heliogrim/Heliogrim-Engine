#pragma once

#include <Engine.Common/Sal.hpp>

#include "PropertySection.hpp"
#include "SectionRegistry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	class PropertyController;
}

namespace hg::editor::ui {
	class PropertyView {
	public:
		PropertyView(
			ref<PropertyController> controller_,
			mref<SharedPtr<engine::reflow::uikit::Card>> main_,
			mref<std::weak_ptr<engine::reflow::uikit::VScrollBox>> container_,
			mref<sptr<SectionRegistry>> registry_
		);

	private:
		ref<PropertyController> _controller;

	public:
		SharedPtr<engine::reflow::uikit::Card> main;
		std::weak_ptr<engine::reflow::uikit::VScrollBox> container;
		sptr<SectionRegistry> sections;
	};

	/**/

	[[nodiscard]] extern UniquePtr<PropertyView> makePropertyView(
		_Inout_ ref<PropertyController> controller_,
		sptr<PropertySectionList> sections_,
		engine::reflow::Source<String> name_,
		engine::reflow::Source<String> type_,
		engine::reflow::Source<bool> locked_,
		/* Gets the panel, whose open edits an unlock settles. */
		std::function<void(ref<const sptr<engine::reflow::Widget>>)> toggleLock_,
		/* Gets the button of the head which asked. */
		std::function<void(ref<const sptr<engine::reflow::Widget>>)> openMore_,
		wptr<engine::reflow::uikit::TooltipService> tooltips_
	);
}
