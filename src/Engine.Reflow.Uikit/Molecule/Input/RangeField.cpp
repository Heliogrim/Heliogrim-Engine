#include "RangeField.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "TextEditInternal.hpp"
#include "TextEditSteps.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Desc/Surface.hpp"
#include "../Layout/Stack.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] bool same(const f64 left_, const f64 right_) noexcept;

	[[nodiscard]] std::pair<f64, f64> textSpan(const f64 value_, const InputFloatPrecision precision_);
}

RangeField::RangeField(
	mref<SharedPtr<Widget>> content_,
	mref<SharedPtr<uikit::RangeSlider>> slider_,
	mref<numbers_type> numbers_
) :
	InheritMeta(
		hg::move(content_),
		hg::move(slider_),
		hg::move(numbers_),
		RangeFieldDataAttributes { math::dvec2 {} }
	) {}

RangeField::~RangeField() = default;

string RangeField::getTag() const noexcept { return "RangeField"; }

void RangeField::tick() {

	// As SliderField::tick, a bound value arrives in the slot and a part in use takes it later
	const auto now = value();
	const auto shown = _slider->value();
	if (not _slider->isEditing() && not (same(now.x, shown.x) && same(now.y, shown.y))) {
		// Past setValue(), which cancels a press on a handle
		::hg::discard = _slider->getDataAttributes().update<attr::InputData::value>(now);
		_slider->tick();
	}

	for (u32 end = 0u; end < 2u; ++end) {
		if (not _numbers[end]->isEditing() && not same(now[end], _numbers[end]->value())) {
			_numbers[end]->setValue(now[end]);
		}
	}

	updateNumberLimits();
	showMessage();
}

SharedPtr<InputFloat> RangeField::number(const u32 end_) const noexcept { return _numbers[end_]; }

void RangeField::setValue(const value_type next_) {
	// The handler of the eCancel of a running drag may drop the field
	const auto self = shared_from_this();
	// First, that eCancel writes the start into the numbers and the slot
	_slider->setValue(next_);
	_numbers[0u]->setValue(next_.x);
	_numbers[1u]->setValue(next_.y);
	writeSlot(next_);
	updateNumberLimits();
}

void RangeField::setDefaultValue(Opt<value_type> default_) {
	_slider->setDefaultValue(default_);
	for (u32 end = 0u; end < 2u; ++end) {
		_numbers[end]->setDefaultValue(default_ != None ? Opt<f64> { SomeVal<f64>((*default_)[end]) } : Opt<f64> {});
	}
	Input::setDefaultValue(hg::move(default_));
}

void RangeField::setMixed(const u32 end_, const bool mixed_) {
	_slider->setMixed(end_, mixed_);
	_numbers[end_]->setMixed(mixed_);
}

void RangeField::setLimits(const f64 low_, const f64 high_) {
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { low_, high_ });
	updateNumberLimits();
}

void RangeField::setPrecision(const InputFloatPrecision precision_) {
	SliderFieldInput::setPrecision(precision_);
	updateNumberLimits();
}

RangeField::value_type RangeField::gestureDelta() const noexcept {
	// Only one part runs a gesture at a time, the others say 0
	return _slider->gestureDelta() + math::dvec2 { _numbers[0u]->gestureDelta(), _numbers[1u]->gestureDelta() };
}

// The numbers would clamp the default by their own limits
bool RangeField::isChanged() const noexcept { return _slider->isChanged(); }

void RangeField::reset() {
	if (_default == None || _missing) {
		return;
	}

	const auto self = shared_from_this();
	_silent = true;
	_slider->reset();
	const auto next = _slider->value();
	for (u32 end = 0u; end < 2u; ++end) {
		// reset() drops the text and the marks, but clamps by the limits of before
		_numbers[end]->reset();
		_numbers[end]->setValue(next[end]);
	}
	_silent = false;

	writeSlot(next);
	updateNumberLimits();
	emit(InputChangePhase::eCommit);
}

void RangeField::onSliderInput(const InputChangePhase phase_) {
	if (_silent) {
		return;
	}

	const auto next = _slider->value();
	for (u32 end = 0u; end < 2u; ++end) {
		// The slider goes past open text, which would else commit on the blur that follows a press on the track
		if (_numbers[end]->isEditing()) {
			TextEditSteps::dropEdit(*_numbers[end]);
		}
		_numbers[end]->setMixed(_slider->isEndMixed(end));
		_numbers[end]->setValue(next[end]);
	}
	writeSlot(next);
	updateNumberLimits();

	// Last, a listener may change or drop the field
	emit(phase_);
}

void RangeField::onNumberInput(const u32 end_, const InputChangePhase phase_) {
	if (_silent) {
		return;
	}

	const auto before = value();
	auto next = before;
	next[end_] = _numbers[end_]->value();

	// The limits of a number reach as far as its text, which may lie a hair past the other end
	const auto opposite = before[1u - end_];
	if (phase_ != InputChangePhase::eCancel && std::isfinite(opposite)) {
		// An end from outside past the limits holds only up to them, the pair then stays reversed
		const auto limits = _slider->getDataAttributes().valueOf<attr::InputData::limits>();
		const auto bound = math::clamp(opposite, limits.x, limits.y);
		next[end_] = end_ == 0u ? std::min(next[end_], bound) : std::max(next[end_], bound);
		if (next[end_] != _numbers[end_]->value()) {
			_numbers[end_]->setValue(next[end_]);
			// A scrub held at the other end reports every move, as its number sees its value leave
			if (phase_ == InputChangePhase::eLive && next[end_] == before[end_]) {
				return;
			}
		}
	}
	writeSlot(next);
	_slider->setMixed(end_, _numbers[end_]->isMixed());
	// Past setValue(), which cancels a press on a handle: the blur of that very press commits the text
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::value>(next);
	_slider->tick();
	updateNumberLimits();

	emit(phase_);

	// A text refused against this end may fit now. A listener which shut the field left none behind
	auto& other = *_numbers[1u - end_];
	if (phase_ == InputChangePhase::eCommit && other.isDirty()) {
		other.updateValueAndValidity(true, true);
	}
}

void RangeField::updateNumberLimits() {
	const auto limits = _slider->getDataAttributes().valueOf<attr::InputData::limits>();
	const auto precision = _slider->getDataAttributes().valueOf<attr::InputData::precision>();
	const auto now = value();

	// An end which is not finite is no limit, as for the handles
	const auto lowMax = std::isfinite(now.y) ?
		math::clamp(textSpan(now.y, precision).second, limits.x, limits.y) :
		limits.y;
	const auto highMin = std::isfinite(now.x) ?
		math::clamp(textSpan(now.x, precision).first, limits.x, limits.y) :
		limits.x;

	::hg::discard = _numbers[0u]->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { limits.x, lowMax });
	::hg::discard = _numbers[1u]->getDataAttributes().update<attr::InputData::limits>(
		math::dvec2 { highMin, limits.y }
	);
}

SharedPtr<RangeField> uikit::makeRangeField(const StringView unit_, const SliderScale scale_) {

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	// The order is the one of Tab: the handles, the low number, the high one
	auto slider = makeRangeSlider(scale_);
	row->addChild(slider);
	slider->setParent(row);

	auto numbers = RangeField::numbers_type {};
	for (auto& number : numbers) {
		auto gap = makeSpacer(UikitComponentNames::sliderGap);
		row->addChild(gap);
		gap->setParent(row);

		auto slot = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::sliderNumber });
		row->addChild(slot);
		slot->setParent(row);

		number = makeInputFloat(unit_);
		slot->addChild(number);
		number->setParent(slot);
	}

	auto result = make_sptr<RangeField>(clone(row), clone(slider), RangeField::numbers_type { numbers });
	row->setParent(result);

	// The parts come with different limits and precisions
	result->setLimits(0., 1.);
	result->setPrecision(InputFloatPrecision::eF32);

	const auto weak = wptr<RangeField> { result };
	::hg::discard = slider->onInputChange(
		[weak](ref<const InputChangeEvent> event_) {
			// Held until the end, a listener may drop the field
			if (const auto field = weak.lock(); field != nullptr) {
				field->onSliderInput(event_.phase);
			}
			return EventResponse::eConsumed;
		}
	);
	for (u32 end = 0u; end < 2u; ++end) {
		::hg::discard = numbers[end]->onInputChange(
			[weak, end](ref<const InputChangeEvent> event_) {
				if (const auto field = weak.lock(); field != nullptr) {
					field->onNumberInput(end, event_.phase);
				}
				return EventResponse::eConsumed;
			}
		);
	}

	return result;
}

/**/

namespace {
	// NaN compares unequal to itself and would count as a change on every tick
	bool same(const f64 left_, const f64 right_) noexcept {
		return left_ == right_ || (std::isnan(left_) && std::isnan(right_));
	}

	// The value and what a number reads back from its texts, which may lie a hair past it: the shown one and, for
	// a float, the shortest one a user may type
	std::pair<f64, f64> textSpan(const f64 value_, const InputFloatPrecision precision_) {

		auto shown = value_;
		const auto text = numberText(value_, precision_);
		std::from_chars(text.data(), std::to_address(text.cend()), shown);

		auto shortest = value_;
		if (precision_ == InputFloatPrecision::eF32) {
			char digits[32u] {};
			const auto written = std::to_chars(digits, std::end(digits), static_cast<f32>(value_));
			std::from_chars(digits, written.ptr, shortest);
		}

		return std::minmax({ value_, shown, shortest });
	}
}
