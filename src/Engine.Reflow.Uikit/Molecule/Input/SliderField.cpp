#include "SliderField.hpp"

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

SliderField::SliderField(
	mref<SharedPtr<Widget>> content_,
	mref<SharedPtr<uikit::Slider>> slider_,
	mref<SharedPtr<uikit::InputFloat>> number_
) :
	InheritMeta(
		hg::move(content_),
		hg::move(slider_),
		numbers_type { hg::move(number_) },
		SliderFieldDataAttributes { f64 {} }
	) {}

SliderField::~SliderField() = default;

string SliderField::getTag() const noexcept { return "SliderField"; }

void SliderField::tick() {

	// A bound value arrives in the slot, past setValue; a part in use takes it when its gesture or edit ends
	const auto now = value();
	// NaN compares unequal to itself and would count as a change on every tick
	if (not _slider->isEditing() && not (std::isnan(now) && std::isnan(_slider->value()))) {
		// Past setValue(), which cancels a press on the handle: the drag starts at the new value
		::hg::discard = _slider->getDataAttributes().update<attr::InputData::value>(now);
		_slider->tick();
	}

	if (not _numbers[0u]->isEditing() && not (std::isnan(now) && std::isnan(_numbers[0u]->value()))) {
		_numbers[0u]->setValue(now);
	}

	showMessage();
}

SharedPtr<InputFloat> SliderField::number() const noexcept { return _numbers[0u]; }

void SliderField::setValue(const value_type next_) {
	// The handler of the eCancel of a running drag may drop the field
	const auto self = shared_from_this();
	// First, that eCancel writes the start into the number and the slot
	_slider->setValue(next_);
	_numbers[0u]->setValue(next_);
	writeSlot(next_);
}

void SliderField::setDefaultValue(Opt<value_type> default_) {
	_slider->setDefaultValue(default_);
	_numbers[0u]->setDefaultValue(default_);
	Input::setDefaultValue(hg::move(default_));
}

void SliderField::setMixed(const bool mixed_) {
	_slider->setMixed(mixed_);
	_numbers[0u]->setMixed(mixed_);
}

void SliderField::setLimits(const f64 low_, const f64 high_) {
	const auto limits = math::dvec2 { low_, high_ };
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::limits>(limits);
	::hg::discard = _numbers[0u]->getDataAttributes().update<attr::InputData::limits>(limits);
}

SliderField::value_type SliderField::gestureDelta() const noexcept {
	// Only one part runs a gesture at a time, the other one says 0
	return _slider->gestureDelta() + _numbers[0u]->gestureDelta();
}

bool SliderField::isChanged() const noexcept { return _numbers[0u]->isChanged(); }

void SliderField::reset() {
	if (_default == None || _missing) {
		return;
	}

	const auto self = shared_from_this();
	_silent = true;
	_slider->reset();
	_numbers[0u]->reset();
	_silent = false;

	writeSlot(_numbers[0u]->value());
	emit(InputChangePhase::eCommit);
}

void SliderField::onSliderInput(const InputChangePhase phase_) {
	if (_silent) {
		return;
	}

	// The slider goes past open text, which would else commit on the blur that follows a press on the track
	if (_numbers[0u]->isEditing()) {
		TextEditSteps::dropEdit(*_numbers[0u]);
	}

	const auto next = _slider->value();
	_numbers[0u]->setMixed(_slider->isMixed());
	_numbers[0u]->setValue(next);
	writeSlot(next);

	// Last, a listener may change or drop the field
	emit(phase_);
}

void SliderField::onNumberInput(const InputChangePhase phase_) {
	if (_silent) {
		return;
	}

	const auto next = _numbers[0u]->value();
	writeSlot(next);
	_slider->setMixed(_numbers[0u]->isMixed());
	// Past setValue(), which cancels a press on the handle: the blur of that very press commits the text
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::value>(next);
	_slider->tick();

	emit(phase_);
}

SharedPtr<SliderField> uikit::makeSliderField(const StringView unit_, const SliderScale scale_) {

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	// The order is the one of Tab: the handle, then the number
	auto slider = makeSlider(scale_);
	row->addChild(slider);
	slider->setParent(row);

	auto gap = makeSpacer(UikitComponentNames::sliderGap);
	row->addChild(gap);
	gap->setParent(row);

	auto slot = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::sliderNumber });
	row->addChild(slot);
	slot->setParent(row);

	auto number = makeInputFloat(unit_);
	slot->addChild(number);
	number->setParent(slot);

	auto result = make_sptr<SliderField>(clone(row), clone(slider), clone(number));
	row->setParent(result);

	// The parts come with different limits and precisions
	result->setLimits(0., 1.);
	result->setPrecision(InputFloatPrecision::eF32);

	const auto weak = wptr<SliderField> { result };
	::hg::discard = slider->onInputChange(
		[weak](ref<const InputChangeEvent> event_) {
			// Held until the end, a listener may drop the field
			if (const auto field = weak.lock(); field != nullptr) {
				field->onSliderInput(event_.phase);
			}
			return EventResponse::eConsumed;
		}
	);
	::hg::discard = number->onInputChange(
		[weak](ref<const InputChangeEvent> event_) {
			if (const auto field = weak.lock(); field != nullptr) {
				field->onNumberInput(event_.phase);
			}
			return EventResponse::eConsumed;
		}
	);

	return result;
}
