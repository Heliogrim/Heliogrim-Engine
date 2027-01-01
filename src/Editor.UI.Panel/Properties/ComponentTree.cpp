#include "ComponentTree.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>
#include <Editor.UI/Widget/EditorIcon.hpp>

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	using Names = EditorUiComponentNames;

	[[nodiscard]] bool containsIgnoringCase(ref<const String> text_, ref<const String> part_);

	[[nodiscard]] ptr<const ComponentTreeItem> parentOf(
		ref<const Vector<ComponentTreeItem>> items_,
		ref<const ComponentTreeItem> item_
	);

	/* The first hit below `parent_`, or of all, in the order of the unfolded rows. */
	[[nodiscard]] ptr<const ComponentTreeItem> firstHit(
		ref<const Vector<ComponentTreeItem>> items_,
		ptr<const ComponentTreeItem> parent_
	);
}

ComponentTree::ComponentTree() = default;

ComponentTree::~ComponentTree() = default;

void ComponentTree::setItems(Vector<ComponentTreeItem> items_, ref<const engine::acs::ComponentKey> shown_) {
	const auto first = not std::exchange(_hasItems, true);
	auto highlight = first ? SomeVal<ComponentTreeItem>(ComponentTreeItem { .key = shown_ }) : _tree->cursor();

	_items = ::hg::move(items_);

	/* A chain of parents which never ends would hide its items, so it is cut to make a root. */
	for (auto& item : _items) {
		auto node = parentOf(_items, item);
		for (auto steps = 0uz; node != nullptr && steps < _items.size(); ++steps) {
			node = parentOf(_items, *node);
		}
		if (node != nullptr) { item.parent = engine::acs::invalidSerial; }
	}

	/* With a filter, open the way to hits which are new. */
	show(first || not _filter.empty(), ::hg::move(highlight));
}

EventReply ComponentTree::invokeOnPreviewMouseButtonDown(ref<const MouseEvent>) {
	// A press on a row would blur the field
	return EventReply::unhandled().withFocus(_search);
}

EventReply ComponentTree::invokeOnPreviewKeyDown(ref<const KeyboardEvent> event_) {

	namespace key = ::hg::engine::input::key;

	// The keys of an open composition belong to the field
	if (not _search->edit().composition().empty()) {
		return EventReply::unhandled();
	}

	if (event_._key == key::up || event_._key == key::down) {
		if (_tree->cursor()) {
			::hg::discard = _tree->invokeOnKeyDown(event_);

		} else if (not _tree->_linearizedData.empty()) {
			_tree->setCursor(_tree->_linearizedData.front());
		}
		return EventResponse::eConsumed;
	}

	if (event_._key == key::enter) {
		if (const auto cursor = _tree->cursor()) {
			pick(cursor->key);
		}
		return EventResponse::eConsumed;
	}

	if (event_._key == key::escape && _search->edit().text().empty()) {
		if (const auto close = onClose) {
			close();
		}
		return EventResponse::eConsumed;
	}

	return EventReply::unhandled();
}

void ComponentTree::build() {

	auto content = make_sptr<uikit::Stack>(ReflowClassList { Names::componentTreeContent });
	_column = make_sptr<uikit::VerticalLayout>();
	_column->set<attr::BoxLayout::widthGrow>(1.F);
	_column->set<attr::BoxLayout::heightGrow>(1.F);
	_column->set<attr::FlexLayout::rowGap>(0.F);
	content->addChild(_column);

	_search = uikit::makeSearchField(
		"Search",
		makeIcon("header.search"sv, uikit::UikitComponentNames::searchIcon, *this)
	);
	_search->onSearch = [this](const StringView text_) {
		_filter.assign(text_);
		show(true, _tree->cursor());
		/* The rows changed under the reader, so scroll to the highlight also when it stayed. */
		if (const auto cursor = _tree->cursor()) {
			_tree->setCursor(*cursor);
		}
	};

	_tree = make_sptr<tree_type>();
	_tree->set<attr::BoxLayout::widthGrow>(1.F);
	_tree->set<attr::BoxLayout::heightGrow>(1.F);
	_tree->rowsTakeFocus = false;
	_tree->_resolveChildren = [this](ref<const ComponentTreeItem> item_, ref<Vector<ComponentTreeItem>> children_) {
		for (const auto& child : _visible) {
			if (child.parent == item_.key.serial) {
				children_.emplace_back(child);
			}
		}
	};
	_tree->_generateFromData = [this](ref<const ComponentTreeItem> item_) { return makeRowContent(item_); };
	_tree->onActivate = [this](ref<const ComponentTreeItem> item_) { pick(item_.key); };

	/* Mounted before the first items, a new popup puts the focus on it. */
	_column->addChild(_search);

	_gap = uikit::makeSpacer(Names::componentTreeGap);

	auto empty = make_sptr<uikit::Text>(ReflowClassList { Names::componentTreeEmpty }, nullptr);
	empty->setText("No component matches.");
	_empty = ::hg::move(empty);

	auto surface = uikit::makeStateSurface(Names::popover);
	surface->set<attr::BoxLayout::widthGrow>(1.F);
	surface->set<attr::BoxLayout::heightGrow>(1.F);

	auto frame = make_sptr<uikit::Stack>(ReflowClassList { Names::componentTree });
	frame->set<attr::BoxLayout::widthGrow>(1.F);
	frame->set<attr::BoxLayout::heightGrow>(1.F);
	frame->addChild(::hg::move(surface));
	frame->addChild(::hg::move(content));
	addChild(::hg::move(frame));
}

void ComponentTree::show(const bool expand_, Opt<ComponentTreeItem> highlight_) {

	/* Every hit keeps its ancestors. */
	auto shown = Vector<u8>(_items.size(), 0u);
	for (auto& item : _items) {
		item.hit = containsIgnoringCase(item.label, _filter);
		if (not item.hit) {
			continue;
		}

		for (auto node = ptr<const ComponentTreeItem> { &item }; node != nullptr; node = parentOf(_items, *node)) {
			auto& mark = shown[static_cast<std::size_t>(node - _items.data())];
			if (mark != 0u) {
				break;
			}

			mark = 1u;
		}
	}

	_visible.clear();
	auto roots = Vector<ComponentTreeItem> {};
	for (auto idx = 0uz; idx < _items.size(); ++idx) {
		if (shown[idx] == 0u) {
			continue;
		}

		_visible.emplace_back(_items[idx]);
		if (parentOf(_items, _items[idx]) == nullptr) {
			roots.emplace_back(_items[idx]);
		}
	}

	auto body = roots.empty() ? _empty : sptr<Widget> { _tree };
	_column->clearChildren();
	_column->addChild(_search);
	_column->addChild(_gap);
	_column->addChild(::hg::move(body));

	_tree->setTreeViewSource(roots);
	if (expand_) {
		_tree->expandAll();
	}

	/* With a filter, the highlight is always a hit. The rows are not yet unfolded here, so search the items. */
	if (not _filter.empty()) {
		const auto kept = highlight_ ? std::ranges::find(_visible, *highlight_) : _visible.end();
		if (kept == _visible.end() || not kept->hit) {
			const auto hit = firstHit(_visible, nullptr);
			if (hit != nullptr) { highlight_ = SomeVal<ComponentTreeItem>(*hit); }
		}
	}

	/* Setting the cursor scrolls to it, so leave it where it is. */
	const auto current = _tree->cursor();
	if (highlight_ && (not current || *current != *highlight_)) { _tree->setCursor(*highlight_); }
}

void ComponentTree::pick(const engine::acs::ComponentKey key_) {
	if (const auto picked = onPick) {
		picked(key_);
	}
}

sptr<Widget> ComponentTree::makeRowContent(ref<const ComponentTreeItem> item_) {

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	/* The highlight spans the row, so the content keeps clear of its ends. */
	row->addChild(uikit::makeSpacer(Names::componentTreeRowPad));

	/* One slot of indent per ancestor. */
	for (auto node = parentOf(_visible, item_); node != nullptr; node = parentOf(_visible, *node)) {
		row->addChild(uikit::makeSpacer(Names::foldChevronSlot));
	}

	auto slot = make_sptr<uikit::Stack>(ReflowClassList { Names::foldChevronSlot });
	const auto parents = std::ranges::any_of(
		_visible,
		[serial = item_.key.serial](ref<const ComponentTreeItem> child_) { return child_.parent == serial; }
	);
	if (parents) {
		const bool open = _tree->isOpen(item_);
		if (not open) {
			slot->getStaticClassList() = ReflowClassList { Names::foldChevronSlotClosed };
		}
		auto glyph = make_sptr<uikit::Text>(ReflowClassList { Names::componentTreeChevron }, nullptr);
		glyph->setText(open ? "\u25BE" : "\u203A");

		auto chevron = make_sptr<uikit::ActionButton>();
		chevron->takesFocus = false;
		chevron->set<attr::BoxLayout::widthShrink>(0.F);
		chevron->onClick = [this, item = item_] {
			_tree->toggle(item);
		};
		chevron->addChild(::hg::move(glyph));
		slot->addChild(::hg::move(chevron));
	}
	row->addChild(::hg::move(slot));
	row->addChild(uikit::makeSpacer(Names::foldGap));

	auto label = make_sptr<uikit::Text>(
		ReflowClassList { item_.hit ? Names::componentTreeLabel : Names::componentTreeDim },
		nullptr
	);
	label->setText(item_.label);
	label->set<attr::BoxLayout::widthGrow>(1.F);
	label->set<attr::BoxLayout::widthShrink>(1.F);
	row->addChild(::hg::move(label));
	row->addChild(uikit::makeSpacer(Names::componentTreeRowPad));

	return row;
}

SharedPtr<ComponentTree> editor::ui::makeComponentTree() {
	auto tree = make_sptr<ComponentTree>();
	tree->build();
	return tree;
}

/**/

namespace {
	bool containsIgnoringCase(ref<const String> text_, ref<const String> part_) {
		// shortcut: folds ASCII only, component names are not localised
		const auto lower = [](const char chr_) { return std::tolower(static_cast<unsigned char>(chr_)); };
		return part_.empty() || not std::ranges::search(text_, part_, {}, lower, lower).empty();
	}

	ptr<const ComponentTreeItem> parentOf(
		ref<const Vector<ComponentTreeItem>> items_,
		ref<const ComponentTreeItem> item_
	) {
		const auto parent = ::hg::FindIf(
			items_,
			[serial = item_.parent](ref<const ComponentTreeItem> node_) { return node_.key.serial == serial; }
		);
		return parent != items_.end() ? &*parent : nullptr;
	}

	ptr<const ComponentTreeItem> firstHit(
		ref<const Vector<ComponentTreeItem>> items_,
		ptr<const ComponentTreeItem> parent_
	) {
		for (const auto& item : items_) {
			const auto below = parent_ != nullptr ?
				item.parent == parent_->key.serial :
				parentOf(items_, item) == nullptr;
			if (not below) { continue; }

			if (item.hit) { return &item; }

			if (const auto hit = firstHit(items_, &item)) { return hit; }
		}
		return nullptr;
	}
}
