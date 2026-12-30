#include "VScrollBox.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

import Engine.Logging;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

VScrollBox::VScrollBox() :
	VerticalLayout(),
	_scrollTrack(),
	_scrollThumb(),
	_overflow() {}

VScrollBox::~VScrollBox() = default;

string VScrollBox::getTag() const noexcept {
	return std::format(R"(VScrollBox <{:#x}>)", reinterpret_cast<u64>(this));
}

void VScrollBox::setScrollTrack(cref<sptr<Widget>> track_) {

	track_->setParent(shared_from_this());

	if (_scrollTrack && _scrollTrack->parent().get() == this) {
		_scrollTrack->setParent(nullptr);
	}

	_scrollTrack = track_;
	markAsPending(true, true);
}

void VScrollBox::setScrollThumb(cref<sptr<Widget>> thumb_) {

	thumb_->setParent(shared_from_this());

	if (_scrollThumb && _scrollThumb->parent().get() == this) {
		_scrollThumb->setParent(nullptr);
	}

	_scrollThumb = thumb_;
	markAsPending(true, true);
}

f32 VScrollBox::getScrollValue() const noexcept {
	return _overflow > 0.F ? std::clamp(_scrollDistance / _overflow, 0.F, 1.F) : 0.F;
}

void VScrollBox::scrollTo(cref<math::vec2> point_, cref<math::vec2> size_) {

	if (not canScroll()) {
		return;
	}

	const auto padding = this->get<attr::BoxLayout::padding>();
	const auto top = _layoutState.layoutOffset.y + padding.y;
	const auto bottom = _layoutState.layoutOffset.y + _layoutState.layoutSize.y - padding.w;

	// Upwards to the child's top, downwards by the hidden part, but never so far that the top leaves
	const auto above = point_.y - top;
	const auto delta = above < 0.F ? above : std::clamp(point_.y + size_.y - bottom, 0.F, above);
	if (delta == 0.F) {
		return;
	}

	_scrollDistance = std::clamp(_scrollDistance + delta, 0.F, _overflow);
	markAsPending(true, false);
}

void VScrollBox::render(const ptr<ReflowCommandBuffer> cmd_) {

	const auto padding = this->get<attr::BoxLayout::padding>();

	const auto off = _layoutState.layoutOffset + math::fvec2 { padding.x, padding.y };
	const auto size = _layoutState.layoutSize - math::fvec2 { padding.x + padding.z, padding.y + padding.w };

	const math::Extent2f32 scissor { size.x, size.y, off.x, off.y };
	cmd_->pushIntersectScissor(scissor);

	/**/

	VerticalLayout::render(cmd_);

	/**/

	if (_scrollTrack) {
		_scrollTrack->render(cmd_);
	}

	if (_scrollThumb) {
		_scrollThumb->render(cmd_);
	}

	/**/

	cmd_->popScissor();
}

PrefetchSizing VScrollBox::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {

	const auto min = algorithm::unitAbsMin(this->get<attr::BoxLayout::minWidth>(), this->get<attr::BoxLayout::minHeight>());
	const auto max = algorithm::unitAbsMax(this->get<attr::BoxLayout::maxWidth>(), this->get<attr::BoxLayout::maxHeight>());

	auto layout = VerticalLayout::prefetchSizing(axis_, state_);
	layout.minSizing.y = std::clamp(0.F, min.y, max.y);
	return layout;
}

void VScrollBox::computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) {
	return VerticalLayout::computeSizing(axis_, passState_);
}

void VScrollBox::applyLayout(ref<ReflowState> state_) {

	/**/

	const auto gaps = algorithm::placedGapCount(ReflowAxis::eYAxis, { _children.data(), _children.size() });
	auto mayOccupiedSpace = this->get<attr::BoxLayout::padding>().y +
		this->get<attr::BoxLayout::padding>().w +
		this->get<attr::FlexLayout::rowGap>() * static_cast<f32>(gaps);

	for (const auto& child : *children()) {
		mayOccupiedSpace += child->getLayoutState().computeSize.y;
	}

	_overflow = std::max(mayOccupiedSpace - getLayoutState().layoutSize.y, 0.F);

	// A box without height, hidden or not laid out yet, keeps the distance
	if (getLayoutState().layoutSize.y > 0.F && _scrollDistance > _overflow && not isFocusInside(*this)) {
		_scrollDistance = _overflow;
	}

	/**/

	// Warning: This is a bit hacky and unclean
	const auto preserveOffset = getLayoutState().layoutOffset;
	getLayoutState().layoutOffset.y -= _scrollDistance;

	algorithm::layout(
		{
			.mainAxis = ReflowAxis::eYAxis,
			.anchor = getLayoutState().layoutOffset,
			.span = getLayoutState().layoutSize,
			.gapping = { this->get<attr::FlexLayout::colGap>(), this->get<attr::FlexLayout::rowGap>() },
			.padding = this->get<attr::BoxLayout::padding>(),
			.align = this->get<attr::FlexLayout::align>(),
			.justify = this->get<attr::FlexLayout::justify>()
		},
		children()
	);

	// Warning: This is the offset restoration corresponding to the hack above
	getLayoutState().layoutOffset = preserveOffset;
}

EventReply VScrollBox::invokeOnWheel(ref<const WheelEvent> event_) {

	if (_children.empty()) {
		_scrollDistance = 0.F;
		return VerticalLayout::invokeOnWheel(event_);
	}

	if (not canScroll() || event_._value.y == 0.F) {
		return VerticalLayout::invokeOnWheel(event_);
	}

	constexpr float scrollInvSpeed = 32.F;
	const auto diff { event_._value * scrollInvSpeed };

	// From the end of the content, so empty space below goes away with this step
	_scrollDistance = std::clamp(std::min(_scrollDistance, _overflow) - diff.y, 0.F, _overflow);

	markAsPending(true, false);
	return EventResponse::eConsumed;
}

bool VScrollBox::canScroll() const noexcept {
	// Empty space kept past the end counts, a scroll removes it
	return _overflow > 0.F || _scrollDistance > 0.F;
}
