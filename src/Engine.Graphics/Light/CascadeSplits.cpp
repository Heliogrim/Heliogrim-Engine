#include "CascadeSplits.hpp"

import Engine.Asserts;
import Engine.Common;
import std;

using namespace hg::engine::graphics;
using namespace hg;

f32 hg::engine::graphics::cascadeSplitDepth(
	const f32 near_,
	const f32 far_,
	const f32 lambda_,
	const u32 index_,
	const u32 count_
) {
	::hg::assertd(near_ > 0.F);
	::hg::assertd(far_ > near_);
	::hg::assertd(count_ > 0u);
	::hg::assertd(index_ < count_);

	const auto clipRange = std::abs(far_ - near_);

	const auto minZ = near_;
	const auto maxZ = near_ + clipRange;
	const auto ratio = maxZ / minZ;

	const auto p = (index_ + 1u) / static_cast<f32>(count_);
	const auto log = minZ * math::powf(ratio, p);
	const auto uniform = minZ + clipRange * p;
	return lambda_ * (log - uniform) + uniform;
}
