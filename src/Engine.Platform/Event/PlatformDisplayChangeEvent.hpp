#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Event;
#endif

namespace hg::engine::platform {
	class PlatformDisplayChangeEvent final :
		public StatelessEvent {
	public:
		using this_type = PlatformDisplayChangeEvent;

	public:
		inline constexpr static event_type_id typeId { "PlatformDisplayChangeEvent"_typeId };

	public:
		PlatformDisplayChangeEvent();

		PlatformDisplayChangeEvent(ref<const this_type> other_) noexcept = default;

		PlatformDisplayChangeEvent(mref<this_type> other_) noexcept = default;

		constexpr ~PlatformDisplayChangeEvent() noexcept override = default;
	};
}
