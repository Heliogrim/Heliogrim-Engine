#include "CascadeSplit.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>
#include <Engine.Reflow/Widget/SettleEdits.hpp>

#include "SliderHandle.hpp"
#include "SliderMapping.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// In every build, a wrong count writes past the borders
	void checkArguments(const f32 near_, const f32 far_, const u32 count_);

	// The borders of the formula for this spacing
	[[nodiscard]] uikit::CascadeSplitValue spaced(
		const f32 near_,
		const f32 far_,
		const f32 lambda_,
		const u32 count_
	);
}

/**/

uikit::CascadeSplit::CascadeSplit(
	mref<SharedPtr<SliderTrack>> track_,
	mref<SharedPtr<Slider>> blend_,
	const f32 near_,
	const f32 far_,
	const u32 count_
) :
	InheritMeta(
		clone(track_),
		SliderScale::eLinear,
		CascadeSplitDataAttributes { spaced(near_, far_, 0.5F, count_) }
	),
	_blend(hg::move(blend_)),
	_labels(make_sptr<CascadeLabels>(clone(track_))),
	_words(),
	_near(near_),
	_far(far_),
	_count(count_) {

	// The blend goes below the track, which the base has taken as its only content
	auto column = make_sptr<VerticalLayout>();
	// The words at the ends of the blend
	const auto ends = make_sptr<HorizontalLayout>();
	const auto word = [this, &ends](const bool log_, const StringView text_) {
		auto button = make_sptr<ActionButton>();
		// The blend has Home and End for the same
		button->takesFocus = false;
		button->set<attr::BoxLayout::widthShrink>(0.F);
		button->set<attr::BoxLayout::heightShrink>(0.F);

		auto text = make_sptr<Text>(ReflowClassList { UikitComponentNames::cascadeEndText }, nullptr);
		text->setText(string { text_ });
		text->stateHost = button;
		text->setParent(button);
		button->addChild(text);

		ends->addChild(button);
		_words[log_] = ::hg::move(button);
	};
	word(false, "Linear"sv);
	ends->addChild(makeSpacer(UikitComponentNames::sliderGap));
	ends->addChild(_blend);
	ends->addChild(makeSpacer(UikitComponentNames::sliderGap));
	word(true, "Log"sv);

	_labels->build();
	column->addChild(track_);
	column->addChild(_labels);
	column->addChild(ends);
	_children.setChild(column);
}

uikit::CascadeSplit::~CascadeSplit() = default;

string uikit::CascadeSplit::getTag() const noexcept {
	return std::format(R"(CascadeSplit <{:#x}>)", reinterpret_cast<u64>(this));
}

uikit::CascadeSplit::value_type uikit::CascadeSplit::value() const noexcept {
	return taken(SliderInput::value());
}

SharedPtr<uikit::Text> uikit::CascadeSplit::label(const u32 index_) const {
	return _labels->label(index_);
}

void uikit::CascadeSplit::setRange(const f32 near_, const f32 far_) {
	checkArguments(near_, far_, _count);
	if (near_ == _near && far_ == _far) {
		return;
	}

	// The handler of the eCancel may drop the widget, or set the other property
	const auto self = shared_from_this();
	settleEdit();
	respace(near_, far_, _count);
}

void uikit::CascadeSplit::setCount(const u32 count_) {
	checkArguments(_near, _far, count_);
	if (count_ == _count) {
		return;
	}

	// The handler of the eCancel may drop the widget, or set the other property
	const auto self = shared_from_this();
	settleEdit();
	respace(_near, _far, count_);
}

void uikit::CascadeSplit::setValue(const value_type next_) {

	const auto next = taken(next_);
	if (next == value()) {
		return;
	}

	const auto self = shared_from_this();
	_blend->settleEdit();
	SliderInput::setValue(next);
}

void uikit::CascadeSplit::setDefaultValue(Opt<value_type> default_) {

	if (default_ != None) {
		default_ = taken(default_.value());
	}

	SliderInput::setDefaultValue(hg::move(default_));
}

void uikit::CascadeSplit::setMixed(const bool mixed_) {

	_mixed = mixed_;
	// Also the handles not in use, a new count shows them
	for (u32 border = 0u; border < 3u; ++border) {
		_track->setMixed(border, mixed_);
	}

	_blend->setMixed(mixed_);
}

bool uikit::CascadeSplit::isEditing() const noexcept { return isDragging() || _blend->isEditing(); }

void uikit::CascadeSplit::reset() {

	const auto self = beginReset();
	if (self == nullptr) {
		return;
	}

	const auto next = _default.value();
	_blend->settleEdit();

	setMixed(false);
	send(next, InputChangePhase::eCommit);
}

void uikit::CascadeSplit::enable() {
	_blend->enable();
	SliderInput::enable();
	lockWords();
}

void uikit::CascadeSplit::disable() {
	// A listener of the cancel may drop the last reference
	const auto self = shared_from_this();
	_blend->disable();
	SliderInput::disable();
	lockWords();
}

void uikit::CascadeSplit::setReadOnly(const bool readOnly_) {
	const auto self = shared_from_this();
	_blend->setReadOnly(readOnly_);
	SliderInput::setReadOnly(readOnly_);
	lockWords();
}

void uikit::CascadeSplit::onBindingMissing(const StringView slot_, const bool missing_) {

	const auto self = shared_from_this();
	if (slot_ == attr::InputData::value) {
		_blend->onBindingMissing(slot_, missing_);
	}

	SliderInput::onBindingMissing(slot_, missing_);
	lockWords();
}

void uikit::CascadeSplit::settleEdit() {
	const auto self = shared_from_this();
	_blend->settleEdit();
	SliderInput::settleEdit();
}

f64 uikit::CascadeSplit::distance() const noexcept { return (range().y - range().x) / 200.0; }

math::dvec2 uikit::CascadeSplit::range() const noexcept {
	return { static_cast<f64>(_near), static_cast<f64>(_far) };
}

math::dvec2 uikit::CascadeSplit::bounds(const u32 border_, ref<const value_type> base_) const noexcept {

	const auto& borders = base_.borders;
	const auto start = static_cast<f64>(borders[border_]);

	const auto left = border_ == 0u || not std::isfinite(borders[border_ - 1u]) ?
		range().x :
		static_cast<f64>(borders[border_ - 1u]);
	const auto right = border_ + 2u >= _count || not std::isfinite(borders[border_ + 1u]) ?
		range().y :
		static_cast<f64>(borders[border_ + 1u]);

	// Never pushes a border which starts closer than the distance
	return { std::min(start, left + distance()), std::max(start, right - distance()) };
}

f32 uikit::CascadeSplit::constrained(
	const f64 requested_,
	const u32 border_,
	ref<const value_type> base_
) const noexcept {
	const auto limit = bounds(border_, base_);
	return static_cast<f32>(std::clamp(std::clamp(requested_, limit.x, limit.y), range().x, range().y));
}

uikit::CascadeSplit::value_type uikit::CascadeSplit::taken(value_type value_) const noexcept {

	for (auto border = _count - 1u; border < value_.borders.size(); ++border) {
		value_.borders[border] = 0.F;
	}

	return value_;
}

void uikit::CascadeSplit::moved(const u32 border_, const f64 position_, const InputChangePhase phase_) {

	if (_gestureStart == None && not std::isfinite(value().borders[border_])) {
		showValue();
		return;
	}

	if (not openGesture(phase_, isMixed())) {
		return;
	}

	const auto start = _gestureStart.value();
	const auto cancel = phase_ == InputChangePhase::eCancel;

	// A border which was not moved comes back bit for bit
	auto next = start;
	const auto was = static_cast<f64>(start.borders[border_]);
	if (not cancel && position_ != positionOf(was, range(), SliderScale::eLinear)) {
		next.borders[border_] = constrained(valueAt(position_, range(), SliderScale::eLinear), border_, start);
	}

	setMixed(cancel && _gestureMixed);
	if (phase_ != InputChangePhase::eLive) {
		_gestureStart = None;
	}

	send(next, phase_);
}

void uikit::CascadeSplit::blended(const InputChangePhase phase_) {

	// Before the cancel of a border, which writes the old lambda back into the blend
	const auto lambda = static_cast<f32>(_blend->value());
	if (_track->isDragging()) {
		_track->cancelDrag();
	}

	const auto cancel = phase_ == InputChangePhase::eCancel;
	if (not openGesture(phase_, isMixed())) {
		return;
	}

	const auto next = cancel ? _gestureStart.value() : spaced(_near, _far, lambda, _count);

	setMixed(cancel && _gestureMixed);
	if (phase_ != InputChangePhase::eLive) {
		_gestureStart = None;
	}

	send(next, phase_);
}

void uikit::CascadeSplit::commitKey(const u32 border_, const f64 requested_) {

	auto next = value();
	const auto current = next.borders[border_];
	// A key which asks for nothing new keeps a border outside near and far
	if (not std::isfinite(current) || static_cast<f32>(requested_) == current) {
		return;
	}

	next.borders[border_] = constrained(requested_, border_, next);
	if (next.borders[border_] == current) {
		return;
	}

	setMixed(false);
	send(next, InputChangePhase::eCommit);
}

void uikit::CascadeSplit::spaceToEnd(const bool log_) {

	settleEdit();
	if (not isEditable() || not _blend->isEditable()) {
		return;
	}

	// Also the end the blend already stands on, a border may have been moved by hand
	const auto next = spaced(_near, _far, log_ ? 1.F : 0.F, _count);
	if (next == value() && not isMixed()) {
		return;
	}

	setMixed(false);
	send(next, InputChangePhase::eCommit);
}

void uikit::CascadeSplit::respace(const f32 near_, const f32 far_, const u32 count_) {

	_near = near_;
	_far = far_;
	_count = count_;
	_track->setUsed(count_ - 1u);

	if (_default != None) {
		SliderInput::setDefaultValue(spaced(near_, far_, _default->lambda, count_));
	}
	write(spaced(near_, far_, value().lambda, count_));

	// Last, so a blur listener sees a finished split and may call a setter or drop it
	const auto kept = _track->handle(0u);
	for (u32 unused = count_ - 1u; unused < 3u; ++unused) {
		moveFocusOut(_track->handle(unused), kept);
	}
}

void uikit::CascadeSplit::write(const value_type next_) {

	getDataAttributes().update<attr::InputData::value>(next_);

	// A drag keeps its handle and the bounds of its start
	if (isDragging()) {
		showFills();

	} else {
		showValue();
	}
}

void uikit::CascadeSplit::showValue() {

	const auto shown = value();
	for (u32 border = 0u; border + 1u < _count; ++border) {

		const auto depth = shown.borders[border];
		_track->setPosition(border, positionOf(static_cast<f64>(depth), range(), SliderScale::eLinear));

		const auto limit = std::isfinite(depth) ? bounds(border, shown) : range();
		_track->setBounds(
			border,
			positionOf(limit.x, range(), SliderScale::eLinear),
			positionOf(limit.y, range(), SliderScale::eLinear)
		);
	}

	showFills();

	// Not through setValue(), which would end a press on the blend
	_blend->getDataAttributes().update<attr::InputData::value>(static_cast<f64>(shown.lambda));
	_blend->tick();
}

void uikit::CascadeSplit::showFills() {
	for (u32 segment = 0u; segment < 4u; ++segment) {
		const auto used = segment < _count;
		_track->setFill(
			segment,
			not used || segment == 0u ? 0.0 : _track->position(segment - 1u),
			not used ? 0.0 : segment + 1u == _count ? 1.0 : _track->position(segment)
		);
	}
	showLabels();
}

void uikit::CascadeSplit::showLabels() {

	const auto shown = value();
	std::array<f32, 5> metres { _near };
	for (u32 border = 0u; border + 1u < _count; ++border) {
		metres[border + 1u] = shown.borders[border];
	}
	metres[_count] = _far;

	_labels->show(std::span { metres }.first(_count + 1u));
}

void uikit::CascadeSplit::lockWords() {
	for (const auto& word : _words) {
		word->setEnabled(isEditable());
	}
}

SharedPtr<uikit::CascadeSplit> uikit::makeCascadeSplit(const f32 near_, const f32 far_, const u32 count_) {

	checkArguments(near_, far_, count_);

	// Built for four cascades, what a smaller count leaves over is hidden
	auto track = makeSliderTrack(
		SliderTrackNames {
			.track = UikitComponentNames::cascadeTrack,
			.bar = UikitComponentNames::cascadeAxis,
			.fills = {
				UikitComponentNames::cascadeSegment,
				UikitComponentNames::cascadeSegmentAlt,
				UikitComponentNames::cascadeSegmentFar,
				UikitComponentNames::cascadeSegmentFarAlt
			},
			.handle = UikitComponentNames::cascadeBorder,
			.handleMixed = UikitComponentNames::cascadeBorderMixed
		},
		3u
	);
	track->setUsed(count_ - 1u);
	auto blend = makeSlider();
	blend->getDataAttributes().update<attr::InputData::precision>(InputFloatPrecision::eF32);

	auto result = make_sptr<CascadeSplit>(clone(track), clone(blend), near_, far_, count_);
	const auto column = result->_children.getChild();
	column->setParent(result);
	for (const auto& row : *column->children()) {
		row->setParent(column);
		if (row != track) {
			for (const auto& child : *row->children()) {
				child->setParent(row);
			}
		}
	}

	for (const auto log : { false, true }) {
		result->_words[log]->onClick = CascadeSplit::weakly(result, [log](CascadeSplit& split_) {
			split_.spaceToEnd(log);
		});
	}

	// A press gives its border the focus, so this covers the held one
	const auto labels = wptr<CascadeLabels> { result->_labels };
	for (u32 border = 0u; border < 3u; ++border) {
		const auto focus = [labels, border](const bool focused_) {
			if (const auto shown = labels.lock(); shown != nullptr) {
				shown->focus(border, focused_);
			}
			return EventResponse::eUnhandled;
		};
		::hg::discard = track->handle(border)->onFocus([focus](ref<const FocusEvent>) { return focus(true); });
		::hg::discard = track->handle(border)->onBlur([focus](ref<const FocusEvent>) { return focus(false); });
	}

	// As a tick, a layout may come before the first one
	result->showValue();

	// Held during the call, a listener may drop the split
	const auto weak = wptr<CascadeSplit> { result };
	::hg::discard = blend->onInputChange([weak](ref<const InputChangeEvent> event_) {
		if (const auto split = weak.lock(); split != nullptr) {
			split->blended(event_.phase);
		}
		return EventResponse::eConsumed;
	});

	track->onMove = CascadeSplit::weakly(
		result,
		[](CascadeSplit& split_, const u32 border_, const f64 position_, const InputChangePhase phase_) {
			split_.moved(border_, position_, phase_);
		}
	);
	track->onStep = CascadeSplit::weakly(result, [](CascadeSplit& split_, const u32 border_, const f64 steps_) {
		split_._blend->settleEdit();
		const auto current = static_cast<f64>(split_.value().borders[border_]);
		split_.commitKey(border_, steppedValue(current, steps_, 0.0, split_.range(), SliderScale::eLinear));
	});
	track->onEdge = CascadeSplit::weakly(result, [](CascadeSplit& split_, const u32 border_, const bool upper_) {
		split_._blend->settleEdit();
		const auto current = static_cast<f64>(split_.value().borders[border_]);
		const auto range = split_.range();
		split_.commitKey(border_, upper_ ? std::max(current, range.y) : std::min(current, range.x));
	});

	return result;
}

/**/

namespace {
	void checkArguments(const f32 near_, const f32 far_, const u32 count_) {

		const auto finite = std::isfinite(near_) && std::isfinite(far_);
		if (count_ < 2u || count_ > 4u || not finite || near_ <= 0.F || near_ >= far_) {
			::hg::panic("CascadeSplit needs 2 to 4 cascades and 0 < near < far");
		}
	}

	uikit::CascadeSplitValue spaced(const f32 near_, const f32 far_, const f32 lambda_, const u32 count_) {

		auto result = uikit::CascadeSplitValue { .lambda = lambda_ };
		for (u32 border = 0u; border + 1u < count_; ++border) {
			result.borders[border] = engine::graphics::cascadeSplitDepth(near_, far_, lambda_, border, count_);
		}

		return result;
	}
}
