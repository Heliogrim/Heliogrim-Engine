#include "DirectionField.hpp"

#include "DirectionMapping.hpp"
#include "TextEditSteps.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace {
	// NaN equals NaN, else it is set on each tick
	[[nodiscard]] bool same(const f64 left_, const f64 right_) noexcept;

	[[nodiscard]] sptr<InputFloat> makeAngleNumber(const StringView label_, const math::dvec2 limits_);
}

/**/

uikit::DirectionField::DirectionField(
	mref<SharedPtr<Widget>> content_,
	mref<SharedPtr<DirectionGlobe>> globe_,
	mref<numbers_type> numbers_
) :
	InheritMeta(
		hg::move(content_),
		hg::move(globe_),
		hg::move(numbers_),
		DirectionFieldDataAttributes { math::dvec2 {} }
	) {}

uikit::DirectionField::~DirectionField() = default;

string uikit::DirectionField::getTag() const noexcept {
	return std::format(R"(DirectionField <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::DirectionField::tick() {

	const auto now = value();
	_slider->follow(now);

	for (u32 axis = 0u; axis < 2u; ++axis) {
		if (not _numbers[axis]->isEditing() && not same(now[axis], _numbers[axis]->value())) {
			_numbers[axis]->setValue(now[axis]);
		}
	}

	showMessage();
}

void uikit::DirectionField::setValue(const math::dvec2 next_) {

	// The handler of a cancelled drag may drop the widget
	const auto self = shared_from_this();
	_slider->setValue(next_);
	_numbers[0u]->setValue(next_.x);
	_numbers[1u]->setValue(next_.y);
	writeSlot(next_);
}

void uikit::DirectionField::setDefaultValue(Opt<math::dvec2> default_) {

	for (u32 axis = 0u; axis < 2u; ++axis) {
		_numbers[axis]->setDefaultValue(
			default_ != None ? Opt<f64> { SomeVal<f64>((*default_)[axis]) } : Opt<f64> {}
		);
	}
	Input::setDefaultValue(hg::move(default_));
}

void uikit::DirectionField::setMixed(const u32 axis_, const bool mixed_) {
	_numbers[axis_]->setMixed(mixed_);
	_slider->setMixed(isMixed());
}

void uikit::DirectionField::reset() {

	if (_default == None || _missing) {
		return;
	}

	const auto self = shared_from_this();
	const auto next = _default.value();

	_silent = true;
	_slider->cancelDrag();
	_slider->setMixed(false);
	_slider->setValue(next);
	for (u32 axis = 0u; axis < 2u; ++axis) {
		// reset() drops the text and the marks
		_numbers[axis]->reset();
		_numbers[axis]->setValue(next[axis]);
	}
	_silent = false;
	_gestureMixed = None;

	writeSlot(next);
	emit(InputChangePhase::eCommit);
}

sptr<uikit::DirectionGlobe> uikit::DirectionField::globe() const noexcept {
	return _slider;
}

sptr<uikit::InputFloat> uikit::DirectionField::number(const u32 axis_) const noexcept {
	return _numbers[axis_];
}

math::dvec2 uikit::DirectionField::gestureDelta() const noexcept {
	// Only one part runs a gesture at a time, the others say 0
	return _slider->gestureDelta() + math::dvec2 { _numbers[0u]->gestureDelta(), _numbers[1u]->gestureDelta() };
}

bool uikit::DirectionField::isChanged() const noexcept {
	return not _missing && _default != None && (isMixed() || not sameDirection(value(), _default.value()));
}

void uikit::DirectionField::onGlobeInput(const InputChangePhase phase_) {

	if (_silent) {
		return;
	}

	if (phase_ == InputChangePhase::eLive && _gestureMixed == None) {
		_gestureMixed = SomeVal<std::array<bool, 2u>>({ _numbers[0u]->isMixed(), _numbers[1u]->isMixed() });
	}

	const auto next = _slider->value();
	const auto restore = phase_ == InputChangePhase::eCancel && _gestureMixed != None;
	for (u32 axis = 0u; axis < 2u; ++axis) {
		if (_numbers[axis]->isEditing()) {
			TextEditSteps::dropEdit(*_numbers[axis]);
		}
		_numbers[axis]->setMixed(restore && (*_gestureMixed)[axis]);
		_numbers[axis]->setValue(next[axis]);
	}

	if (phase_ != InputChangePhase::eLive) {
		_gestureMixed = None;
	}

	writeSlot(next);
	emit(phase_);
}

void uikit::DirectionField::onNumberInput(const u32 axis_, const InputChangePhase phase_) {

	if (_silent) {
		return;
	}

	auto next = value();
	next[axis_] = _numbers[axis_]->value();
	// One typed number repairs a direction which holds NaN
	if (not std::isfinite(next[1u - axis_])) {
		next[1u - axis_] = 0.;
	}

	// follow(), a press on the globe commits an open text and must not lose its drag
	_slider->setMixed(isMixed());
	_slider->follow(next);
	writeSlot(next);
	emit(phase_);
}

sptr<uikit::DirectionField> uikit::makeDirectionField() {

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	auto column = make_sptr<uikit::VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->set<attr::FlexLayout::rowGap>(0.F);

	auto globe = makeDirectionGlobe();
	auto gap = makeSpacer(UikitComponentNames::directionGap);
	const auto numbers = DirectionField::numbers_type {
		makeAngleNumber("Azimuth", math::dvec2 { 0., 360. }),
		makeAngleNumber("Elevation", math::dvec2 { -90., 90. })
	};

	for (const auto& number : numbers) {
		column->addChild(number);
		number->setParent(column);
	}
	for (const auto& child : std::array<sptr<Widget>, 3u> { globe, gap, column }) {
		row->addChild(child);
		child->setParent(row);
	}

	auto result = make_sptr<DirectionField>(clone(row), clone(globe), DirectionField::numbers_type { numbers });
	row->setParent(result);

	const auto weak = wptr<DirectionField> { result };
	::hg::discard = globe->onInputChange(
		[weak](ref<const InputChangeEvent> event_) {
			if (const auto field = weak.lock(); field != nullptr) {
				field->onGlobeInput(event_.phase);
			}
			return EventResponse::eConsumed;
		}
	);
	for (u32 axis = 0u; axis < 2u; ++axis) {
		::hg::discard = numbers[axis]->onInputChange(
			[weak, axis](ref<const InputChangeEvent> event_) {
				if (const auto field = weak.lock(); field != nullptr) {
					field->onNumberInput(axis, event_.phase);
				}
				return EventResponse::eConsumed;
			}
		);
	}

	return result;
}

/**/

namespace {
	bool same(const f64 left_, const f64 right_) noexcept {
		return left_ == right_ || (std::isnan(left_) && std::isnan(right_));
	}

	sptr<InputFloat> makeAngleNumber(const StringView label_, const math::dvec2 limits_) {

		auto label = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::directionNumberLabel }, nullptr);
		label->setText(String { label_ });
		// The box of the leading part has the height of the well, the text stands in its middle
		label->set<attr::BoxLayout::heightGrow>(1.F);

		auto number = makeInputFloat("°", clone(label));
		// The label dims with its number
		label->stateHost = number;
		auto& attributes = number->getDataAttributes();
		::hg::discard = attributes.update<attr::InputData::limits>(limits_);
		::hg::discard = attributes.update<attr::InputData::step>(1.);
		::hg::discard = attributes.update<attr::InputData::precision>(InputFloatPrecision::eF32);
		return number;
	}
}
