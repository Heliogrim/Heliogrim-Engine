#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif
#endif

namespace hg::test {
	/* The allocations of this thread, always zero without the gate. */
	[[nodiscard]] inline u64 allocations() noexcept {
		#if defined(HG_ALLOC_GATE)
		return engine::memory::gate::thisThread().totalAllocs;
		#else
		return 0u;
		#endif
	}

	inline void type(ref<engine::reflow::uikit::InputFloat> input_, const StringView text_) {
		input_.setEditText(text_);
		input_.updateValueAndValidity(true, true);
	}

	[[nodiscard]] inline sptr<engine::reflow::Widget> childOf(ref<const sptr<engine::reflow::Widget>> widget_, const size_t index_) {
		return *std::next(widget_->children()->begin(), static_cast<std::ptrdiff_t>(index_));
	}
}
