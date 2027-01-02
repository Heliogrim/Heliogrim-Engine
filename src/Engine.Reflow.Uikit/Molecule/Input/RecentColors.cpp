#include "RecentColors.hpp"

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {

	[[nodiscard]] String hexOf(ref<const math::dvec3> linear_);

}

/**/

void uikit::RecentColors::add(ref<const math::dvec3> linear_) {
	const auto tint = math::tintOf(linear_);
	if (not tint.has_value()) {
		return;
	}

	if (not _colors.empty() && _colors.front() == *tint) {
		return;
	}

	const auto hex = hexOf(*tint);
	const auto old = std::ranges::find(_colors, hex, [](ref<const math::dvec3> color_) { return hexOf(color_); });
	if (old != _colors.end()) {
		_colors.erase(old);
	}

	_colors.insert(_colors.begin(), *tint);
	if (_colors.size() > capacity) {
		_colors.pop_back();
	}
	++_revision;
}

std::span<const math::dvec3> uikit::RecentColors::colors() const noexcept {
	return _colors;
}

u32 uikit::RecentColors::revision() const noexcept {
	return _revision;
}

/**/

namespace {

	String hexOf(ref<const math::dvec3> linear_) {
		return math::formatHexColor(math::linearToSrgb(linear_));
	}

}
