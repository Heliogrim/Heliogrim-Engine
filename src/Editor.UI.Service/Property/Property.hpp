#pragma once

#include "AdvancedProperty.hpp"
#include "PropertyContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
#endif

namespace hg::editor::ui::service {
	struct Property {
		using selector_fn_arg = ref<const Variant<nmpt<const Actor>, nmpt<const HierarchyComponent>>>;
		using selector_fn = std::function<bool(selector_fn_arg)>;
		using view_fn = service::view_fn;

		String debugName;
		String section;
		Variant<nmpt<const MetaClass>, ComponentTypeId, selector_fn> selector;
		view_fn view;
		/* None without a fold. */
		Opt<AdvancedProperty> advanced = None;
	};
}
