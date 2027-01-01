#include "InputVec.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "InputFloatInternal.hpp"
#include "TextEditInternal.hpp"
#include "TextEditSteps.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Image.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/UniformGridLayout.hpp"
#include "../../Desc/Surface.hpp"
#include "../Layout/Stack.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// The tinted letter at the left edge of a field
	[[nodiscard]] SharedPtr<uikit::Stack> makeTab(const u32 idx_, const StringView letter_);

	[[nodiscard]] SharedPtr<uikit::ActionButton> makeLink(mref<SharedPtr<Widget>> icon_);
}

math::dvec2 uikit::linkedLimits(
	ref<const math::dvec3> before_,
	const u32 idx_,
	const u32 axes_,
	const math::dvec2 limits_
) noexcept {

	const auto a = before_[idx_];
	if (a == 0.) {
		return limits_;
	}

	const auto inside = [&limits_](const f64 value_) {
		return value_ >= limits_.x && value_ <= limits_.y;
	};

	auto result = limits_;
	for (u32 j = 0u; j < axes_; ++j) {

		const auto b = before_[j];
		if (j == idx_ || b == 0. || not inside(b)) {
			continue;
		}

		auto lo = limits_.x * (a / b);
		auto hi = limits_.y * (a / b);
		if (a / b < 0.) {
			std::swap(lo, hi);
		}

		// The argument order drops a NaN of an infinite limit
		lo = std::max(result.x, lo);
		hi = std::min(result.y, hi);
		if (inside(a)) {
			// Rounding must not push the current value outside
			lo = std::min(lo, a);
			hi = std::max(hi, a);
		}

		if (lo <= hi) {
			result = { lo, hi };
		}
	}

	return result;
}

InputVec::InputVec(
	mref<SharedPtr<Widget>> content_,
	Vector<SharedPtr<uikit::InputFloat>> inputs_,
	mref<SharedPtr<uikit::ActionButton>> link_,
	const StringView letters_
) :
	InheritMeta(hg::move(content_), ReflowClassList {}, nullptr),
	Atom({ InputVecDataAttributes { math::dvec3 {} } }, {}, {}),
	_inputs(hg::move(inputs_)),
	_link(hg::move(link_)),
	_letters(letters_),
	_limits(-std::numeric_limits<f64>::infinity(), std::numeric_limits<f64>::infinity()) {
	bindAttributeOwner(this);
}

InputVec::~InputVec() = default;

string InputVec::getTag() const noexcept { return "InputVec"; }

bool InputVec::isFocusable() const noexcept { return false; }

bool InputVec::shouldTick() const noexcept {
	if (state().isLayoutOrRenderPending()) {
		return true;
	}

	for (u32 i = 0u; i < _inputs.size(); ++i) {
		if (_axisMessages[i] != _inputs[i]->message()) {
			return true;
		}
	}

	return false;
}

void InputVec::tick() {

	// A bound value arrives in the slot, past setValue; an axis with open text takes it when its edit ends
	const auto now = value();
	for (u32 i = 0u; i < _inputs.size(); ++i) {
		// NaN compares unequal to itself and would count as a change on every tick
		const auto sameNaN = std::isnan(now[i]) && std::isnan(_inputs[i]->value());
		if (not _inputs[i]->isEditing() && not sameNaN) {
			_inputs[i]->setValue(now[i]);
		}
	}
	updateLink();

	bool changed = false;
	for (u32 i = 0u; i < _inputs.size(); ++i) {
		if (_axisMessages[i] != _inputs[i]->message()) {
			_axisMessages[i] = String { _inputs[i]->message() };
			changed = true;
		}
	}

	if (not changed) {
		return;
	}

	for (u32 i = 0u; i < _inputs.size(); ++i) {
		if (not _axisMessages[i].empty()) {
			settleMessage(std::format("{}: {}", letter(i), _axisMessages[i]));
			return;
		}
	}
	settleMessage({});
}

SharedPtr<InputFloat> InputVec::axis(const u32 idx_) const noexcept { return _inputs[idx_]; }

u32 InputVec::axisCount() const noexcept { return static_cast<u32>(_inputs.size()); }

StringView InputVec::letter(const u32 axis_) const { return StringView { _letters }.substr(axis_, 1uz); }

SharedPtr<ActionButton> InputVec::linkButton() const noexcept { return _link; }

InputVec::value_type InputVec::value() const noexcept {
	auto result = getDataAttributes().valueOf<attr::InputData::value>();
	if (_inputs.size() < 3u) {
		result.z = 0.;
	}

	return result;
}

void InputVec::setValue(ref<const value_type> next_) {
	writeSlot(next_);

	const auto now = value();
	for (u32 i = 0u; i < _inputs.size(); ++i) {
		_inputs[i]->setValue(now[i]);
	}
	updateLink();
}

void InputVec::setDefaultValue(Opt<value_type> default_) {
	for (u32 i = 0u; i < _inputs.size(); ++i) {
		_inputs[i]->setDefaultValue(default_ != None ? SomeVal<f64>((*default_)[i]) : None);
	}
	Input::setDefaultValue(hg::move(default_));
}

void InputVec::setMixed(const u32 idx_, const bool mixed_) {
	_inputs[idx_]->setMixed(mixed_);
	updateLink();
}

void InputVec::resetAxis(const u32 idx_) {

	if (_default == None || _missing) {
		return;
	}

	// A reset ignores the link, and so its narrowed limits
	_inputs[idx_]->getDataAttributes().update<attr::InputData::limits>(_limits);

	// At its default there is nothing to commit, an open edit still has to end
	if (not _inputs[idx_]->isChanged() && not _inputs[idx_]->isEditing()) {
		updateLink();
		return;
	}

	// A listener may drop the vector
	const auto self = shared_from_this();
	// The reset ends the scrub of its axis, and with it the linked edit
	if (_inputs[idx_]->isScrubbing()) {
		_before = None;
	}
	_isolated = true;
	_inputs[idx_]->reset();
	_isolated = false;
	updateLink();
}

void InputVec::setLinked(const bool linked_) {
	_linked = linked_;
	updateLink();
}

bool InputVec::isLinked() const noexcept { return _linked; }

void InputVec::setLimits(const f64 min_, const f64 max_) {
	_limits = { min_, max_ };
	updateLink();
}

void InputVec::setStep(const f64 step_) {
	for (const auto& input : _inputs) {
		input->getDataAttributes().update<attr::InputData::step>(step_);
	}
}

bool InputVec::isMixed() const noexcept {
	return std::ranges::any_of(_inputs, [](const auto& input_) { return input_->isMixed(); });
}

bool InputVec::isChanged() const noexcept {
	return std::ranges::any_of(_inputs, [](const auto& input_) { return input_->isChanged(); });
}

bool InputVec::isEditing() const noexcept {
	return std::ranges::any_of(_inputs, [](const auto& input_) { return input_->isEditing(); });
}

bool InputVec::highlightValue(const StringView part_) {
	auto found = false;
	// Every axis, else later ones keep old marks
	for (const auto& input : _inputs) {
		found = input->highlightValue(part_) || found;
	}
	return found;
}

bool InputVec::defersBinding(const StringView slot_) const noexcept {
	// A listener writes the live values of a scrub, a bound value could flip the other axes mid gesture
	return slot_ == attr::InputData::value && isScrubbing();
}

void InputVec::onBindingMissing(const StringView slot_, const bool missing_) {
	InputBase::onBindingMissing(slot_, missing_);
	// Also to an axis with open text, which is dropped: nothing commits while the value is missing
	for (const auto& input : _inputs) {
		input->onBindingMissing(slot_, missing_);
	}
	updateLink();
}

void InputVec::enable() {
	for (const auto& input : _inputs) {
		input->enable();
	}
	InputBase::enable();
	updateLink();
}

void InputVec::disable() {
	// A listener of a cancelled scrub may drop the vector
	const auto self = shared_from_this();
	for (const auto& input : _inputs) {
		input->disable();
	}
	InputBase::disable();
	updateLink();
}

void InputVec::setReadOnly(const bool readOnly_) {
	const auto self = shared_from_this();
	for (const auto& input : _inputs) {
		input->setReadOnly(readOnly_);
	}
	InputBase::setReadOnly(readOnly_);
	updateLink();
}

void InputVec::reset() {
	if (_default == None || _missing) {
		return;
	}

	for (const auto& input : _inputs) {
		input->getDataAttributes().update<attr::InputData::limits>(_limits);
	}

	_silent = true;
	for (const auto& input : _inputs) {
		input->reset();
	}
	_silent = false;

	value_type next {};
	for (u32 i = 0u; i < _inputs.size(); ++i) {
		next[i] = _inputs[i]->value();
	}
	writeSlot(next);
	_before = None;
	updateLink();

	::hg::discard = _emitter.emit(
		ReflowEventNames::InputChangeEvent,
		InputChangeEvent { shared_from_this(), InputChangePhase::eCommit }
	);
}

InputVec::listen_handle_type InputVec::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

void InputVec::onAxisInput(const u32 idx_, const InputChangePhase phase_) {
	if (_silent) {
		return;
	}

	const auto link = _linkActs && not _isolated && not isMixed();
	if (link && _before == None) {
		// The slot still holds the vector from before the edit
		_before = value();
	}

	auto next = value();
	next[idx_] = _inputs[idx_]->value();

	if (_before != None && not _isolated) {
		const auto before = *_before;
		if (phase_ == InputChangePhase::eCancel) {
			for (u32 j = 0u; j < _inputs.size(); ++j) {
				if (j != idx_) {
					_inputs[j]->setValue(before[j]);
					next[j] = before[j];
				}
			}

		} else if (link) {
			scaleOthers(idx_, before, next);
		}
	}

	writeSlot(next);
	if (phase_ != InputChangePhase::eLive && not _isolated) {
		_before = None;
	}
	updateLink();

	// Last, a listener may change or drop the vector
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this(), phase_ });
}

void InputVec::scaleOthers(const u32 idx_, ref<const value_type> before_, ref<value_type> next_) {

	const auto axes = static_cast<u32>(_inputs.size());
	const auto a = before_[idx_];
	const auto x = next_[idx_];

	bool uniform = true;
	for (u32 k = 0u; k < axes; ++k) {
		uniform = uniform && before_[k] == a;
	}

	for (u32 j = 0u; j < axes; ++j) {
		if (j == idx_) {
			continue;
		}

		auto value = x;
		if (a != 0.) {
			value = before_[j] * (x / a);

			// Only to absorb rounding, the limits of the edited axis keep the others inside
			for (const auto limit : { _limits.x, _limits.y }) {
				const auto wasInside = before_[j] >= _limits.x && before_[j] <= _limits.y;
				const auto beyond = limit == _limits.x ? value < limit : value > limit;
				if (wasInside && beyond && std::abs(value - limit) <= 1e-6 * std::max(1., std::abs(limit))) {
					value = limit;
				}
			}

		} else if (not uniform) {
			continue;
		}

		if (not std::isfinite(value)) {
			continue;
		}

		// A rejected or typed text gives way to the scaled value
		TextEditSteps::dropEdit(*_inputs[j]);
		_inputs[j]->setValue(value);
		next_[j] = value;
	}
}

void InputVec::writeSlot(ref<const value_type> next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(next_);
}

void InputVec::updateLink() {

	const auto now = value();
	const auto mixed = isMixed();
	// Decided before an edit, which ends the mixed state before it reports its value
	if (not isScrubbing()) {
		_linkActs = _linked && not mixed;
	}

	// The limits of a running edit come from the vector before it
	if (not _linkActs || _before == None) {
		for (u32 i = 0u; i < _inputs.size(); ++i) {
			const auto axes = static_cast<u32>(_inputs.size());
			const auto limits = _linkActs ? linkedLimits(now, i, axes, _limits) : _limits;
			_inputs[i]->getDataAttributes().update<attr::InputData::limits>(limits);
		}
	}

	if (_link != nullptr) {
		_link->setEnabled(not mixed && isEditable());
		_link->setStyleState(InteractiveStateFlagBits::eSelected, _linked);
	}
}

bool InputVec::isScrubbing() const noexcept {
	return std::ranges::any_of(_inputs, [](const auto& input_) { return input_->isScrubbing(); });
}

SharedPtr<InputVec> uikit::makeInputVec(
	const u32 axes_,
	const StringView unit_,
	SharedPtr<Widget> link_,
	const StringView letters_
) {

	assertd(axes_ == 2u || axes_ == 3u);
	assertd(letters_.size() >= axes_);

	auto grid = make_sptr<uikit::UniformGridLayout>();
	grid->set<attr::BoxLayout::widthGrow>(1.F);
	grid->set<attr::BoxLayout::padding>(Padding { 0.F });
	// Each field keeps its ring space, which already parts the wells.
	grid->set<attr::FlexLayout::colGap>(0.F);
	const auto share = ReflowUnit { ReflowUnitType::eRelative, 1.F / static_cast<f32>(axes_) };
	grid->set<attr::GridCell::cellMinWidth>(share);
	grid->set<attr::GridCell::cellMaxWidth>(share);

	Vector<SharedPtr<uikit::InputFloat>> inputs {};
	for (u32 i = 0u; i < axes_; ++i) {
		auto input = makeAxisField(unit_, makeTab(i, letters_.substr(i, 1uz)));

		grid->addChild(input);
		input->setParent(grid);
		inputs.push_back(hg::move(input));
	}

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(grid);
	grid->setParent(row);

	auto link = SharedPtr<uikit::ActionButton> {};
	if (link_ != nullptr) {
		link = makeLink(hg::move(link_));
		row->addChild(link);
		link->setParent(row);
	}

	auto result = make_sptr<InputVec>(clone(row), inputs, clone(link), letters_.substr(0uz, axes_));
	row->setParent(result);

	const auto weak = wptr<InputVec> { result };
	for (u32 i = 0u; i < axes_; ++i) {
		::hg::discard = inputs[i]->onInputChange(
			[weak, i](ref<const InputChangeEvent> event_) {
				// Held until the end, a listener may drop the vector
				if (const auto vec = weak.lock(); vec != nullptr) {
					vec->onAxisInput(i, event_.phase);
				}
				return EventResponse::eConsumed;
			}
		);
	}

	if (link != nullptr) {
		link->onClick = [weak] {
			if (const auto vec = weak.lock(); vec != nullptr) {
				vec->setLinked(not vec->isLinked());
			}
		};
	}

	result->updateLink();
	return result;
}

/**/

namespace {
	SharedPtr<uikit::Stack> makeTab(const u32 idx_, const StringView letter_) {
		constexpr Array<StringView, 3> tints {
			UikitComponentNames::vectorTabX,
			UikitComponentNames::vectorTabY,
			UikitComponentNames::vectorTabZ
		};

		auto tab = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::vectorTab });

		auto tint = makeStateSurface(tints[idx_]);
		tab->addChild(tint);
		tint->setParent(tab);

		auto letter = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::vectorTabText }, nullptr);
		letter->setText(String { letter_ });
		tab->addChild(letter);
		letter->setParent(tab);

		return tab;
	}

	SharedPtr<uikit::ActionButton> makeLink(mref<SharedPtr<Widget>> icon_) {
		auto button = make_sptr<uikit::ActionButton>();
		button->set<attr::BoxLayout::widthShrink>(0.F);
		button->set<attr::BoxLayout::heightShrink>(0.F);

		auto surface = makeStateSurface(UikitComponentNames::vectorLink);
		button->addChild(surface);
		surface->setParent(button);

		icon_->getStaticClassList().add(UikitComponentNames::vectorLinkIcon);
		if (const auto image = Cast<uikit::Image>(icon_)) {
			image->stateHost = button;
		}
		button->addChild(icon_);
		icon_->setParent(button);

		return button;
	}
}
