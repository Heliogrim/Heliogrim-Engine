#pragma once

#include "../Widget/Menu.hpp"
#include "../Widget/MenuItem.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	class MenuBuilder;

	/**/

	struct MenuItemData {
		bool beforeSpacer : 1;
		bool afterSpacer : 1;
		bool destructive : 1;
		u16 precedence;

		String title;
		String shortcut;
		// Upper case, shown above the item.
		String heading;
		// An icon id of makeIcon, empty leaves the slot free.
		String icon;

		/**
		 * The action to invoke on menu item click event
		 * @details This callback action should return true to close and false to keep the menu open.
		 */
		std::function<bool()> action;

		/**/

		StableUnorderedMap<String, MenuItemData> subItems;
	};

	/**/

	struct MenuBuilderSubItem {
		constexpr MenuBuilderSubItem(ref<decltype(MenuItemData::subItems)::value_type> self_, ref<MenuBuilder> builder_) noexcept :
			_self(self_),
			_builder(builder_) {}

		MenuBuilderSubItem(ref<const MenuBuilderSubItem>) = delete;

		MenuBuilderSubItem(mref<MenuBuilderSubItem>) = delete;

	public:
		ref<decltype(MenuItemData::subItems)::value_type> _self;
		ref<MenuBuilder> _builder;

	public:
		ref<MenuBuilderSubItem> setTitle(StringView title_) &;

		ref<MenuBuilderSubItem> setShortcut(const StringView shortcut_) &;

		ref<MenuBuilderSubItem> setDestructive(const bool destructive_) &;

		ref<MenuBuilderSubItem> setIcon(const StringView icon_) &;

		/**
		 * Will store the callback action for the sub menu item to generate
		 *
		 * @see MenuItemData::action
		 */
		ref<MenuBuilderSubItem> setAction(mref<std::function<bool()>> action_) &;

		[[nodiscard]] MenuBuilderSubItem addSubItem(StringView itemId_);
	};

	struct MenuBuilderItem {
		constexpr MenuBuilderItem(StringView itemId_, ref<MenuBuilder> builder_) noexcept :
			_itemId(itemId_),
			_builder(builder_) {}

		MenuBuilderItem(ref<const MenuBuilderItem>) = delete;

		MenuBuilderItem(mref<MenuBuilderItem>) = delete;

	public:
		StringView _itemId;
		ref<MenuBuilder> _builder;

	public:
		ref<MenuBuilderItem> setPrecedence(u16 precedence_) &;

		ref<MenuBuilderItem> setTitle(StringView title_) &;

		ref<MenuBuilderItem> setShortcut(const StringView shortcut_) &;

		ref<MenuBuilderItem> setDestructive(const bool destructive_) &;

		ref<MenuBuilderItem> setIcon(const StringView icon_) &;

		/**
		 * Will store the callback action for the menu item to generate
		 *
		 * @see MenuItemData::action
		 */
		ref<MenuBuilderItem> setAction(mref<std::function<bool()>> action_) &;

		ref<MenuBuilderItem> setSpacer(bool before_, bool after_) &;

		ref<MenuBuilderItem> setHeading(const StringView heading_) &;

		[[nodiscard]] MenuBuilderSubItem addSubItem(StringView itemId_);
	};

	/**/

	class MenuBuilder {
	public:
		friend struct MenuBuilderItem;
		friend struct MenuBuilderSubItem;

	private:
		u16 _autoPrecedence = u16 { 1000uL };
		StableUnorderedMap<String, MenuItemData> _items;

	public:
		[[nodiscard]] MenuBuilderItem addItem(StringView itemId_);

		[[nodiscard]] MenuBuilderSubItem addSubItem(StringView parentItemId_, StringView itemId_);

	private:
		[[nodiscard]] SharedPtr<MenuItem> setupMenuItem(mref<SharedPtr<MenuItem>> item_, ref<const MenuItemData> data_) const;

	public:
		[[nodiscard]] bool empty() const noexcept {
			return _items.empty();
		}

		[[nodiscard]] SharedPtr<Menu> construct() const;
	};
}
