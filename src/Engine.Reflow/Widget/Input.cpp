#include "Input.hpp"

#include <Engine.Reflow.Attributes/Data/Base/InputDataAttributes.hpp>

using namespace hg::engine::reflow;
using namespace hg;

bool InputBase::isEnabled() const noexcept {
	return _status != InputControlStatus::eDisabled && not _missing;
}

bool InputBase::isReadOnly() const noexcept {
	return _readOnly;
}

bool InputBase::isEditable() const noexcept {
	return isEnabled() && not _readOnly;
}

bool InputBase::isPristine() const noexcept {
	return not _dirty;
}

bool InputBase::isDirty() const noexcept {
	return _dirty;
}

StringView InputBase::message() const noexcept {
	return _message;
}

bool InputBase::isTouched() const noexcept {
	return _touched;
}

bool InputBase::isChanged() const noexcept {
	return false;
}

bool InputBase::isEditing() const noexcept {
	return isDirty();
}

bool InputBase::highlightValue(const StringView) {
	return false;
}

bool InputBase::isInUse() const noexcept {
	return isEditing();
}

bool InputBase::defersBinding(const StringView slot_) const noexcept {
	return slot_ == attr::InputData::value && isEditing();
}

void InputBase::onBindingMissing(const StringView slot_, const bool missing_) {
	if (slot_ == attr::InputData::value) {
		_missing = missing_;
		setStyleState(InteractiveStateFlagBits::eDisable, not isEditable());
	}
}

void InputBase::setStateFollower(const nmpt<Widget> follower_) noexcept {
	_stateFollower = follower_;
}

void InputBase::onStyleStatesChanged() {
	CompoundWidget::onStyleStatesChanged();

	if (_stateFollower) {
		_stateFollower->onStyleStatesChanged();
	}
}

void InputBase::enable() {
	setStyleState(InteractiveStateFlagBits::eDisable, _missing || _readOnly);

	if (_status != InputControlStatus::eDisabled) {
		return;
	}

	// TODO: We need to dispatch the validation to get the actual status
	_status = InputControlStatus::ePending;
	// Parsing an unedited text would replace the value with its rounded display
	if (isDirty()) {
		updateValueAndValidity(false, false);

	} else {
		settleStatus(InputControlStatus::eValid);
	}
}

void InputBase::disable() {
	setStyleState(InteractiveStateFlagBits::eDisable, true);
	_status = InputControlStatus::eDisabled;
}

void InputBase::setReadOnly(const bool readOnly_) {
	_readOnly = readOnly_;
	setStyleState(InteractiveStateFlagBits::eDisable, not isEditable());
}

void InputBase::markAsDirty() {
	_dirty = true;
}

void InputBase::markAsPristine() {
	_dirty = false;
	_message.clear();
}

void InputBase::markAsTouched() {
	_touched = true;
}

void InputBase::markAsUntouched() {
	_touched = false;
}

void InputBase::reset() {
	//__nop();
}

void InputBase::onLabelClick() {}

void InputBase::updateValueAndValidity(const bool propagate_, const bool emit_) {
	settleStatus(InputControlStatus::eValid);

	// TODO: Propagation and Emitting
}

EventReply InputBase::invokeOnBlur(cref<FocusEvent> event_) {
	markAsTouched();

	return Widget::invokeOnBlur(event_);
}

void InputBase::settleStatus(const InputControlStatus next_) noexcept {
	setStyleState(InteractiveStateFlagBits::eInvalid, next_ == InputControlStatus::eInvalid);

	// A disabled input stays disabled until enable() lifts it.
	if (_status != InputControlStatus::eDisabled) {
		_status = next_;
	}
}

void InputBase::settleMessage(mref<String> message_) noexcept {
	_message = ::hg::move(message_);
}
