#pragma once

#include <Engine.Common/Sal.hpp>

#include "PropertyViewOptions.hpp"
#include "SectionRegistry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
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
		PropertyViewOptions options_
	);
}
