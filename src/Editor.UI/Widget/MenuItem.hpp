#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	class Menu;
}

namespace hg::editor::ui {
	class MenuItem :
		public InheritMeta<MenuItem, engine::reflow::CompoundWidget> {
	public:
		using this_type = MenuItem;

	public:
		MenuItem();

		~MenuItem() override;

	public:
		[[nodiscard]] String getTag() const noexcept override;

	private:
		SharedPtr<Menu> _subMenu;
		Opt<engine::reflow::PopupHandle> _subMenuPopup;

	public:
		void setContent(mref<SharedPtr<Widget>> content_);

		void setSubMenu(mref<SharedPtr<Menu>> subMenu_);

	private:
		void showSubMenu();

		void hideSubMenu();

	public:
		engine::reflow::EventResponse invokeOnSelected(bool selected_);
	};

	/**/

	[[nodiscard]] extern SharedPtr<MenuItem> makeMenuItem();
}
