#include "SliderHandle.hpp"

#include "SliderTrack.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

uikit::SliderHandle::SliderHandle(const StringView component_) :
	InheritMeta() {
	component = String { component_ };
}

uikit::SliderHandle::~SliderHandle() = default;

string uikit::SliderHandle::getTag() const noexcept {
	return std::format(R"(SliderHandle <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::SliderHandle::isFocusable() const noexcept {
	const auto track = Cast<SliderTrack>(parent());
	return not (styleStates() & InteractiveStateFlagBits::eDisable) && (track == nullptr || not track->_locked);
}

EventReply uikit::SliderHandle::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	if (const auto track = Cast<SliderTrack>(parent()); track != nullptr) {
		return track->keyDown(*this, event_);
	}

	return Surface::invokeOnKeyDown(event_);
}

EventReply uikit::SliderHandle::invokeOnBlur(ref<const FocusEvent> event_) {
	if (const auto track = Cast<SliderTrack>(parent()); track != nullptr) {
		track->blurred(*this);
	}

	return Surface::invokeOnBlur(event_);
}
