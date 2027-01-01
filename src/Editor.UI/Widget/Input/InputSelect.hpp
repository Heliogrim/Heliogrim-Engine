#pragma once

#include "../../Event/SelectMenuEvent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	struct InputSelectDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<String>>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::editor::ui {
	class InputSelect :
		public engine::reflow::Input<String>,
		public engine::reflow::uikit::Atom<InputSelectDataAttributes, void, void> {
	public:
		using this_type = InputSelect;
		using value_type = String;

	public:
		InputSelect(
			mref<SharedPtr<engine::reflow::uikit::Stack>> content_,
			mref<SharedPtr<engine::reflow::uikit::Text>> text_
		);

		~InputSelect() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	private:
		SharedPtr<engine::reflow::uikit::Text> _text;
		Opt<engine::reflow::PopupHandle> _menu;

	private:
		void openMenu();

		void closeMenu();

	public:
		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

		void reset() override;

		void settleEdit() override;

	public:
		bool highlightValue(const StringView part_) override;

		// An open list holds the focus in its popup
		[[nodiscard]] bool isInUse() const noexcept override;

	public:
		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

		[[nodiscard]] listen_handle_type onSelectMenu(listen_fn_type<engine::reflow::SelectMenuEvent> listenFn_);

		bool dropOnSelectMenu(listen_handle_type handle_);

		engine::reflow::EventResponse invokeOnSelectMenu(ref<const engine::reflow::SelectMenuEvent> event_) const;

		[[nodiscard]] bool isFocusable() const noexcept override;

		engine::reflow::EventReply invokeOnFocus(cref<engine::reflow::FocusEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseButtonDown(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::input::event::KeyboardEvent> event_) override;

	public:
		void updateValueAndValidity(bool propagate_, bool emit_) override;

		[[nodiscard]] input_type value() const noexcept override;
	};

	/**/

	[[nodiscard]] extern SharedPtr<InputSelect> makeInputSelect();
}
