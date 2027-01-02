#include "CascadeLabels.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "SliderTrack.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

uikit::CascadeLabels::CascadeLabels(mref<SharedPtr<SliderTrack>> track_) :
	InheritMeta(ReflowClassList {}),
	_track(hg::move(track_)),
	_labels(),
	_used(0u),
	_positions(),
	_focused() {}

uikit::CascadeLabels::~CascadeLabels() = default;

string uikit::CascadeLabels::getTag() const noexcept {
	return std::format(R"(CascadeLabels <{:#x}>)", reinterpret_cast<u64>(this));
}

SharedPtr<uikit::Text> uikit::CascadeLabels::label(const u32 index_) const {
	return _labels[index_];
}

void uikit::CascadeLabels::build() {
	// Near, up to three borders and far
	for (u32 i = 0u; i < 5u; ++i) {
		_labels.emplace_back(make_sptr<Text>(ReflowClassList { UikitComponentNames::cascadeLabel }, nullptr));
		addChild(_labels.back());
	}
}

void uikit::CascadeLabels::show(const std::span<const f32> metres_) {

	auto moved = _used != metres_.size();
	_used = static_cast<u32>(metres_.size());

	// A label follows its handle also while its text stays the same
	for (u32 border = 0u; border + 2u < _used; ++border) {
		const auto position = _track->position(border);
		moved |= std::exchange(_positions[border], position) != position;
	}

	if (moved) {
		markAsPending(true, true);
	}

	for (u32 i = 0u; i < _used; ++i) {
		const auto metres = metres_[i];
		const auto text = i + 1u == _used ? std::format("{:.0f} m", metres) : std::format("{:.0f}", metres);
		if (_labels[i]->getText() != text) {
			_labels[i]->setText(text);
		}
	}

	for (u32 i = _used; i < _labels.size(); ++i) {
		if (not _labels[i]->getText().empty()) {
			_labels[i]->setText(string {});
		}
	}
}

void uikit::CascadeLabels::focus(const u32 border_, const bool focused_) {

	// The blur of the old border may come after the focus of the new one
	if (focused_) {
		_focused = border_;

	} else if (_focused != None && *_focused == border_) {
		_focused = None;

	} else {
		return;
	}

	markAsPending(true, true);
}

void uikit::CascadeLabels::applyLayout(ref<ReflowState> state_) {

	const auto& axis = _track->getLayoutState();
	const auto left = axis.layoutOffset.x;
	const auto right = left + axis.layoutSize.x;
	const auto top = getLayoutState().layoutOffset.y;

	// Label 0 is near, the last one far, between them the label of border i - 1
	const auto last = _used - 1u;
	const auto xOf = [&](const u32 index_) {
		const auto position = index_ == 0u ? 0. : index_ == last ? 1. : _track->position(index_ - 1u);
		const auto width = _labels[index_]->getLayoutState().computeSize.x;
		return std::clamp(_track->centreOf(position) - width / 2.F, left, std::max(right - width, left));
	};

	// 0 is near, which has no handle, so it says that no label is pinned
	const auto pinned = _focused != None && *_focused + 1u < last ? *_focused + 1u : 0u;
	const auto pinnedX = xOf(pinned);
	const auto pinnedEnd = pinnedX + _labels[pinned]->getLayoutState().computeSize.x;
	const auto hidesBelowPinned = [&](const u32 index_, const f32 x_) {
		const auto width = _labels[index_]->getLayoutState().computeSize.x;
		return pinned != 0u && index_ != pinned && x_ < pinnedEnd && pinnedX < x_ + width;
	};

	// A hidden far label is in nobody's way
	const auto farX = hidesBelowPinned(last, xOf(last)) ? right : xOf(last);
	auto end = left;
	for (u32 i = 0u; i < _labels.size(); ++i) {

		auto& label = *_labels[i];
		const auto size = label.getLayoutState().computeSize;
		const auto x = i < _used ? xOf(i) : left;

		const auto fits = i == 0u || i == last || i == pinned || (x >= end && x + size.x <= farX);
		if (i < _used && fits && not hidesBelowPinned(i, x)) {
			label.state().set(WidgetStateFlagBits::eVisible);
			end = x + size.x;

		} else {
			label.state().unset(WidgetStateFlagBits::eVisible);
		}

		const auto childState = state_.getStateOf(_labels[i]);
		childState->layoutOffset = math::vec2 { x, top };
		childState->layoutSize = size;
	}
}
