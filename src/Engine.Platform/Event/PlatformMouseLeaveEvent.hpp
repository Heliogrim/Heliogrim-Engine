#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Event;
#endif

namespace hg::engine::platform {
	class NativeWindow;
}

namespace hg::engine::platform {
	/**
	 * The mouse left the client area of the window, also towards one of its own drag or resize areas.
	 */
	class PlatformMouseLeaveEvent final :
		public StatelessEvent {
	public:
		using this_type = PlatformMouseLeaveEvent;

	public:
		inline constexpr static event_type_id typeId { "PlatformMouseLeaveEvent"_typeId };

	public:
		explicit PlatformMouseLeaveEvent(const nmpt<NativeWindow> window_);

		PlatformMouseLeaveEvent(ref<const this_type> other_) noexcept = default;

		PlatformMouseLeaveEvent(mref<this_type> other_) noexcept = default;

		constexpr ~PlatformMouseLeaveEvent() noexcept override = default;

	public:
		nmpt<NativeWindow> window;
	};
}
