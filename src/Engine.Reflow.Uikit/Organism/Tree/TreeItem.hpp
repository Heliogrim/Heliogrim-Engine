#pragma once

#include <Engine.Reflow.Uikit/Exp/Button.hpp>

namespace hg::engine::reflow {
	class TreeItem :
		public uikit::Button {
	public:
		using this_type = TreeItem;

	public:
		TreeItem();

		~TreeItem() override;

	public:
		/** Off for a row which neither a click nor Tab focuses. */
		bool takesFocus = true;

	private:
		u32 _level;
		bool _selected;

	public:
		[[nodiscard]] u32 getLevel() const noexcept;

		void setLevel(u32 level_);

		[[nodiscard]] bool isSelected() const noexcept;

		void setSelected(bool selected_);

		[[nodiscard]] bool isFocusable() const noexcept override;

	private:
		sptr<void> _treeDataItem;

	public:
		[[nodiscard]] sptr<void> getTreeDataItem() const noexcept;

		void setTreeDataItem(cref<sptr<void>> dataItem_);
	};
}