#include "SliderTrack.hpp"

#include "SliderHandle.hpp"
#include "TextEditInternal.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// Into 0..1, NaN becomes 0: a stored NaN never equals itself and would mark the track on every set
	[[nodiscard]] f64 unit(const f64 position_) noexcept;
}

uikit::SliderTrack::SliderTrack(ref<const SliderTrackNames> names_, const u32 handles_) :
	InheritMeta(ReflowClassList { names_.track }),
	_names(names_),
	_positions(handles_, 0.),
	_fills(names_.fills.size()),
	_drag(),
	_bar(),
	_fillSurfaces(),
	_handles(),
	onMove() {}

uikit::SliderTrack::~SliderTrack() = default;

string uikit::SliderTrack::getTag() const noexcept {
	return std::format(R"(SliderTrack <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::SliderTrack::setPosition(const u32 handle_, const f64 position_) {
	moveTo(handle_, bounded(handle_, position_));
}

f64 uikit::SliderTrack::position(const u32 handle_) const noexcept {
	return _positions[handle_];
}

void uikit::SliderTrack::setFill(const u32 fill_, const f64 low_, const f64 high_) {
	const auto next = std::pair { unit(low_), unit(high_) };
	if (_fills[fill_] != next) {
		_fills[fill_] = next;
		markAsPending(true, true);
	}
}

bool uikit::SliderTrack::isDragging() const noexcept {
	return dragged().has_value();
}

Opt<u32> uikit::SliderTrack::dragged() const noexcept {
	return _drag.has_value() && _drag->active ? Opt<u32> { _drag->handle } : None;
}

void uikit::SliderTrack::cancelDrag() {
	endDrag(false);
}

SharedPtr<uikit::SliderHandle> uikit::SliderTrack::handle(const u32 index_) const {
	return _handles[index_];
}

f32 uikit::SliderTrack::travel() const noexcept {
	const auto size = layout::outerToInnerSize(getLayoutAttributes(), getLayoutState().layoutSize);
	return std::max(size.x - handleWidth(), 0.F);
}

void uikit::SliderTrack::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();

	const auto disabled = static_cast<bool>(styleStates() & InteractiveStateFlagBits::eDisable);
	for (const auto& handle : _handles) {
		handle->setStyleState(InteractiveStateFlagBits::eDisable, disabled);
	}

	// Last, the handler of the eCancel may drop the widget
	if (disabled) {
		cancelDrag();
	}
}

void uikit::SliderTrack::applyLayout(ref<ReflowState> state_) {

	const auto& layout = getLayoutAttributes();
	const auto innerOffset = layout::outerToInnerOffset(layout, getLayoutState().layoutOffset);
	const auto innerSize = layout::outerToInnerSize(layout, getLayoutState().layoutSize);

	const auto place = [&](ref<const sptr<Widget>> child_, const f32 x_, const f32 width_) {
		const auto height = std::clamp(child_->getLayoutState().computeSize.y, 0.F, std::max(innerSize.y, 0.F));
		const auto childState = state_.getStateOf(child_);
		childState->layoutOffset = math::vec2 { x_, innerOffset.y + (innerSize.y - height) / 2.F };
		childState->layoutSize = math::vec2 { width_, height };
	};

	/**/

	const auto left = innerOffset.x;
	const auto right = left + std::max(innerSize.x, 0.F);
	place(_bar, left, right - left);

	// A fill runs between two centres, at the ends of the range to the ends of the bar
	const auto edge = [&](const f64 position_) {
		return position_ <= 0. ? left : position_ >= 1. ? right : centreOf(position_);
	};

	for (u32 i = 0u; i < _fills.size(); ++i) {
		const auto from = edge(_fills[i].first);
		place(_fillSurfaces[i], from, std::max(edge(_fills[i].second) - from, 0.F));
	}

	const auto width = handleWidth();
	for (u32 i = 0u; i < _handles.size(); ++i) {
		place(_handles[i], centreOf(_positions[i]) - width / 2.F, width);
	}
}

EventReply uikit::SliderTrack::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	const auto span = travel();
	if (event_._button != ::hg::engine::input::mouse::left
		|| (styleStates() & InteractiveStateFlagBits::eDisable)
		|| span <= 0.F) {
		return EventResponse::eUnhandled;
	}

	cancelDrag();

	const auto x = static_cast<f32>(event_._pointer.x);
	const auto index = pickHandle(x);
	const auto target = _handles[index];
	_drag = Drag { .handle = index, .pressX = x };

	if (std::abs(x - centreOf(_positions[index])) > handleWidth() / 2.F) {
		// Beside the handles: the centre jumps to the mouse and the drag is on
		const auto jumped = bounded(index, static_cast<f64>((x - centreOf(0.)) / span));
		_drag->active = true;
		_drag->start = _positions[index];
		_drag->anchor = { .from = jumped, .factor = scrubFactor(event_._modifier) };
		moveDragged(jumped);

		// The handler of the jump ended the gesture, e.g. by disabling the track
		if (not _drag.has_value()) {
			return EventReply::handled();
		}
	}

	return EventReply::handled().withCapture().withFocus(target);
}

EventReply uikit::SliderTrack::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left || not _drag.has_value()) {
		return EventResponse::eUnhandled;
	}

	endDrag(true);
	return EventReply::handled();
}

EventReply uikit::SliderTrack::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {

	if (not _drag.has_value()) {
		return EventResponse::eUnhandled;
	}

	if ((event_._button & ::hg::engine::input::mouse::left) == 0u) {
		cancelDrag();
		return EventReply::consumed().withRelease();
	}

	const auto dx = static_cast<f32>(event_._pointer.x) - _drag->pressX;
	if (not _drag->active) {
		if (std::abs(dx) < scrubThreshold) {
			return EventResponse::eConsumed;
		}

		// Read here and not at the press, the owner may have moved the handle since
		_drag->active = true;
		_drag->start = _positions[_drag->handle];
		_drag->anchor = { .from = _drag->start, .factor = scrubFactor(event_._modifier) };
	}

	const auto span = travel();
	if (span > 0.F) {
		moveDragged(scrubTarget(_drag->anchor, dx, 10. / static_cast<f64>(span), event_._modifier, 0., 1.));
	}

	return EventResponse::eConsumed;
}

void uikit::SliderTrack::build() {

	_bar = makeStateSurface(_names.bar);
	addChild(_bar);

	for (const auto& name : _names.fills) {
		_fillSurfaces.emplace_back(makeStateSurface(name));
		addChild(_fillSurfaces.back());
	}

	for (u32 i = 0u; i < _positions.size(); ++i) {
		_handles.emplace_back(make_sptr<SliderHandle>(_names.handle));
		addChild(_handles.back());
	}
}

f32 uikit::SliderTrack::handleWidth() const noexcept {
	return std::max(_handles.front()->getLayoutState().computeSize.x, 0.F);
}

f32 uikit::SliderTrack::centreOf(const f64 position_) const noexcept {
	const auto left = layout::outerToInnerOffset(getLayoutAttributes(), getLayoutState().layoutOffset).x;
	return left + handleWidth() / 2.F + static_cast<f32>(position_) * travel();
}

u32 uikit::SliderTrack::pickHandle(const f32 x_) const noexcept {

	u32 nearest = 0u;
	for (u32 i = 1u; i < _positions.size(); ++i) {
		if (std::abs(x_ - centreOf(_positions[i])) < std::abs(x_ - centreOf(_positions[nearest]))) {
			nearest = i;
		}
	}

	return nearest;
}

f64 uikit::SliderTrack::bounded(const u32, const f64 position_) const noexcept {
	return unit(position_);
}

void uikit::SliderTrack::moveTo(const u32 handle_, const f64 position_) {
	if (_positions[handle_] != position_) {
		_positions[handle_] = position_;
		markAsPending(true, true);
	}
}

void uikit::SliderTrack::moveDragged(const f64 position_) {

	const auto index = _drag->handle;
	const auto next = bounded(index, position_);
	if (next == _positions[index]) {
		return;
	}

	moveTo(index, next);
	_drag->live = true;
	emit(index, next, InputChangePhase::eLive);
}

void uikit::SliderTrack::endDrag(const bool commit_) {

	if (not _drag.has_value()) {
		return;
	}

	// Closed before the handler runs, which may start over or cancel
	const auto drag = *_drag;
	_drag = None;

	if (not drag.live) {
		return;
	}

	if (commit_ && _positions[drag.handle] != drag.start) {
		emit(drag.handle, _positions[drag.handle], InputChangePhase::eCommit);
		return;
	}

	moveTo(drag.handle, drag.start);
	emit(drag.handle, drag.start, InputChangePhase::eCancel);
}

void uikit::SliderTrack::emit(const u32 handle_, const f64 position_, const InputChangePhase phase_) {

	// The owner may drop the widget in its handler
	const auto self = shared_from_this();
	if (const auto hook = onMove) {
		hook(handle_, position_, phase_);
	}
}

void uikit::SliderTrack::blurred(ref<const SliderHandle> handle_) {
	if (_drag.has_value() && _handles[_drag->handle].get() == &handle_) {
		cancelDrag();
	}
}

SharedPtr<uikit::SliderTrack> uikit::makeSliderTrack(ref<const SliderTrackNames> names_, const u32 handles_) {
	auto track = make_sptr<SliderTrack>(names_, handles_);
	track->build();
	return track;
}

/**/

namespace {
	f64 unit(const f64 position_) noexcept {
		return position_ > 0. ? std::min(position_, 1.) : 0.;
	}
}
