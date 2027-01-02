#include "SearchField.hpp"

#include "TextEditInternal.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

SearchField::SearchField(
	mref<SharedPtr<uikit::Stack>> content_,
	mref<SharedPtr<uikit::Text>> text_,
	SharedPtr<uikit::Text> trailing_,
	const StringView textKey_
) :
	InheritMeta(hg::move(content_), hg::move(text_), textKey_),
	_trailing(hg::move(trailing_)) {}

SearchField::~SearchField() = default;

string SearchField::getTag() const noexcept {
	return std::format(R"(SearchField <{:#x}>)", reinterpret_cast<u64>(this));
}

void SearchField::clear() {

	// Value and edit both: tick() writes the value back into a pristine field
	setValue({});
	markAsPristine();
	settleEdit();

	// A pristine field keeps the look of a rejected text
	settleStatus(InputControlStatus::eValid);

	report();
}

void SearchField::setTrailing(const StringView text_) {
	_trailing->setText(string { text_ });
}

void SearchField::disable() {

	const auto shown = String { edit().text() };
	InputText::disable();

	if (edit().text() != shown) {
		report();
	}
}

void SearchField::setReadOnly(const bool readOnly_) {

	const auto shown = String { edit().text() };
	InputText::setReadOnly(readOnly_);

	if (edit().text() != shown) {
		report();
	}
}

EventReply SearchField::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	// An open composition is the innermost layer, InputText cancels it first
	if (event_._key == input::key::escape && state().isFocus() && isEditable() && edit().composition().empty()) {
		if (not edit().text().empty()) {
			clear();
			return EventResponse::eConsumed;
		}

		// Leaving must not bring back a committed text the listener no longer knows
		setValue({});
		markAsPristine();
	}

	return InputText::invokeOnKeyDown(event_);
}

void SearchField::onEdited() {
	const auto self = shared_from_this();
	InputText::onEdited();
	report();
}

void SearchField::report() {

	// Copies: the listener may drop the field, or change the text it reads
	if (const auto search = onSearch) {
		const auto text = String { edit().text() };
		search(text);
	}
}

/**/

SharedPtr<SearchField> uikit::makeSearchField(String placeholder_, SharedPtr<Widget> icon_) {

	const auto content = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::fieldHost });
	auto text = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldText }, nullptr);

	auto trailing = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::searchTrailing }, nullptr);

	auto result = make_sptr<SearchField>(clone(content), clone(text), clone(trailing), UikitComponentNames::fieldText);
	content->setParent(result);

	// The icon stands after the field's padding, the text a gap behind it
	SharedPtr<HorizontalLayout> leading {};
	auto leadPad = UikitComponentNames::fieldPad;
	if (icon_ != nullptr) {
		leading = make_sptr<HorizontalLayout>();
		leading->set<attr::BoxLayout::heightGrow>(1.F);
		leading->set<attr::FlexLayout::colGap>(0.F);
		leading->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
		leading->addChild(makeSpacer(UikitComponentNames::fieldPad));
		leading->addChild(hg::move(icon_));
		leadPad = UikitComponentNames::fieldGap;
	}

	uikit::buildFieldContent(*result, *content, hg::move(text), hg::move(trailing), hg::move(leading), false, leadPad);
	result->setPlaceholder(hg::move(placeholder_));

	return result;
}
