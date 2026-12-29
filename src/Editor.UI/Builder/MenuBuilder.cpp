#include "MenuBuilder.hpp"

#include <Editor.UI/EditorUiComponentNames.hpp>
#include <Widget/EditorIcon.hpp>
#include <Widget/MenuSpacer.hpp>

import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

ref<MenuBuilderSubItem> MenuBuilderSubItem::setTitle(StringView title_) & {
	_self.second.title = ::hg::move(title_);
	return *this;
}

ref<MenuBuilderSubItem> MenuBuilderSubItem::setShortcut(const StringView shortcut_) & {
	_self.second.shortcut = String { shortcut_ };
	return *this;
}

ref<MenuBuilderSubItem> MenuBuilderSubItem::setDestructive(const bool destructive_) & {
	_self.second.destructive = destructive_;
	return *this;
}

ref<MenuBuilderSubItem> MenuBuilderSubItem::setIcon(const StringView icon_) & {
	_self.second.icon = String { icon_ };
	return *this;
}

ref<MenuBuilderSubItem> MenuBuilderSubItem::setAction(mref<std::function<bool()>> action_) & {
	_self.second.action = ::hg::move(action_);
	return *this;
}

MenuBuilderSubItem MenuBuilderSubItem::addSubItem(StringView itemId_) {
	auto key = String { itemId_ };
	::hg::assertrt(not _self.second.subItems.contains(key));

	auto result = _self.second.subItems.insert_or_assign(::hg::move(key), MenuItemData {});
	::hg::assertrt(result.second);

	return MenuBuilderSubItem {
		*result.first,
		_builder
	};
}

ref<MenuBuilderItem> MenuBuilderItem::setPrecedence(u16 precedence_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	iter->second.precedence = ::hg::move(precedence_);
	return *this;
}

ref<MenuBuilderItem> MenuBuilderItem::setTitle(StringView title_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	iter->second.title = ::hg::move(title_);
	return *this;
}

ref<MenuBuilderItem> MenuBuilderItem::setShortcut(const StringView shortcut_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	iter->second.shortcut = String { shortcut_ };
	return *this;
}

ref<MenuBuilderItem> MenuBuilderItem::setDestructive(const bool destructive_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	iter->second.destructive = destructive_;
	return *this;
}

ref<MenuBuilderItem> MenuBuilderItem::setIcon(const StringView icon_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	iter->second.icon = String { icon_ };
	return *this;
}

ref<MenuBuilderItem> MenuBuilderItem::setAction(mref<std::function<bool()>> action_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	iter->second.action = ::hg::move(action_);
	return *this;
}

ref<MenuBuilderItem> MenuBuilderItem::setSpacer(const bool before_, const bool after_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	iter->second.beforeSpacer = before_;
	iter->second.afterSpacer = after_;

	return *this;
}

ref<MenuBuilderItem> MenuBuilderItem::setHeading(const StringView heading_) & {
	const auto key = String { _itemId };
	const auto iter = _builder._items.find(key);

	auto heading = String { heading_ };
	::hg::TransformTo(
		heading,
		heading.begin(),
		[](const char c_) { return static_cast<char>(c_ >= 'a' && c_ <= 'z' ? c_ - 'a' + 'A' : c_); }
	);

	iter->second.heading = ::hg::move(heading);
	return *this;
}

MenuBuilderSubItem MenuBuilderItem::addSubItem(const StringView itemId_) {
	return _builder.addSubItem(_itemId, itemId_);
}

MenuBuilderItem MenuBuilder::addItem(StringView itemId_) {

	auto key = String { itemId_ };
	::hg::assertrt(not _items.contains(key));

	const auto result = _items.insert_or_assign(::hg::move(key), MenuItemData { .precedence = (_autoPrecedence += 100uL) });
	::hg::assertrt(result.second);

	return MenuBuilderItem {
		// Note: We take a string view of key in the items, cause we store them in a stable open-address table. `itemId_` may be volatile.
		StringView { result.first->first },
		*this
	};
}

MenuBuilderSubItem MenuBuilder::addSubItem(StringView parentItemId_, StringView itemId_) {

	const auto primaryKey = String { parentItemId_ };
	auto iter = _items.find(primaryKey);
	::hg::assertrt(iter != _items.end());

	auto key = String { itemId_ };
	::hg::assertrt(not iter->second.subItems.contains(key));

	auto result = iter->second.subItems.insert_or_assign(::hg::move(key), MenuItemData {});
	::hg::assertrt(result.second);

	return MenuBuilderSubItem {
		*result.first,
		*this
	};
}

SharedPtr<MenuItem> MenuBuilder::setupMenuItem(mref<SharedPtr<MenuItem>> item_, ref<const MenuItemData> data_) const {

	auto text = make_sptr<uikit::Text>(
		ReflowClassList { data_.destructive ? "[MenuItem] > title-danger"sv : "[MenuItem] > title"sv },
		nullptr
	);
	text->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
	if (not data_.title.empty()) {
		text->setText(data_.title);
	}

	// The slot stays without an icon, so titles stay aligned.
	auto slot = make_sptr<uikit::Stack>(ReflowClassList { EditorUiComponentNames::menuIconSlot });
	if (not data_.icon.empty()) {
		const auto component = data_.destructive ? EditorUiComponentNames::menuIconDanger
			: EditorUiComponentNames::menuIcon;
		slot->addChild(makeIcon(data_.icon, component, *item_));
	}

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->addChild(uikit::makeSpacer(EditorUiComponentNames::menuRowPad));
	row->addChild(::hg::move(slot));
	row->addChild(uikit::makeSpacer(EditorUiComponentNames::menuRowGap));
	row->addChild(::hg::move(text));

	// A row with sub items has the arrow in place of the key text.
	const auto trailing = data_.subItems.empty() ? data_.shortcut : String { "\u203A" };
	if (not trailing.empty()) {
		auto shortcut = make_sptr<uikit::Text>(ReflowClassList { "[MenuItem] > shortcut"sv }, nullptr);
		shortcut->setText(trailing);
		row->addChild(uikit::makeSpacer(EditorUiComponentNames::menuRowGap));
		row->addChild(::hg::move(shortcut));
	}
	row->addChild(uikit::makeSpacer(EditorUiComponentNames::menuRowPad));

	auto content = uikit::makeButton(uikit::ButtonCreateOptions { .component = EditorUiComponentNames::menuItem, .children = ::hg::move(row) });
	content->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);

	if (data_.action != nullptr) {
		item_->onClick(
			[self = item_.get(), action = data_.action]([[maybe_unused]] const auto& event_) {
				// A picked item closes the popup chain it sits in; the owner's onClosed resets its handle.
				if (action() && not WindowManager::get()->closePopupOf(self->shared_from_this())) {
					self->blur();
				}
				return EventResponse::eHandled;
			}
		);
	}

	item_->setContent(::hg::move(content));

	/**/

	if (not data_.subItems.empty()) {

		auto menu = makeMenu();
		for (const auto& [key, value] : data_.subItems) {
			menu->addMenuItem(
				setupMenuItem(
					makeMenuItem(),
					value
				)
			);
		}

		item_->setSubMenu(::hg::move(menu));
	}

	/**/

	return item_;
}

SharedPtr<editor::ui::Menu> MenuBuilder::construct() const {

	auto menu = makeMenu();

	/**/

	auto sorted = Vector<nmpt<const MenuItemData>> {};
	for (const auto& [key, value] : _items) {
		const auto insertPoint = std::ranges::lower_bound(
			sorted,
			value.precedence,
			std::less<u16> {},
			[](const auto& item_) { return item_->precedence; }
		);
		sorted.insert(insertPoint, std::addressof(value));
	}

	for (const auto& item : sorted) {

		if (item->beforeSpacer) {
			menu->addMenuSpacer(makeMenuSpacer());
		}

		if (not item->heading.empty()) {
			auto heading = make_sptr<uikit::Text>(ReflowClassList { "[Menu] > heading"sv }, nullptr);
			heading->setText(item->heading);
			menu->addMenuHeading(::hg::move(heading));
		}

		menu->addMenuItem(
			setupMenuItem(
				makeMenuItem(),
				*item
			)
		);

		if (item->afterSpacer) {
			menu->addMenuSpacer(makeMenuSpacer());
		}
	}

	/**/

	return menu;
}
