#include "InputIntegral.hpp"

#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

InputIntegral::InputIntegral(mref<SharedPtr<uikit::Stack>> content_, mref<SharedPtr<uikit::Text>> text_) :
	Input(hg::move(content_), ReflowClassList {}, nullptr),
	Atom(
		{
			InputIntegralDataAttributes {
				math::vec2_t<s64> { std::numeric_limits<s64>::min(), std::numeric_limits<s64>::max() },
				InputIntegralPrecision::eS64,
				0.,
				0.
			}
		},
		{},
		{}
	),
	_text(hg::move(text_)),
	_stringified() {
	bindAttributeOwner(this);
}

InputIntegral::~InputIntegral() = default;

string InputIntegral::getTag() const noexcept {
	return std::format(R"(InputIntegral <{:#x}>)", reinterpret_cast<u64>(this));
}

bool InputIntegral::isFocusable() const noexcept {
	return isEnabled();
}

bool InputIntegral::shouldTick() const noexcept {
	return not state().isFocus() && isPristine() && state().isLayoutOrRenderPending();
}

void InputIntegral::tick() {

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	const auto& dataValue = getDataAttributes().valueOf<attr::InputData::value>();
	_stringified = std::format(R"({})", static_cast<s64>(dataValue));

	_text->setText(_stringified);
}

SharedPtr<uikit::Stack> InputIntegral::getContent() const noexcept {
	return std::static_pointer_cast<uikit::Stack>(_children.getChild());
}

InputIntegral::input_type InputIntegral::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputIntegral::setValue(value_type next_) {
	if (getDataAttributes().update<attr::InputData::value>(next_)) {
		markAsPending(true, true);
	}
}

void InputIntegral::updateValueAndValidity(const bool propagate_, const bool emit_) {

	auto next = s64 { 0LL };
	if (not _stringified.empty()) {
		next = std::stoll(_stringified);
	}

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	if (next < limits.min || limits.max < next) {
		settleStatus(InputControlStatus::eInvalid);
		return;
	}

	switch (getDataAttributes().valueOf<attr::InputData::precision>()) {
		case InputIntegralPrecision::eS8: {
			if (next < std::numeric_limits<s8>::min() || std::numeric_limits<s8>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		case InputIntegralPrecision::eS16: {
			if (next < std::numeric_limits<s16>::min() || std::numeric_limits<s16>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		case InputIntegralPrecision::eS32: {
			if (next < std::numeric_limits<s32>::min() || std::numeric_limits<s32>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		case InputIntegralPrecision::eS64: {
			if (next < std::numeric_limits<s64>::min() || std::numeric_limits<s64>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		case InputIntegralPrecision::eU8: {
			if (next < std::numeric_limits<u8>::min() || std::numeric_limits<u8>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		case InputIntegralPrecision::eU16: {
			if (next < std::numeric_limits<u16>::min() || std::numeric_limits<u16>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		case InputIntegralPrecision::eU32: {
			if (next < std::numeric_limits<u32>::min() || std::numeric_limits<u32>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		case InputIntegralPrecision::eU64: {
			if (next < std::numeric_limits<u64>::min() || std::numeric_limits<u64>::max() < next) {
				settleStatus(InputControlStatus::eInvalid);
				return;
			}

			break;
		}
		default: std::unreachable();
	}

	/**/

	settleStatus(InputControlStatus::eValid);
	setValue(next);
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });

	markAsPristine();
}

Widget::listen_handle_type InputIntegral::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply InputIntegral::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	// Truncated to the low byte on purpose: the printable filters below predate wide key codes.
	const auto key = static_cast<char>(event_._key);

	if (not state().isFocus()) {
		return EventResponse::eUnhandled;
	}

	// F6 belongs to the dock area's panel cycling.
	if (event_._key == input::key::f6) {
		return EventResponse::eUnhandled;
	}

	// Tab belongs to focus navigation.
	if (key == '\t') {
		return EventResponse::eUnhandled;
	}

	/**/

	if (
		not(key >= 0x30 && key <= 0x39) &&
		not(key >= 0x58 && key <= 0x62 && event_._modifier == 4096) &&
		not(key != '-') &&
		not(key == '\b' || key == '\r' || key == '\x1B')
	) {
		return EventResponse::eConsumed;
	}

	/**/

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();

	/**/

	if (key >= 0x30 && key <= 0x39) {
		const auto maxChars { static_cast<u64>(std::floor(std::log10(static_cast<long double>(limits.max)))) + 1uLL };

		if (_stringified.size() >= maxChars) {
			return EventResponse::eConsumed;
		}

		_stringified.append(&key, 1);

	} else if (key >= 0x58 && key <= 0x62 && event_._modifier == 4096) {

		const auto maxChars { static_cast<u64>(std::floor(std::log10(static_cast<long double>(limits.max)))) + 1uLL };
		char numChar = key < 0x62 ? key - 0x28u : '0';

		if (_stringified.size() >= maxChars) {
			return EventResponse::eConsumed;
		}

		_stringified.append(&numChar, 1);

	} else if (key == '-') {

		const auto precision = getDataAttributes().valueOf<attr::InputData::precision>();
		const auto allowSigned = precision == InputIntegralPrecision::eS8 ||
			precision == InputIntegralPrecision::eS16 ||
			precision == InputIntegralPrecision::eS32 ||
			precision == InputIntegralPrecision::eS64;
		if (not allowSigned || not _stringified.empty()) {
			return EventResponse::eConsumed;
		}

		_stringified.append(&key, 1);

	} else if (key == /* Backspace */'\b') {

		if (_stringified.empty()) {
			return EventResponse::eConsumed;
		}

		_stringified = _stringified.substr(0, _stringified.size() - 1);

	} else if (key == /* Return */'\r' || key == /* Escape */'\x1B') {

		updateValueAndValidity(true, true);
		return EventResponse::eConsumed;
	}

	_text->setText(_stringified);
	markAsDirty();
	return EventResponse::eConsumed;
}

EventReply InputIntegral::invokeOnBlur(cref<FocusEvent> event_) {
	updateValueAndValidity(true, true);
	return Input::invokeOnBlur(event_);
}

void InputIntegral::onAttachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.attach(this, getDataAttributes().get<attr::InputData::value>());
	}
	Input::onAttachDataWatcher(watcher_);
}
void InputIntegral::onDetachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.detach(getDataAttributes().get<attr::InputData::value>());
	}
	Input::onDetachDataWatcher(watcher_);
}

/**/

SharedPtr<InputIntegral> uikit::makeInputIntegral() {

	const auto content = make_sptr<uikit::Stack>();
	content->getLayoutAttributes().update<engine::reflow::attr::BoxLayout::placement>(ReflowPlacement::eMiddleLeft);

	auto text = make_sptr<uikit::Text>();

	auto result = make_sptr<InputIntegral>(clone(content), clone(text));
	content->setParent(result);
	content->addChild(uikit::makeFieldSurface(*result));
	content->addChild(hg::move(text));

	return result;
}
