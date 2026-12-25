#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::platform {
	enum class WindowFrame : u8 {
		eNative,
		eCustom
	};

	/** Client pixels. An empty band means nothing drags; holes are the controls inside the band. */
	struct WindowDragAreas {
	public:
		[[nodiscard]] bool operator==(ref<const WindowDragAreas> other_) const noexcept;

	public:
		math::Extent2i32 band {};
		Vector<math::Extent2i32> holes;
	};

	enum class WindowFrameHit : u8 {
		eClient,
		eDrag,
		eTopLeft,
		eTop,
		eTopRight,
		eRight,
		eBottomRight,
		eBottom,
		eBottomLeft,
		eLeft
	};

	/** border_ is the resize border in pixels, 0 while the window cannot be resized (maximized). */
	[[nodiscard]] WindowFrameHit hitWindowFrame(
		const math::ivec2 point_,
		const math::ivec2 size_,
		const s32 border_,
		ref<const WindowDragAreas> areas_
	) noexcept;
}
