#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	/** @returns the largest extent with the ratio `aspectRatio_` (width to height) that fits into `box_`, at least one pixel. */
	[[nodiscard]] extern math::uivec2 fitAspect(const math::uivec2 box_, const float aspectRatio_) noexcept;
}
