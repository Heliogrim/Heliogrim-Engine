#pragma once

#include "../../Desc/Surface.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * A handle of a `SliderTrack`. It takes the focus and never the pointer, the track handles the mouse.
	 */
	class SliderHandle :
		public InheritMeta<SliderHandle, Surface> {
	public:
		using this_type = SliderHandle;

	public:
		explicit SliderHandle(const StringView component_);

		~SliderHandle() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnBlur(ref<const FocusEvent> event_) override;
	};
}
