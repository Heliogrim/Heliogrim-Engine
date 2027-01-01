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
	InheritMeta(hg::move(content_), ReflowClassList {}, nullptr),
	Atom({ SliderFieldDataAttributes { f64 {} } }, {}, {}),
	_slider(hg::move(slider_)),
	_number(hg::move(number_)) {
	bindAttributeOwner(this);
}

SliderField::~SliderField() = default;

string SliderField::getTag() const noexcept { return "SliderField"; }

bool SliderField::isFocusable() const noexcept { return false; }

bool SliderField::shouldTick() const noexcept {
	return state().isLayoutOrRenderPending() || message() != _number->message();
}

void SliderField::tick() {

	// A bound value arrives in the slot, past setValue; a part in use takes it when its gesture or edit ends
	const auto now = value();
	// NaN compares unequal to itself and would count as a change on every tick
	if (not _slider->isEditing() && not (std::isnan(now) && std::isnan(_slider->value()))) {
		// Past setValue(), which cancels a press on the handle: the drag starts at the new value
		::hg::discard = _slider->getDataAttributes().update<attr::InputData::value>(now);
		_slider->tick();
	}

	if (not _number->isEditing() && not (std::isnan(now) && std::isnan(_number->value()))) {
		_number->setValue(now);
	}

	if (message() != _number->message()) {
		settleMessage(String { _number->message() });
	}
}

SharedPtr<uikit::Slider> SliderField::slider() const noexcept { return _slider; }

SharedPtr<InputFloat> SliderField::number() const noexcept { return _number; }

SliderField::value_type SliderField::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void SliderField::setValue(const value_type next_) {
	// The handler of the eCancel of a running drag may drop the field
	const auto self = shared_from_this();
	// First, that eCancel writes the start into the number and the slot
	_slider->setValue(next_);
	_number->setValue(next_);
	writeSlot(next_);
}

void SliderField::setDefaultValue(Opt<value_type> default_) {
	_slider->setDefaultValue(default_);
	_number->setDefaultValue(default_);
	Input::setDefaultValue(hg::move(default_));
}

void SliderField::setMixed(const bool mixed_) {
	_slider->setMixed(mixed_);
	_number->setMixed(mixed_);
}

void SliderField::setLimits(const f64 low_, const f64 high_) {
	const auto limits = math::dvec2 { low_, high_ };
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::limits>(limits);
	::hg::discard = _number->getDataAttributes().update<attr::InputData::limits>(limits);
}

void SliderField::setPrecision(const InputFloatPrecision precision_) {
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::precision>(precision_);
	::hg::discard = _number->getDataAttributes().update<attr::InputData::precision>(precision_);
}

void SliderField::setStep(const f64 step_) {
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::step>(step_);
	if (step_ > 0.) {
		::hg::discard = _number->getDataAttributes().update<attr::InputData::step>(step_);
	}
}

void SliderField::setSpan(ref<const math::dvec2> span_) { _slider->setSpan(span_); }

SliderField::value_type SliderField::gestureDelta() const noexcept {
	// Only one part runs a gesture at a time, the other one says 0
	return _slider->gestureDelta() + _number->gestureDelta();
}

bool SliderField::isMixed() const noexcept { return _number->isMixed(); }

bool SliderField::isChanged() const noexcept { return _number->isChanged(); }

bool SliderField::isEditing() const noexcept { return _slider->isEditing() || _number->isEditing(); }

bool SliderField::highlightValue(const StringView part_) { return _number->highlightValue(part_); }

void SliderField::onBindingMissing(const StringView slot_, const bool missing_) {
	// A listener of a cancelled gesture may drop the field
	const auto self = shared_from_this();
	InputBase::onBindingMissing(slot_, missing_);
	_slider->onBindingMissing(slot_, missing_);
	_number->onBindingMissing(slot_, missing_);
}

void SliderField::enable() {
	_slider->enable();
	_number->enable();
	InputBase::enable();
}

void SliderField::disable() {
	// A listener of a cancelled gesture may drop the field
	const auto self = shared_from_this();
	_slider->disable();
	_number->disable();
	InputBase::disable();
}

void SliderField::setReadOnly(const bool readOnly_) {
	const auto self = shared_from_this();
	_slider->setReadOnly(readOnly_);
	_number->setReadOnly(readOnly_);
	InputBase::setReadOnly(readOnly_);
}

void SliderField::settleEdit() {
	const auto self = shared_from_this();
	_slider->settleEdit();
	_number->settleEdit();
}

void SliderField::onLabelClick() {
	// As Tab: a read-only number takes the focus, a disabled or missing one does not
	if (_number->isFocusable()) {
		_number->focus();
	}
}

void SliderField::reset() {
	if (_default == None || _missing) {
		return;
	}

	const auto self = shared_from_this();
	_silent = true;
	_slider->reset();
	_number->reset();
	_silent = false;

	writeSlot(_number->value());
	emit(InputChangePhase::eCommit);
}

SliderField::listen_handle_type SliderField::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

void SliderField::onSliderInput(const InputChangePhase phase_) {
	if (_silent) {
		return;
	}

	// The slider goes past open text, which would else commit on the blur that follows a press on the track
	if (_number->isEditing()) {
		TextEditSteps::dropEdit(*_number);
	}

	const auto next = _slider->value();
	_number->setMixed(_slider->isMixed());
	_number->setValue(next);
	writeSlot(next);

	// Last, a listener may change or drop the field
	emit(phase_);
}

void SliderField::onNumberInput(const InputChangePhase phase_) {
	if (_silent) {
		return;
	}

	const auto next = _number->value();
	writeSlot(next);
	_slider->setMixed(_number->isMixed());
	// Past setValue(), which cancels a press on the handle: the blur of that very press commits the text
	::hg::discard = _slider->getDataAttributes().update<attr::InputData::value>(next);
	_slider->tick();

	emit(phase_);
}

void SliderField::writeSlot(const value_type next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(next_);
}

void SliderField::emit(const InputChangePhase phase_) {
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this(), phase_ });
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
