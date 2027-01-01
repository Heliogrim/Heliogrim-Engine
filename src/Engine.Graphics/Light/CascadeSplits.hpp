#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/**
	 * The far depth of cascade `index_` of `count_`, in the unit of `near_`.
	 * `lambda_` blends the linear split (0) with the logarithmic one (1).
	 */
	[[nodiscard]] f32 cascadeSplitDepth(
		const f32 near_,
		const f32 far_,
		const f32 lambda_,
		const u32 index_,
		const u32 count_
	);
}
