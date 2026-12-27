#include "DropdownList.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

uikit::DropdownList::DropdownList() :
	InheritMeta(ReflowClassList { UikitComponentNames::dropdownList }),
	_labels(),
	_rows(),
	_highlighted(None),
	_prefix() {}

uikit::DropdownList::~DropdownList() = default;

string uikit::DropdownList::getTag() const noexcept {
	return std::format(R"(DropdownList <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::DropdownList::isFocusable() const noexcept {
	return true;
}

void uikit::DropdownList::build(Vector<String> labels_, const Opt<u32> highlighted_, std::function<void(u32)> onPick_) {
	_labels = ::hg::move(labels_);
	_onPick = ::hg::move(onPick_);

	auto surface = make_sptr<Surface>();
	surface->component = String { UikitComponentNames::dropdownList };
	addChild(::hg::move(surface));

	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->set<attr::FlexLayout::rowGap>(0.F);
	column->addChild(makeSpacer(UikitComponentNames::dropdownPad));

	for (const auto& label : _labels) {
		auto row = make_sptr<Stack>();
		row->set<attr::BoxLayout::widthGrow>(1.F);

		auto look = make_sptr<Surface>();
		look->component = String { UikitComponentNames::dropdownRow };
		look->stateHost = row.get();
		row->addChild(::hg::move(look));

		auto text = make_sptr<Text>(ReflowClassList { UikitComponentNames::dropdownText }, nullptr);
		text->setText(String { label });
		text->stateHost = row;
		text->set<attr::BoxLayout::widthGrow>(1.F);
		row->addChild(::hg::move(text));

		column->addChild(row);
		_rows.emplace_back(::hg::move(row));
	}

	column->addChild(makeSpacer(UikitComponentNames::dropdownPad));

	auto frame = make_sptr<HorizontalLayout>();
	frame->set<attr::BoxLayout::widthGrow>(1.F);
	frame->set<attr::FlexLayout::colGap>(0.F);
	frame->addChild(makeSpacer(UikitComponentNames::dropdownPad));
	frame->addChild(::hg::move(column));
	frame->addChild(makeSpacer(UikitComponentNames::dropdownPad));
	addChild(::hg::move(frame));

	highlight(highlighted_);
}

EventReply uikit::DropdownList::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	namespace key = ::hg::engine::input::key;
	const auto last = static_cast<u32>(_rows.size()) - 1u;

	if (event_._key == key::down) {
		highlight(Some(u32 { _highlighted.has_value() ? std::min(_highlighted.value() + 1u, last) : 0u }));

	} else if (event_._key == key::up) {
		highlight(Some(u32 { _highlighted.has_value() ? std::max(_highlighted.value(), 1u) - 1u : last }));

	} else if (event_._key == key::enter && _highlighted.has_value()) {
		pick(_highlighted.value());

	} else {
		return EventResponse::eUnhandled;
	}

	return EventReply::consumed();
}

EventReply uikit::DropdownList::invokeOnTextInput(ref<const TextInputEvent> event_) {

	if (event_._composing) {
		return EventResponse::eUnhandled;
	}

	auto prefix = _prefix;
	prefix += event_._text;

	const auto lower = [](const char char_) {
		return std::tolower(static_cast<unsigned char>(char_));
	};

	for (auto index = 0u; index < _labels.size(); ++index) {
		if (std::ranges::starts_with(_labels[index], prefix, {}, lower, lower)) {
			_prefix = ::hg::move(prefix);
			highlight(Some(u32 { index }));
			break;
		}
	}

	return EventReply::consumed();
}

EventReply uikit::DropdownList::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	const auto hit = rowAt(math::vec2 { static_cast<f32>(event_._pointer.x), static_cast<f32>(event_._pointer.y) });
	if (not hit.has_value()) {
		return EventResponse::eUnhandled;
	}

	return EventReply::consumed();
}

EventReply uikit::DropdownList::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	const auto hit = rowAt(math::vec2 { static_cast<f32>(event_._pointer.x), static_cast<f32>(event_._pointer.y) });
	if (not hit.has_value()) {
		return EventResponse::eUnhandled;
	}

	// The release picks, so that it never reaches the widget below the closed list
	if (_rows[hit.value()]->state().isPressed()) {
		pick(hit.value());
	}
	return EventReply::consumed();
}

EventReply uikit::DropdownList::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {

	const auto hit = rowAt(math::vec2 { static_cast<f32>(event_._pointer.x), static_cast<f32>(event_._pointer.y) });
	if (hit.has_value()) {
		highlight(hit);
	}

	return EventResponse::eUnhandled;
}

Opt<u32> uikit::DropdownList::rowAt(const math::vec2 point_) const {
	return childIndexAt(_rows, point_);
}

void uikit::DropdownList::highlight(const Opt<u32> index_) {

	const auto mark = [this](const u32 row_, const bool on_) {
		_rows[row_]->setStyleState(InteractiveStateFlagBits::eSelected, on_);

		// A plain stack does not forward state changes, so the row's surface and text restyle here.
		for (const auto& part : *_rows[row_]->children()) {
			part->onStyleStatesChanged();
		}
	};

	if (_highlighted.has_value()) {
		mark(_highlighted.value(), false);
	}

	_highlighted = index_;

	if (_highlighted.has_value()) {
		mark(_highlighted.value(), true);
	}
}

void uikit::DropdownList::pick(const u32 index_) {
	// The pick closes the popup, which holds this list
	const auto self = shared_from_this();
	_onPick(index_);
}
