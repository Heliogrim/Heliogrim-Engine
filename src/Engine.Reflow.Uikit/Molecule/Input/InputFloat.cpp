#include "InputFloat.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "InputFloatInternal.hpp"
#include "TextEditInternal.hpp"
#include "TextEditSteps.hpp"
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

	[[nodiscard]] SharedPtr<uikit::InputFloat> makeField(
		const StringView unit_,
		SharedPtr<Widget> leading_,
		const bool axis_
	);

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

f64 uikit::narrowed(const f64 value_, const InputFloatPrecision precision_) noexcept {

	if (precision_ != InputFloatPrecision::eF32) {
		return value_;
	}

	// Narrowing past the widest f32 would give infinity
	constexpr auto widest = static_cast<f64>(std::numeric_limits<f32>::max());
	return static_cast<f32>(math::clamp(value_, -widest, widest));
}

String uikit::numberText(const f64 value_, const InputFloatPrecision precision_) {
	return precision_ == InputFloatPrecision::eF32 ?
		std::format(R"({:.5})", static_cast<f32>(value_)) :
		std::format(R"({:.8})", value_);
}

InputFloat::InputFloat(
	mref<SharedPtr<uikit::Stack>> content_,
	mref<SharedPtr<uikit::Text>> text_,
	mref<SharedPtr<uikit::Text>> unit_
) :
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
	_unit(hg::move(unit_)),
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
	return isPristine() && state().isLayoutOrRenderPending();
}

void InputFloat::tick() {

	if (state().isFocus()) {
		TextEditSteps::tickFocused(*this);
		return;
	}

	if (isTouched() && isPristine()) {
		markAsUntouched();
	}

	_edit.reset(shownText());
	showEdit(false);
}

void InputFloat::onStyleStatesChanged() {
	InputBase::onStyleStatesChanged();

	// The value and unit texts resolve with this field's states, but only the field hears of a change.
	if (_text != nullptr) {
		_text->onStyleStatesChanged();
	}

	if (_unit != nullptr) {
		_unit->onStyleStatesChanged();
	}
}

SharedPtr<uikit::Stack> InputFloat::getContent() const noexcept {
	return std::static_pointer_cast<uikit::Stack>(_children.getChild());
}

SharedPtr<uikit::Text> InputFloat::valueText() const noexcept {
	return _text;
}

SharedPtr<uikit::Text> InputFloat::unitText() const noexcept {
	return _unit;
}

InputFloat::input_type InputFloat::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void InputFloat::setValue(value_type next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(next_);
}

void InputFloat::setMixed(const bool mixed_) {

	if (_mixed == mixed_) {
		return;
	}

	_mixed = mixed_;

	if (isDirty()) {
		if (_mixed && _edit.text().empty()) {
			onEdited();
		}

	} else {
		if (not _edit.composition().empty()) {
			endTextComposition(_edit);
		}
		_edit.reset(shownText());
	}

	showEdit(state().isFocus());
}

void InputFloat::setEditText(const StringView text_) {
	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	_edit.reset(text_);
	onEdited();
	showEdit(state().isFocus());
}

void InputFloat::stepBy(const bool up_, const bool fine_, const bool coarse_) {

	// A step would take the running scrub's gesture start with it
	if (_scrubbing) {
		return;
	}

	const auto base = gestureBase();
	// A non-finite value set by code would pass the clamp as a limit
	if (base == None || not std::isfinite(base.value())) {
		return;
	}

	// Ctrl wins over Shift
	const auto factor = coarse_ ? 10. : fine_ ? .1 : 1.;
	const auto step = usableStep(getDataAttributes().valueOf<attr::InputData::step>()) * factor;

	// From typed text the step is absolute
	if (isDirty()) {
		_mixed = false;
	}

	_gestureStart = base;
	commitValue(base.value() + (up_ ? step : -step));
	_gestureStart = None;

	_edit.selectAll();
	showEdit(state().isFocus());
}

void InputFloat::scrubBy(const f32 dx_, const u32 modifier_) {

	if (not _scrubbing) {
		const auto base = gestureBase();
		// A non-finite value set by code would pass the clamp as a limit
		if (base == None || not std::isfinite(base.value())) {
			return;
		}

		_gestureStart = base;
		_scrubAnchor = ScrubAnchor { .from = base.value(), .factor = scrubFactor(modifier_) };
		_scrubRestore = value();
		_scrubWarned = styleStates() & InteractiveStateFlagBits::eWarning;
		_scrubTyped = None;
		_scrubMixed = _mixed;
		if (isDirty()) {
			_scrubTyped = String { _edit.text() };
			_mixed = false;
		}
		_scrubbing = true;
		setStyleState(InteractiveStateFlagBits::eDrag, true);
	}

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	const auto [next, clamped] = constrain(scrubTarget(
		_scrubAnchor,
		dx_,
		usableStep(getDataAttributes().valueOf<attr::InputData::step>()),
		modifier_,
		limits.min,
		limits.max
	));
	const auto changed = next != value();

	settleStatus(InputControlStatus::eValid);
	setValue(next);
	markAsPristine();

	_edit.reset(format(next));
	showEdit(state().isFocus());
	setStyleState(InteractiveStateFlagBits::eWarning, clamped);

	// Last, a listener may end the scrub
	if (changed) {
		::hg::discard = _emitter.emit(
			ReflowEventNames::InputChangeEvent,
			InputChangeEvent { shared_from_this(), InputChangePhase::eLive }
		);
	}
}

void InputFloat::endScrub(const InputChangePhase phase_) {

	if (not _scrubbing) {
		return;
	}

	// First, so a listener which takes the focus away does not end it twice
	_scrubbing = false;
	_scrubPressX = None;
	setStyleState(InteractiveStateFlagBits::eDrag, false);

	// A drag which ends on its start value changed nothing, so it commits nothing
	const auto idle = phase_ == InputChangePhase::eCommit && value() == _gestureStart.value();
	if (phase_ == InputChangePhase::eCommit && not idle) {
		// The value is within the limits by now, so the commit would drop the scrub's clamp warning
		const auto warned = styleStates() & InteractiveStateFlagBits::eWarning;
		commitValue(value(), warned);

	} else {
		_mixed = _scrubMixed;
		setValue(_scrubRestore);
		// A cancelled gesture has no delta
		_gestureStart = _scrubRestore;
		if (_scrubTyped != None) {
			_edit.reset(_scrubTyped.value());
			onEdited();

		} else {
			_edit.reset(shownText());
			setStyleState(InteractiveStateFlagBits::eWarning, _scrubWarned);
		}

		if (phase_ == InputChangePhase::eCancel) {
			// A cancel releases the capture, so the button's release never gets here
			releaseTextClick(_downBeforeFocus, _keepSelection);
		}

		// An idle release takes back the eLive values as well
		::hg::discard = _emitter.emit(
			ReflowEventNames::InputChangeEvent,
			InputChangeEvent { shared_from_this(), InputChangePhase::eCancel }
		);
	}

	_gestureStart = None;
	if (idle && _pressMarks != None) {
		_edit.setCaret(_pressMarks.value().anchor, false);
		_edit.setCaret(_pressMarks.value().caret, true);

	} else {
		_edit.selectAll();
	}
	showEdit(state().isFocus());
}

ref<const TextEditModel> InputFloat::edit() const noexcept {
	return _edit;
}

InputFloat::value_type InputFloat::gestureDelta() const noexcept {
	return _gestureStart == None ? 0. : value() - _gestureStart.value();
}

bool InputFloat::isScrubbing() const noexcept {
	return _scrubbing;
}

bool InputFloat::isChanged() const noexcept {
	if (_default == None || _missing) {
		return false;
	}

	// Narrowed like a commit of the default, but never clamped, so a value outside the limits differs
	const auto precision = getDataAttributes().valueOf<attr::InputData::precision>();
	return _mixed || narrowed(value(), precision) != narrowed(constrain(_default.value()).first, precision);
}

bool InputFloat::isEditing() const noexcept {
	return TextEditSteps::isEditing(*this, _scrubbing);
}

bool InputFloat::highlightValue(const StringView part_) {
	return _text->highlight(part_);
}

void InputFloat::onBindingMissing(const StringView slot_, const bool missing_) {
	Input::onBindingMissing(slot_, missing_);
	TextEditSteps::onBindingMissing(*this, slot_);
	// A held press must not scrub once the value returns
	if (missing_ && slot_ == attr::InputData::value) {
		_scrubPressX = None;
	}
}

void InputFloat::disable() {
	// Before the field counts as disabled, so a listener sees the same state as for Escape
	endScrub(InputChangePhase::eCancel);
	// A held press must not scrub after the next enable()
	_scrubPressX = None;
	TextEditSteps::dropEdit(*this);
	Input::disable();
}

void InputFloat::setReadOnly(const bool readOnly_) {
	// As in disable()
	if (readOnly_) {
		endScrub(InputChangePhase::eCancel);
		_scrubPressX = None;
		TextEditSteps::dropEdit(*this);
	}
	Input::setReadOnly(readOnly_);
}

void InputFloat::reset() {

	if (_default == None || _missing) {
		return;
	}

	// The drag ends without its own commit or cancel, the commit below stands for both
	if (_scrubbing) {
		_scrubbing = false;
		_scrubPressX = None;
		_scrubMixed = false;
		setStyleState(InteractiveStateFlagBits::eDrag, false);
	}
	_gestureStart = None;

	if (not _edit.composition().empty()) {
		endTextComposition(_edit);
	}

	_mixed = false;
	commitValue(constrain(_default.value()).first, false);
}

void InputFloat::updateValueAndValidity(const bool propagate_, const bool emit_) {

	// The scrub commits on its own end; a validation from outside only settles the status
	if (_scrubbing) {
		settleStatus(InputControlStatus::eValid);
		return;
	}

	// Nothing typed over a mixed field: nothing to commit
	if (_mixed && _edit.text().empty()) {
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
		return;
	}

	const auto parsed = parse();
	if (parsed == None) {
		settleStatus(InputControlStatus::eInvalid);
		TextEditSteps::rejectEdit(
			*this,
			rejectionReason(),
			_unit != nullptr ? StringView { _unit->getText() } : StringView {}
		);
		return;
	}

	_mixed = false;
	commitValue(parsed.value());
}

Widget::listen_handle_type InputFloat::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply InputFloat::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	// A running scrub owns the keyboard, an edit or commit would cut into its gesture
	if (_scrubbing) {
		if (event_._key != input::key::escape) {
			return EventReply::consumed();
		}

		endScrub(InputChangePhase::eCancel);
		return EventReply::consumed().withRelease();
	}

	if (not state().isFocus() || not isEnabled()) {
		return EventResponse::eUnhandled;
	}

	// Enter accepts the composed text first, then commits like any other Enter
	if (auto composed = takeCompositionOnEnter(_edit, event_); not composed.empty()) {
		static_cast<void>(invokeOnTextInput(TextInputEvent { ::hg::move(composed), false }));
	}

	auto clipboard = DecimalPointClipboard {};
	const auto [reply, action] = routeTextEditKey(_edit, event_, clipboard, isReadOnly());
	if (action == TextEditKeyAction::eUnhandled) {
		const auto up = event_._key == input::key::up;
		if (not up && event_._key != input::key::down) {
			return reply;
		}

		const auto coarse = (event_._modifier & input::mod::ctrl) != 0u;
		// An IME composition or a read-only field steps nothing, but a Ctrl chord must not reach the editor shortcuts
		if (not _edit.composition().empty() || not isEditable()) {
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

		TextEditSteps::dropEdit(*this);
	}

	showEdit(true);
	return reply;
}

EventReply InputFloat::invokeOnTextInput(ref<const TextInputEvent> event_) {

	if (not state().isFocus() || not isEditable()) {
		return EventResponse::eUnhandled;
	}

	if (_scrubbing) {
		return EventResponse::eConsumed;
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

	showEdit(true);
	return EventResponse::eConsumed;
}

EventReply InputFloat::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	const auto scrubs = event_._button == input::mouse::left && isEditable();
	if (scrubs) {
		_scrubPressX = static_cast<f32>(event_._pointer.x);
		// Only a focused field has a caret worth keeping, focusing selects all
		_pressMarks = None;
		if (state().isFocus()) {
			_pressMarks = _edit.marks();
		}
	}

	auto reply = pressTextClick(_downBeforeFocus, _keepSelection, state().isFocus(), _edit, *_text, event_, TextEditSteps::emptyText(*this));
	showMixedKey(*_text, not TextEditSteps::emptyText(*this).empty() && _edit.displayText().empty(), UikitComponentNames::fieldText);
	return scrubs ? hg::move(reply).withCapture() : reply;
}

EventReply InputFloat::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	// The router keeps the capture on another button's release, so the drag goes on
	if (event_._button == input::mouse::left) {
		endScrub(InputChangePhase::eCommit);
		_scrubPressX = None;
	}

	releaseTextClick(_downBeforeFocus, _keepSelection);
	return Input::invokeOnMouseButtonUp(event_);
}

EventReply InputFloat::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {

	// The release may never arrive, so a move without the button ends the press
	// A move carries SDL's button mask, where the left bit equals the left button's id
	if ((event_._button & input::mouse::left) == 0u) {
		endScrub(InputChangePhase::eCancel);
		_scrubPressX = None;
		return Input::invokeOnMouseMove(event_);
	}

	if (_scrubPressX == None || not isEditable()) {
		return Input::invokeOnMouseMove(event_);
	}

	const auto dx = static_cast<f32>(event_._pointer.x) - _scrubPressX.value();
	// Without a base no scrub can start, so the move stays with the text
	if (not _scrubbing && (std::abs(dx) < scrubThreshold || gestureBase() == None)) {
		return Input::invokeOnMouseMove(event_);
	}

	scrubBy(dx, event_._modifier);
	return EventReply::consumed();
}

EventReply InputFloat::invokeOnFocus(cref<FocusEvent> event_) {

	// A rejected buffer stays for the user to fix
	if (isPristine()) {
		_edit.reset(shownText());
	}

	_edit.selectAll();
	focusTextClick(_downBeforeFocus, _keepSelection, state().isPressed());

	showEdit(true);
	return Input::invokeOnFocus(event_);
}

EventReply InputFloat::invokeOnBlur(cref<FocusEvent> event_) {

	// Before the commit below, losing the focus gives the scrub up
	endScrub(InputChangePhase::eCancel);

	TextEditSteps::commitEdit(*this);
	TextEditSteps::resetPristine(*this);

	showEdit(false);
	return Input::invokeOnBlur(event_);
}

void InputFloat::settleEdit() {
	endScrub(InputChangePhase::eCancel);
	// A held press must not scrub what the field shows next
	_scrubPressX = None;
	TextEditSteps::settle(*this);
}

void InputFloat::onEdited() {

	if (_mixed && _edit.text().empty()) {
		setStyleState(InteractiveStateFlagBits::eWarning, false);
		settleStatus(InputControlStatus::eValid);
		markAsPristine();
		return;
	}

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

String InputFloat::rejectionReason() const {

	auto overflow = false;
	const auto result = parseNumber<f64>(_edit.text(), &overflow);
	if (result == None) {
		return String { overflow ? tooLargeReason : notANumberReason };
	}

	if (std::isnan(result.value())) {
		return String { notANumberReason };
	}

	const auto typeMax = getDataAttributes().valueOf<attr::InputData::precision>() == InputFloatPrecision::eF32 ?
		static_cast<f64>(std::numeric_limits<f32>::max()) :
		std::numeric_limits<f64>::max();
	if (std::abs(result.value()) > typeMax) {
		return String { tooLargeReason };
	}

	// A limit at or past the end of the type is no bound
	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	return TextEditSteps::numberReason(
		limits.min > -typeMax ? format(limits.min) : String {},
		limits.max < typeMax ? format(limits.max) : String {}
	);
}

String InputFloat::format(const f64 value_) const {
	return numberText(value_, getDataAttributes().valueOf<attr::InputData::precision>());
}

Opt<InputFloat::value_type> InputFloat::gestureBase() const noexcept {
	return isDirty() ? parse() : SomeVal<value_type>(value());
}

std::pair<InputFloat::value_type, bool> InputFloat::constrain(const value_type requested_) const noexcept {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	// Checked before narrowing, so a value on a limit does not count as outside of it
	const auto clamped = requested_ < limits.min || limits.max < requested_;

	// Clamped after narrowing, which may round past a limit
	const auto precision = getDataAttributes().valueOf<attr::InputData::precision>();
	return { math::clamp(narrowed(requested_, precision), limits.min, limits.max), clamped };
}

void InputFloat::commitValue(const value_type requested_, const bool warned_) {

	const auto [next, clamped] = constrain(requested_);

	settleStatus(InputControlStatus::eValid);
	setValue(next);
	markAsPristine();

	_edit.reset(shownText());
	showEdit(state().isFocus());
	setStyleState(InteractiveStateFlagBits::eWarning, clamped || warned_);

	// Last, a listener reads the settled field
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this() });
}

String InputFloat::shownText() const {
	// A scrub shows its digits, also over a mixed field
	return _missing || (_mixed && not _scrubbing) ? String {} : format(value());
}

void InputFloat::showEdit(const bool focused_) {
	const auto emptyText = TextEditSteps::emptyText(*this);
	showMixedKey(*_text, not emptyText.empty() && _edit.displayText().empty(), UikitComponentNames::fieldText);
	showTextEdit(_edit, *_text, focused_, emptyText);
}

/**/

SharedPtr<InputFloat> uikit::makeInputFloat(const StringView unit_, SharedPtr<Widget> leading_) {
	return makeField(unit_, hg::move(leading_), false);
}

SharedPtr<InputFloat> uikit::makeAxisField(const StringView unit_, SharedPtr<Widget> leading_) {
	return makeField(unit_, hg::move(leading_), true);
}

bool uikit::sameNumber(const f64 left_, const f64 right_) noexcept {
	return left_ == right_ || (std::isnan(left_) && std::isnan(right_));
}

/**/

namespace {
	f64 usableStep(const f64 step_) noexcept {
		return step_ > 0. ? step_ : 0.1;
	}

	SharedPtr<InputFloat> makeField(const StringView unit_, SharedPtr<Widget> leading_, const bool axis_) {

		const auto content = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::fieldHost });
		auto text = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldText }, nullptr);

		auto unit = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldUnitText }, nullptr);
		unit->setText(String { unit_ });

		auto result = make_sptr<InputFloat>(clone(content), clone(text), clone(unit));
		content->setParent(result);
		uikit::buildFieldContent(
			*result, *content, hg::move(text), hg::move(unit), hg::move(leading_), axis_, UikitComponentNames::fieldPad
		);

		return result;
	}
}
