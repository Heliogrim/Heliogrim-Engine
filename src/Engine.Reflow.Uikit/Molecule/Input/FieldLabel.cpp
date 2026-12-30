#include "FieldLabel.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Desc/Surface.hpp"
#include "../../Exp/ActionButton.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::FieldLabel::FieldLabel(Vector<wptr<InputBase>> inputs_, wptr<const Widget> hoverHost_) :
	InheritMeta(),
	_inputs(::hg::move(inputs_)),
	_hoverHost(::hg::move(hoverHost_)),
	_dotSlot(),
	_text(),
	_reset() {}

uikit::FieldLabel::~FieldLabel() = default;

string uikit::FieldLabel::getTag() const noexcept {
	return std::format(R"(FieldLabel <{:#x}>)", reinterpret_cast<u64>(this));
}

sptr<uikit::Text> uikit::FieldLabel::labelText() const noexcept {
	return _text;
}

sptr<uikit::ActionButton> uikit::FieldLabel::resetButton() const noexcept {
	return _reset;
}

bool uikit::FieldLabel::shouldTick() const noexcept {
	return wantsDot() == _dotSlot->children()->empty() || wantsReset() != _reset->isEnabled();
}

void uikit::FieldLabel::tick() {
	HorizontalLayout::tick();
	refresh();
}

EventReply uikit::FieldLabel::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	const auto input = _inputs.empty() ? nullptr : _inputs.front().lock();
	// A drag from elsewhere or a release bubbling up from the reset button is no click on the label
	const auto pressed = _text->state().isPressed() || _dotSlot->state().isPressed();
	if (event_._button != ::hg::engine::input::mouse::left || not pressed || input == nullptr || not input->isEditable()) {
		return EventReply::unhandled();
	}

	input->onLabelClick();
	return EventReply::consumed();
}

void uikit::FieldLabel::build(const StringView label_) {
	set<attr::BoxLayout::heightShrink>(0.F);
	set<attr::FlexLayout::colGap>(0.F);
	set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	_dotSlot = make_sptr<HorizontalLayout>();
	_dotSlot->set<attr::BoxLayout::widthShrink>(0.F);
	_dotSlot->set<attr::BoxLayout::heightShrink>(0.F);
	_dotSlot->set<attr::FlexLayout::colGap>(0.F);
	_dotSlot->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	addChild(_dotSlot);

	_text = make_sptr<Text>(ReflowClassList { UikitComponentNames::fieldLabelText }, nullptr);
	_text->setText(String { label_ });
	// Its own host, so the style resolves with the eSelected set on the text itself.
	_text->stateHost = _text;
	_text->set<attr::BoxLayout::widthGrow>(1.F);
	_text->set<attr::BoxLayout::widthShrink>(1.F);
	addChild(_text);
	addChild(makeSpacer(UikitComponentNames::fieldLabelGap));

	_reset = make_sptr<ActionButton>();
	_reset->set<attr::BoxLayout::widthShrink>(0.F);
	_reset->set<attr::BoxLayout::heightShrink>(0.F);
	_reset->set<attr::BoxLayout::placement>(ReflowPlacement::eTopLeft);
	_reset->onClick = [inputs = _inputs] {
		// A listener may drop the row, and this closure with it
		const auto targets = inputs;
		// Last to first, so that a unit may convert its number before the number is asked
		for (const auto& input : std::views::reverse(targets)) {
			// The button also follows a disabled or read-only input only at the next tick
			if (const auto target = input.lock(); target != nullptr && target->isChanged() && target->isEditable()) {
				target->reset();
			}
		}
	};
	_reset->addChild(makeStateSurface(UikitComponentNames::fieldReset));

	auto glyph = make_sptr<Text>(ReflowClassList { UikitComponentNames::fieldResetText }, nullptr);
	glyph->setText("\u21BA");
	glyph->stateHost = _reset;
	glyph->set<attr::BoxLayout::widthShrink>(0.F);
	glyph->set<attr::BoxLayout::heightShrink>(0.F);

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthShrink>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(::hg::move(glyph));
	_reset->addChild(::hg::move(row));

	_reset->setEnabled(false);
	addChild(_reset);

	refresh();
}

void uikit::FieldLabel::refresh() {
	const auto changed = wantsDot();

	// Only the slot changes its children, so the reset button is never rebuilt, also not during its own click.
	if (changed == _dotSlot->children()->empty()) {
		if (changed) {
			_dotSlot->addChild(makeSpacer(UikitComponentNames::fieldChangedDot));
			_dotSlot->addChild(makeSpacer(UikitComponentNames::fieldLabelGap));

		} else {
			_dotSlot->clearChildren();
		}
	}

	_text->setStyleState(InteractiveStateFlagBits::eSelected, changed);
	_reset->setEnabled(wantsReset());
}

bool uikit::FieldLabel::wantsDot() const noexcept {
	return std::ranges::any_of(
		_inputs,
		[](const auto& input_) {
			const auto input = input_.lock();
			return input != nullptr && input->isChanged();
		}
	);
}

bool uikit::FieldLabel::wantsReset() const noexcept {
	const auto host = _hoverHost.lock();
	if (host == nullptr || not (host->styleStates() & InteractiveStateFlagBits::eHover)) {
		return false;
	}

	return std::ranges::any_of(
		_inputs,
		[](const auto& input_) {
			const auto input = input_.lock();
			return input != nullptr && input->isChanged() && input->isEditable();
		}
	);
}

SharedPtr<uikit::FieldLabel> uikit::makeFieldLabel(
	const StringView label_,
	ref<const Vector<SharedPtr<InputBase>>> inputs_,
	ref<const SharedPtr<Widget>> hoverHost_
) {
	auto label = make_sptr<FieldLabel>(Vector<wptr<InputBase>> { inputs_.begin(), inputs_.end() }, hoverHost_);
	label->build(label_);
	return label;
}
