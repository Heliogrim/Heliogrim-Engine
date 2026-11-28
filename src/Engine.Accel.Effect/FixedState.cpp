#include "FixedState.hpp"

using namespace hg::engine::accel;
using namespace hg;

size_t engine::accel::hashOf(ref<const FixedState> state_) noexcept {
	auto seed = size_t { 0uLL };
	const auto& raster = state_.raster;

	hash::hashCombine(
		seed,
		static_cast<size_t>(raster.depthCompareOp),
		static_cast<size_t>(raster.stencilCompareOp),
		static_cast<size_t>(raster.stencilFailOp),
		static_cast<size_t>(raster.stencilPassOp),
		static_cast<size_t>(raster.stencilDepthFailOp),
		static_cast<size_t>(raster.stencilCompareMask),
		static_cast<size_t>(raster.stencilWriteMask),
		static_cast<size_t>(raster.topology),
		static_cast<size_t>(raster.culling),
		static_cast<size_t>(raster.mode),
		static_cast<size_t>(raster.winding)
	);

	hash::hashCombine(seed, raster.blend.size());
	for (const auto& blend : raster.blend) {
		hash::hashCombine(
			seed,
			static_cast<size_t>(blend.enabled),
			static_cast<size_t>(blend.srcColor),
			static_cast<size_t>(blend.dstColor),
			static_cast<size_t>(blend.colorOp),
			static_cast<size_t>(blend.srcAlpha),
			static_cast<size_t>(blend.dstAlpha),
			static_cast<size_t>(blend.alphaOp),
			static_cast<size_t>(blend.writeMask)
		);
	}

	hash::hashCombine(seed, state_.colorFormats.size());
	for (const auto format : state_.colorFormats) {
		hash::hashCombine(seed, static_cast<size_t>(format));
	}

	hash::hashCombine(
		seed,
		static_cast<size_t>(state_.depthFormat),
		static_cast<size_t>(state_.stencilFormat),
		static_cast<size_t>(state_.samples),
		static_cast<size_t>(state_.viewMask)
	);

	return seed;
}
