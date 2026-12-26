#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::test {
	inline void type(ref<engine::reflow::uikit::InputFloat> input_, const StringView text_) {
		input_.setEditText(text_);
		input_.updateValueAndValidity(true, true);
	}

	[[nodiscard]] inline sptr<engine::reflow::Widget> childOf(ref<const sptr<engine::reflow::Widget>> widget_, const size_t index_) {
		return *std::next(widget_->children()->begin(), static_cast<std::ptrdiff_t>(index_));
	}
}
