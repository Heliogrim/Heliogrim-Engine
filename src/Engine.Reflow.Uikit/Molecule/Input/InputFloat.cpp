#include "InputFloat.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "TextEditInternal.hpp"
#include "../../UikitComponentNames.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// Zero, negative and NaN steps fall back to the default, like a scrub of a whole number field
	[[nodiscard]] f64 usableStep(const f64 step_) noexcept;

	// A pasted decimal comma reads like a typed one
	class DecimalPointClipboard final :
		public TextClipboard {
	public:
		[[nodiscard]] String get() const override {
			auto text = platformTextClipboard().get();
			std::ranges::replace(text, ',', '.');
			return text;
		}

		void set(const StringView utf8_) override {
			platformTextClipboard().set(utf8_);
		}
	};
}

InputFloat::InputFloat(mref<SharedPtr<uikit::Stack>> content_, mref<SharedPtr<uikit::Text>> text_) :
	InheritMeta(hg::move(content_), ReflowClassList {}, nullptr),
	Atom(
		{
			InputFloatDataAttributes {
				math::dvec2 { -std::numeric_limits<f64>::infinity(), std::numeric_limits<f64>::infinity() },
				InputFloatPrecision::eF32,
				0.1,
				0.
			}
		},
		{},
		{}
	),
	_text(hg::move(text_)),
	_edit() {
	bindAttributeOwner(this);
	_edit.setFilter([](const u32 codePoint_) {
		return codePoint_ < 0x80u && StringView { "0123456789+-.eE" }.contains(static_cast<char>(codePoint_));
	});
}

InputFloat::~InputFloat() = default;

string InputFloat::getTag() const noexcept {
	return std::format(R"(InputFloat <{:#x}>)", reinterpret_cast<u64>(this));
}

bool InputFloat::isFocusable() const noexcept {
	return isEnabled();
}

bool InputFloat::shouldTick() const noexcept {
	return not state().isFocus() && isPristine() && state().isLayoutOrRenderPending();
}

void InputFloat::tick() {

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	_edit.reset(format(value()));
	showTextEdit(_edit, *_text, false);
}

SharedPtr<uikit::Stack> InputFloat::getContent() const noexcept {
	return std::static_pointer_cast<uikit::Stack>(_children.getChild());
}

SharedPtr<uikit::Text> InputFloat::valueText() const noexcept {
	return _text;
}

InputFloat::input_type InputFloat::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputFloat::setValue(value_type next_) {
	if (getDataAttributes().update<attr::InputData::value>(next_)) {
		markAsPending(true, true);
	}
}

void InputFloat::setEditText(const StringView text_) {
	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	_edit.reset(text_);
	onEdited();
	showTextEdit(_edit, *_text, state().isFocus());
}

void InputFloat::stepBy(const bool up_, const bool fine_, const bool coarse_) {

	const auto base = gestureBase();
	// A non-finite value set by code would pass the clamp as a limit
	if (base == None || not std::isfinite(base.value())) {
		return;
	}

	// Ctrl wins over Shift
	const auto factor = coarse_ ? 10. : fine_ ? .1 : 1.;
	const auto step = usableStep(getDataAttributes().valueOf<attr::InputData::step>()) * factor;

	_gestureStart = base;
	commitValue(base.value() + (up_ ? step : -step));
	_gestureStart = None;

	_edit.selectAll();
	showTextEdit(_edit, *_text, state().isFocus());
}

ref<const TextEditModel> InputFloat::edit() const noexcept {
	return _edit;
}

InputFloat::value_type InputFloat::gestureDelta() const noexcept {
	return _gestureStart == None ? 0. : value() - _gestureStart.value();
}

void InputFloat::updateValueAndValidity(const bool propagate_, const bool emit_) {

	const auto parsed = parse();
	if (parsed == None) {
		settleStatus(InputControlStatus::eInvalid);
		return;
	}

	commitValue(parsed.value());
}

Widget::listen_handle_type InputFloat::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply InputFloat::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (not state().isFocus()) {
		return EventResponse::eUnhandled;
	}

	// Enter accepts the composed text first, then commits like any other Enter
	if (auto composed = takeCompositionOnEnter(_edit, event_); not composed.empty()) {
		static_cast<void>(invokeOnTextInput(TextInputEvent { ::hg::move(composed), false }));
	}

	auto clipboard = DecimalPointClipboard {};
	const auto [reply, action] = routeTextEditKey(_edit, event_, clipboard);
	if (action == TextEditKeyAction::eUnhandled) {
		const auto up = event_._key == input::key::up;
		if (not up && event_._key != input::key::down) {
			return reply;
		}

		const auto coarse = (event_._modifier & input::mod::ctrl) != 0u;
		// An IME composition keeps its arrows, but a Ctrl chord must not reach the editor shortcuts
		if (not _edit.composition().empty()) {
			return coarse ? EventReply::consumed() : reply;
		}

		stepBy(up, (event_._modifier & input::mod::shift) != 0u, coarse);
		return EventReply::consumed();
	}

	if (action == TextEditKeyAction::eEdited) {
		onEdited();

	} else if (action == TextEditKeyAction::eCommit) {
		// The shown text is rounded, so it is only written back after an edit
		if (isDirty()) {
			updateValueAndValidity(true, true);
		}
		_edit.selectAll();

	} else if (action == TextEditKeyAction::eCancel) {
		// A pristine field has nothing to revert, so Escape leaves it
		if (not isDirty()) {
			return EventReply { reply }.withFocus(textEditEscapeTarget(shared_from_this()));
		}

		_edit.reset(format(value()));
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
	}

	showTextEdit(_edit, *_text, true);
	return reply;
}

EventReply InputFloat::invokeOnTextInput(ref<const TextInputEvent> event_) {

	if (not state().isFocus()) {
		return EventResponse::eUnhandled;
	}

	if (event_._composing) {
		_edit.setComposition(event_._text);

	} else {
		// A decimal comma, as typed on several layouts and numpads
		auto typed = String { event_._text };
		std::ranges::replace(typed, ',', '.');
		if (_edit.insert(typed)) {
			onEdited();
		}
	}

	showTextEdit(_edit, *_text, true);
	return EventResponse::eConsumed;
}

EventReply InputFloat::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	return pressTextClick(_downBeforeFocus, _keepSelection, state().isFocus(), _edit, *_text, event_);
}

EventReply InputFloat::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	releaseTextClick(_downBeforeFocus, _keepSelection);
	return Input::invokeOnMouseButtonUp(event_);
}

EventReply InputFloat::invokeOnFocus(cref<FocusEvent> event_) {

	// A rejected buffer stays for the user to fix
	if (isPristine()) {
		_edit.reset(format(value()));
	}

	_edit.selectAll();
	focusTextClick(_downBeforeFocus, _keepSelection, state().isPressed());

	showTextEdit(_edit, *_text, true);
	return Input::invokeOnFocus(event_);
}

EventReply InputFloat::invokeOnBlur(cref<FocusEvent> event_) {

	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	if (isDirty()) {
		updateValueAndValidity(true, true);
	}

	showTextEdit(_edit, *_text, false);
	return Input::invokeOnBlur(event_);
}

void InputFloat::onAttachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.attach(this, getDataAttributes().get<attr::InputData::value>());
	}
	Input::onAttachDataWatcher(watcher_);
}
void InputFloat::onDetachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) {
	if (getDataAttributes().queryOf<attr::InputData::value>() != nullptr) {
		watcher_.detach(getDataAttributes().get<attr::InputData::value>());
	}
	Input::onDetachDataWatcher(watcher_);
}

void InputFloat::onEdited() {
	markAsDirty();
	setStyleState(InteractiveStateFlagBits::eWarning, false);
	settleStatus(parse() == None ? InputControlStatus::eInvalid : InputControlStatus::eValid);
}

Opt<f64> InputFloat::parse() const noexcept {

	const auto result = parseNumber<f64>(_edit.text());
	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	if (
		result != None && (
			// A NaN would pass the clamp as the lower limit
			not std::isfinite(result.value()) || (
				getDataAttributes().valueOf<attr::InputData::precision>() == InputFloatPrecision::eF32 &&
				std::abs(result.value()) > std::numeric_limits<f32>::max()
			) ||
			// Checked before narrowing, so a value on a limit does not count as outside of it
			result.value() < limits.min || limits.max < result.value()
		)
	) {
		return None;
	}

	return result;
}

String InputFloat::format(const f64 value_) const {
	return (getDataAttributes().valueOf<attr::InputData::precision>() == InputFloatPrecision::eFloat) ?
		std::format(R"({:.5})", static_cast<f32>(value_)) :
		std::format(R"({:.8})", value_);
}

Opt<InputFloat::value_type> InputFloat::gestureBase() const noexcept {
	return isDirty() ? parse() : SomeVal<value_type>(value());
}

void InputFloat::commitValue(const value_type requested_) {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	auto next = requested_;
	const auto clamped = next < limits.min || limits.max < next;

	// Checked before narrowing, so a value on a limit does not count as outside of it
	if (getDataAttributes().valueOf<attr::InputData::precision>() == InputFloatPrecision::eF32) {
		// Narrowing past the widest f32 would give infinity
		constexpr auto widest = static_cast<f64>(std::numeric_limits<f32>::max());
		next = static_cast<f32>(math::clamp(next, -widest, widest));
	}

	// Clamped after narrowing, which may round past a limit
	next = math::clamp(next, limits.min, limits.max);

	/**/

	settleStatus(InputControlStatus::eValid);
	setValue(next);
	markAsPristine();

	_edit.reset(format(next));
	showTextEdit(_edit, *_text, state().isFocus());
	setStyleState(InteractiveStateFlagBits::eWarning, clamped);

	// Last, a listener reads the settled field
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });
}

/**/

SharedPtr<InputFloat> uikit::makeInputFloat(const StringView unit_) {

	const auto content = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::fieldHost });
	auto text = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldText }, nullptr);

	auto result = make_sptr<InputFloat>(clone(content), clone(text));
	content->setParent(result);
	uikit::buildFieldContent(*result, *content, hg::move(text), unit_);

	return result;
}

/**/

namespace {
	f64 usableStep(const f64 step_) noexcept {
		return step_ > 0. ? step_ : 0.1;
	}
}
