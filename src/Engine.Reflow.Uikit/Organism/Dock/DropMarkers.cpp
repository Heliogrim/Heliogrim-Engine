#include "DropMarkers.hpp"

import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

DropMarkers::DropMarkers() :
	Paint(ReflowClassList { "[DropMarkers]"sv }, nullptr) {}

DropMarkers::~DropMarkers() = default;

string DropMarkers::getTag() const noexcept {
	return std::format(R"(DropMarkers <{:#x}>)", reinterpret_cast<u64>(this));
}

std::pair<math::vec2, math::vec2> DropMarkers::rectOf(const DockSide side_, const math::vec2 offset_, const math::vec2 size_) {
	const auto center = offset_ + size_ * 0.5F;
	// Three markers and two gaps span at most 70 percent of the shorter side.
	const auto extent = std::min(size_.x, size_.y) / 5.F;
	const auto half = extent * 0.5F;
	const auto step = extent + extent * 0.25F;

	auto at = center;
	switch (side_) {
		case DockSide::eLeft: at.x -= step; break;
		case DockSide::eRight: at.x += step; break;
		case DockSide::eTop: at.y -= step; break;
		case DockSide::eBottom: at.y += step; break;
		case DockSide::eCenter: break;
		default: break;
	}
	return { at - math::vec2 { half }, at + math::vec2 { half } };
}

Opt<DockSide> DropMarkers::hit(const math::vec2 offset_, const math::vec2 size_, const math::vec2 point_) {
	for (const auto side : { DockSide::eCenter, DockSide::eLeft, DockSide::eRight, DockSide::eTop, DockSide::eBottom }) {
		const auto [min, max] = rectOf(side, offset_, size_);
		if (point_.x >= min.x && point_.x < max.x && point_.y >= min.y && point_.y < max.y) {
			return side;
		}
	}
	return None;
}

void DropMarkers::render(const ptr<ReflowCommandBuffer> cmd_) {
	for (const auto side : { DockSide::eCenter, DockSide::eLeft, DockSide::eRight, DockSide::eTop, DockSide::eBottom }) {
		const auto [min, max] = rectOf(side, _layoutState.layoutOffset, _layoutState.layoutSize);
		cmd_->drawRect(min, max, getStyleAttributes().valueOf<attr::PaintStyle::tint>());
	}
}
