#pragma once

#include "DropdownField.hpp"
#include "InputChoice.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Bindable pick of one entry of a short list; the value is its index, past the end the field is empty.
	 */
	class InputDropdown :
		public InheritMeta<InputDropdown, InputChoice<u32, DropdownField>> {
	public:
		using this_type = InputDropdown;

	public:
		InputDropdown(SharedPtr<DropdownField> visual_, Vector<String> labels_);

		~InputDropdown() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	private:
		Vector<String> _labels;

		Opt<PopupHandle> _menu;
		// What the list opened on; another value or mixed state closes it
		u32 _openValue = 0u;
		bool _openMixed = false;

		std::function<PopupAnchor()> _listAnchor;

	public:
		/** Hangs the list from another box than the dropdown's own, at least as wide as that box. */
		void setListAnchor(std::function<PopupAnchor()> anchor_);

	private:
		void openMenu();

		void closeMenu();

		void choose(const u32 index_);

	public:
		void disable() override;

		void setReadOnly(const bool readOnly_) override;

		// Settle before a rebind, otherwise an open list picks into the new target
		void settleEdit() override;

	public:
		bool highlightValue(const StringView part_) override;

		// An open list holds the focus in its popup
		[[nodiscard]] bool isInUse() const noexcept override;

	public:
		void onStyleStatesChanged() override;

	public:
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

	protected:
		void present() override;
	};

	[[nodiscard]] extern SharedPtr<InputDropdown> makeInputDropdown(Vector<String> labels_);
}
