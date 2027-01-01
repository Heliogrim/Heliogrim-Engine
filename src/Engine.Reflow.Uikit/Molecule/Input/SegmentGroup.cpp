#include "SegmentGroup.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::SegmentGroup::SegmentGroup() :
	InheritMeta(),
	_items(),
	_selected(None),
	_hovered(None) {}

uikit::SegmentGroup::~SegmentGroup() = default;

string uikit::SegmentGroup::getTag() const noexcept {
	return std::format(R"(SegmentGroup <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::SegmentGroup::isFocusable() const noexcept {
	return not (styleStates() & InteractiveStateFlagBits::eDisable);
}

void uikit::SegmentGroup::select(const Opt<u32> index_) {
	const auto next = index_.has_value() && index_.value() < _items.size() ? index_ : Opt<u32> { None };
	if (next.has_value()) {
		mark({});
	}

	if (next.has_value() == _selected.has_value() && (not next.has_value() || next.value() == _selected.value())) {
		return;
	}

	if (_selected.has_value()) {
		_items[_selected.value()]->setStyleState(InteractiveStateFlagBits::eSelected, false);
		refresh(_selected.value());
	}

	_selected = next;

	if (_selected.has_value()) {
		_items[_selected.value()]->setStyleState(InteractiveStateFlagBits::eSelected, true);
		refresh(_selected.value());
	}
}

Opt<u32> uikit::SegmentGroup::selected() const noexcept {
	return _selected;
}

void uikit::SegmentGroup::mark(ref<const Vector<u32>> indices_) {
	for (auto index = 0u; index < _marks.size(); ++index) {
		const auto component = String {
			std::ranges::contains(indices_, index) ?
				UikitComponentNames::checkboxMixed :
				UikitComponentNames::checkboxGlyphOff
		};

		if (_marks[index]->component != component) {
			_marks[index]->component = component;
			_marks[index]->cascadeContextChange(true);
		}
	}
}

bool uikit::SegmentGroup::highlight(const StringView part_) {
	/* After a choice the old segment stays marked until the next poll. */
	auto found = false;
	for (auto index = 0u; index < _texts.size(); ++index) {
		const auto selected = _selected.has_value() && _selected.value() == index;
		found = _texts[index]->highlight(selected ? part_ : StringView {}) || found;
	}
	return found;
}

void uikit::SegmentGroup::setEnabled(const bool enabled_) {
	setStyleState(InteractiveStateFlagBits::eDisable, not enabled_);

	for (auto index = 0u; index < _items.size(); ++index) {
		_items[index]->setStyleState(InteractiveStateFlagBits::eDisable, not enabled_);
		refresh(index);
	}

	setHovered(None);
}

void uikit::SegmentGroup::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();

	if (const auto& parts = *children(); not parts.empty()) {
		parts.front()->onStyleStatesChanged();
	}
}

EventReply uikit::SegmentGroup::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (not isFocusable() || event_._button != ::hg::engine::input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	const auto hit = itemAt(math::vec2 { static_cast<f32>(event_._pointer.x), static_cast<f32>(event_._pointer.y) });
	if (not hit.has_value()) {
		return EventResponse::eUnhandled;
	}

	pick(hit.value());
	return EventReply::consumed();
}

EventReply uikit::SegmentGroup::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {
	setHovered(isFocusable() ? itemAt(math::vec2 { static_cast<f32>(event_._pointer.x), static_cast<f32>(event_._pointer.y) }) : None);
	return EventResponse::eUnhandled;
}

EventReply uikit::SegmentGroup::invokeOnMouseLeave(ref<const MouseMoveEvent> event_) {
	setHovered(None);
	return Stack::invokeOnMouseLeave(event_);
}

EventReply uikit::SegmentGroup::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (not isFocusable()) {
		return EventResponse::eUnhandled;
	}

	if (event_._key == ::hg::engine::input::key::left) {
		const auto last = static_cast<u32>(_items.size()) - 1u;
		pick(_selected.has_value() ? std::max(_selected.value(), 1u) - 1u : last);
		return EventReply::consumed();
	}

	if (event_._key == ::hg::engine::input::key::right) {
		pick(_selected.has_value() ? _selected.value() + 1u : 0u);
		return EventReply::consumed();
	}

	return EventResponse::eUnhandled;
}

Opt<u32> uikit::SegmentGroup::itemAt(const math::vec2 point_) const {
	return childIndexAt(_items, point_);
}

void uikit::SegmentGroup::pick(const u32 index_) {
	if (index_ >= _items.size() || (_selected.has_value() && _selected.value() == index_)) {
		return;
	}

	select(Some(u32 { index_ }));

	if (onChange) {
		onChange(index_);
	}
}

void uikit::SegmentGroup::refresh(const u32 index_) {
	// A plain stack does not forward state changes, so the item's surface and text restyle here.
	for (const auto& part : *_items[index_]->children()) {
		part->onStyleStatesChanged();
	}
	_marks[index_]->onStyleStatesChanged();
}

void uikit::SegmentGroup::setHovered(const Opt<u32> index_) {
	if (index_.has_value() == _hovered.has_value() && (not index_.has_value() || index_.value() == _hovered.value())) {
		return;
	}

	if (_hovered.has_value()) {
		_items[_hovered.value()]->setStyleState(InteractiveStateFlagBits::eHover, false);
		refresh(_hovered.value());
	}

	_hovered = index_;

	if (_hovered.has_value()) {
		_items[_hovered.value()]->setStyleState(InteractiveStateFlagBits::eHover, true);
		refresh(_hovered.value());
	}
}

void uikit::SegmentGroup::build(Vector<String> labels_, const u32 selected_) {
	set<attr::BoxLayout::widthGrow>(1.F);
	set<attr::BoxLayout::heightShrink>(0.F);
	addChild(makeStateSurface(UikitComponentNames::segment));

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::BoxLayout::heightGrow>(1.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->addChild(makeSpacer(UikitComponentNames::segmentPad));

	for (auto& label : labels_) {
		if (not _items.empty()) {
			row->addChild(makeSpacer(UikitComponentNames::segmentGap));
		}

		auto item = make_sptr<Stack>();
		item->set<attr::BoxLayout::widthGrow>(1.F);
		item->set<attr::BoxLayout::widthShrink>(1.F);
		item->set<attr::BoxLayout::heightGrow>(1.F);
		item->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });

		auto surface = make_sptr<Surface>();
		surface->component = String { UikitComponentNames::segmentItem };
		surface->stateHost = item.get();
		item->addChild(::hg::move(surface));

		auto text = make_sptr<Text>(ReflowClassList { UikitComponentNames::segmentText }, nullptr);
		text->setText(::hg::move(label));
		text->stateHost = item;
		text->set<attr::BoxLayout::widthGrow>(1.F);
		item->addChild(text);
		_texts.emplace_back(::hg::move(text));

		// a layer of its own, so the line sits at the bottom centre without moving the text
		auto foot = make_sptr<VerticalLayout>();
		foot->set<attr::BoxLayout::widthGrow>(1.F);
		foot->set<attr::BoxLayout::heightGrow>(1.F);
		foot->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
		foot->set<attr::FlexLayout::justify>(ReflowSpacing::eEnd);
		foot->set<attr::FlexLayout::colGap>(0.F);

		auto line = make_sptr<Surface>();
		line->component = String { UikitComponentNames::checkboxGlyphOff };
		line->stateHost = item.get();
		foot->addChild(line);
		item->addChild(::hg::move(foot));
		_marks.emplace_back(::hg::move(line));

		row->addChild(item);
		_items.emplace_back(::hg::move(item));
	}

	row->addChild(makeSpacer(UikitComponentNames::segmentPad));
	addChild(::hg::move(row));

	select(Some(u32 { selected_ }));
}

SharedPtr<uikit::SegmentGroup> uikit::makeSegmentGroup(Vector<String> labels_, const u32 selected_) {
	auto group = make_sptr<SegmentGroup>();
	group->build(::hg::move(labels_), selected_);
	return group;
}
