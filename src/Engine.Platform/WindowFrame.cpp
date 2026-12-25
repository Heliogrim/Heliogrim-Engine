#include "WindowFrame.hpp"

import std;

using namespace hg::engine::platform;
using namespace hg;

namespace {
	[[nodiscard]] bool contains(ref<const math::Extent2i32> rect_, const math::ivec2 point_) noexcept;
}

bool WindowDragAreas::operator==(ref<const WindowDragAreas> other_) const noexcept {
	return band == other_.band && holes == other_.holes;
}

WindowFrameHit hg::engine::platform::hitWindowFrame(
	const math::ivec2 point_,
	const math::ivec2 size_,
	const s32 border_,
	ref<const WindowDragAreas> areas_
) noexcept {
	if (border_ > 0) {
		const auto left = point_.x < border_;
		const auto right = point_.x >= size_.x - border_;
		const auto top = point_.y < border_;
		const auto bottom = point_.y >= size_.y - border_;

		/* A corner reaches twice the border along each of its edges */
		const auto nearLeft = point_.x < 2 * border_;
		const auto nearRight = point_.x >= size_.x - 2 * border_;
		const auto nearTop = point_.y < 2 * border_;
		const auto nearBottom = point_.y >= size_.y - 2 * border_;

		if (top) {
			return nearLeft ? WindowFrameHit::eTopLeft : nearRight ? WindowFrameHit::eTopRight : WindowFrameHit::eTop;
		}

		if (bottom) {
			return nearLeft ? WindowFrameHit::eBottomLeft : nearRight ? WindowFrameHit::eBottomRight : WindowFrameHit::eBottom;
		}

		if (left) {
			return nearTop ? WindowFrameHit::eTopLeft : nearBottom ? WindowFrameHit::eBottomLeft : WindowFrameHit::eLeft;
		}

		if (right) {
			return nearTop ? WindowFrameHit::eTopRight : nearBottom ? WindowFrameHit::eBottomRight : WindowFrameHit::eRight;
		}
	}

	/**/

	const auto inHole = std::ranges::any_of(areas_.holes, [point_](ref<const math::Extent2i32> hole_) { return contains(hole_, point_); });
	return contains(areas_.band, point_) && not inHole ? WindowFrameHit::eDrag : WindowFrameHit::eClient;
}

/**/

namespace {
	bool contains(ref<const math::Extent2i32> rect_, const math::ivec2 point_) noexcept {
		return point_.x >= rect_.offsetX && point_.x < rect_.offsetX + rect_.width &&
			point_.y >= rect_.offsetY && point_.y < rect_.offsetY + rect_.height;
	}
}
