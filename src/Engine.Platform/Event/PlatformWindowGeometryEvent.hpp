#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Event;
#endif

namespace hg::engine::platform {
	class NativeWindow;
}

namespace hg::engine::platform {
	class PlatformWindowGeometryEvent final :
		public StatelessEvent {
	public:
		using this_type = PlatformWindowGeometryEvent;

	public:
		inline constexpr static event_type_id typeId { "PlatformWindowGeometryEvent"_typeId };

	public:
		PlatformWindowGeometryEvent(
			const nmpt<NativeWindow> window_,
			ref<const math::ivec2> offset_,
			ref<const math::ivec2> size_,
			const bool maximized_
		);

		PlatformWindowGeometryEvent(ref<const this_type> other_) noexcept = default;

		PlatformWindowGeometryEvent(mref<this_type> other_) noexcept = default;

		constexpr ~PlatformWindowGeometryEvent() noexcept override = default;

	public:
		nmpt<NativeWindow> window;
		math::ivec2 offset;
		math::ivec2 size;
		bool maximized;
	};
}
