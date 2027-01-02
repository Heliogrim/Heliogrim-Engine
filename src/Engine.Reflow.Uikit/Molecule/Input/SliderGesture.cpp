#include "SliderGesture.hpp"

#include "TextEditInternal.hpp"

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

uikit::SliderGesture::SliderGesture(ref<const math::dvec2> low_, ref<const math::dvec2> high_) noexcept :
	_low(low_),
	_high(high_),
	_pointer(),
	_active(false),
	_live(false),
	_start(),
	_anchorX(),
	_anchorY() {}

void uikit::SliderGesture::press(const math::vec2 pointer_) noexcept {
	_pointer = pointer_;
	_active = false;
	_live = false;
}

void uikit::SliderGesture::jump(
	ref<const math::dvec2> start_,
	ref<const math::dvec2> to_,
	const u32 modifier_
) noexcept {

	_active = true;
	_start = start_;
	_anchorX = { .from = to_.x, .factor = scrubFactor(modifier_) };
	_anchorY = { .from = to_.y, .factor = scrubFactor(modifier_) };
}

Opt<math::dvec2> uikit::SliderGesture::move(
	const math::vec2 pointer_,
	ref<const math::dvec2> current_,
	const math::vec2 travel_,
	const u32 modifier_
) noexcept {

	const auto dx = pointer_.x - _pointer.x;
	const auto dy = pointer_.y - _pointer.y;
	if (not _active) {
		if (std::abs(dx) < scrubThreshold && std::abs(dy) < scrubThreshold) {
			return None;
		}

		// Read here and not at the press, the owner may have moved the handle since
		_active = true;
		_start = current_;
		_anchorX = { .from = current_.x, .factor = scrubFactor(modifier_) };
		_anchorY = { .from = current_.y, .factor = scrubFactor(modifier_) };
	}

	auto target = current_;
	if (travel_.x > 0.F) {
		const auto step = 10. / static_cast<f64>(travel_.x);
		target.x = scrubTarget(_anchorX, dx, step, modifier_, _low.x, _high.x);
	}
	if (travel_.y > 0.F) {
		const auto step = 10. / static_cast<f64>(travel_.y);
		target.y = scrubTarget(_anchorY, dy, step, modifier_, _low.y, _high.y);
	}

	return SomeVal<math::dvec2>(target);
}

void uikit::SliderGesture::markLive() noexcept {
	_live = true;
}

ref<const math::dvec2> uikit::SliderGesture::start() const noexcept {
	return _start;
}

bool uikit::SliderGesture::isActive() const noexcept {
	return _active;
}

bool uikit::SliderGesture::isLive() const noexcept {
	return _live;
}
