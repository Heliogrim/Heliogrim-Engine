#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	class VerticalLayout;
	class Stack;
	class Text;
}

namespace hg::editor::ui {
	class MenuItem;
	class MenuSpacer;
}

namespace hg::editor::ui {
	class Menu :
		public engine::reflow::CompoundWidget {
	public:
		using this_type = Menu;

	public:
		Menu(
			mref<SharedPtr<engine::reflow::uikit::Stack>> content_,
			mref<SharedPtr<engine::reflow::uikit::VerticalLayout>> layout_
		);

		~Menu() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::input::event::KeyboardEvent> event_) override;

	private:
		Opt<ref<MenuItem>> _selected;
		SharedPtr<engine::reflow::uikit::VerticalLayout> _layout;
		// The row that opened this menu as its submenu.
		WeakPtr<MenuItem> _openedBy;

	private:
		[[nodiscard]] Vector<SharedPtr<MenuItem>> rows() const;

		// Moves the highlight by key, unlike a hover it opens no submenu.
		void highlight(ref<MenuItem> row_);

	public:
		void highlightFirst();

		void clearHighlight();

		void setOpenedBy(mref<WeakPtr<MenuItem>> item_);

		void changeSelection(mref<Opt<ref<MenuItem>>> next_);

		void addMenuItem(mref<SharedPtr<MenuItem>> menuItem_);

		void addMenuSpacer(mref<SharedPtr<MenuSpacer>> menuSpacer_);

		// Not a row, keys and mouse skip it.
		void addMenuHeading(mref<SharedPtr<engine::reflow::uikit::Text>> heading_);
	};

	/**/

	[[nodiscard]] extern SharedPtr<Menu> makeMenu();
}
