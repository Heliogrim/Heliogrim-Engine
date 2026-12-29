#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI;
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::test {
	/** The first surface with the component at or below the widget. */
	[[nodiscard]] inline sptr<engine::reflow::uikit::Surface> surfaceOf(
		ref<const sptr<engine::reflow::Widget>> from_,
		const StringView component_
	) {
		if (from_ == nullptr) {
			return nullptr;
		}

		if (auto hit = Cast<engine::reflow::uikit::Surface>(from_); hit != nullptr && StringView { hit->component } == component_) {
			return hit;
		}

		if (const auto children = from_->children(); children != nullptr) {
			for (const auto& child : *children) {
				if (auto hit = surfaceOf(child, component_)) {
					return hit;
				}
			}
		}

		return nullptr;
	}

	/** The menu row the widget sits in. */
	[[nodiscard]] inline sptr<engine::reflow::Widget> rowOf(sptr<engine::reflow::Widget> widget_) {
		while (widget_ != nullptr && Cast<editor::ui::MenuItem>(widget_) == nullptr) {
			widget_ = widget_->parent();
		}
		return widget_;
	}
}
