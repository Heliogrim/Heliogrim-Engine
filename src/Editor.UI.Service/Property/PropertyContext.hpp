#pragma once

#include "PropertyTarget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui::service {
	/* What a property view is built from. */
	struct PropertyContext {
		PropertyContext(sptr<PropertyTarget> target_, wptr<engine::reflow::uikit::TooltipService> tooltips_ = {}) :
			target(std::move(target_)),
			tooltips(std::move(tooltips_)) {
			::hg::assertd(target != nullptr);
		}

		sptr<PropertyTarget> target;
		/* Weak, the rows may outlive the service. */
		wptr<engine::reflow::uikit::TooltipService> tooltips;
	};

	using view_fn = std::function<SharedPtr<engine::reflow::Widget>(ref<const PropertyContext>)>;
}
