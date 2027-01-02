#pragma once

#include "TextEditInput.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Atom.hpp"
#include "../../Atom/Text.hpp"
#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct InputTextDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::limits, engine::reflow::DataAttribute<math::vec2_t<
				String::size_type>>>,
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<String>>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	class InputText :
		public InheritMeta<InputText, engine::reflow::Input<String>>,
		public engine::reflow::uikit::Atom<InputTextDataAttributes, void, void> {
	private:
		friend struct TextEditSteps;

	public:
		using this_type = InputText;
		using value_type = String;

	public:
		InputText(
			mref<SharedPtr<engine::reflow::uikit::Stack>> content_,
			mref<SharedPtr<engine::reflow::uikit::Text>> text_,
			const StringView textKey_
		);

		~InputText() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

		void onStyleStatesChanged() override;

	private:
		SharedPtr<engine::reflow::uikit::Text> _text;
		engine::reflow::TextEditModel _edit;

		bool _downBeforeFocus = false;
		bool _keepSelection = false;

		// The value text's own component, which it takes back after mixed
		StringView _textKey;

		// Only drawn, never part of the edit or the value
		String _placeholder;

	public:
		// A reason to refuse the text, empty if it is fine. While set, the shown text typed again is no edit.
		// It only judges the text: it must not move the focus or end the edit
		std::function<String(StringView text_)> check;

	public:
		[[nodiscard]] SharedPtr<engine::reflow::uikit::Stack> getContent() const noexcept;

		[[nodiscard]] SharedPtr<engine::reflow::uikit::Text> valueText() const noexcept;

		[[nodiscard]] value_type value() const noexcept override;

		void setValue(StringView next_);

		// Keeps typed text; setValue does not change the mixed state
		void setMixed(const bool mixed_);

		// Shown while the text is empty
		void setPlaceholder(String placeholder_);

		[[nodiscard]] ref<const engine::reflow::TextEditModel> edit() const noexcept;

		[[nodiscard]] bool isEditing() const noexcept override;

	public:
		bool highlightValue(const StringView part_) override;

	public:
		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

	public:
		void reset() override;

		void updateValueAndValidity(bool propagate_, bool emit_) override;

	public:
		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::reflow::KeyboardEvent> event_) override;

		engine::reflow::EventReply invokeOnTextInput(ref<const engine::reflow::TextInputEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseButtonDown(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseButtonUp(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnFocus(cref<engine::reflow::FocusEvent> event_) override;

		engine::reflow::EventReply invokeOnBlur(cref<engine::reflow::FocusEvent> event_) override;

		void settleEdit() override;

	protected:
		// Every edit of the user ends up here
		virtual void onEdited();

	private:
		// The text the edit model holds while pristine: empty while mixed
		[[nodiscard]] String shownText() const;

		// Why the text cannot be committed, empty if it can: the length limits, then check
		[[nodiscard]] String refusalOf(const StringView text_) const;

		// What shows instead of an empty text: the mixed word, else the placeholder
		[[nodiscard]] StringView emptyText() const noexcept;

		void showEdit(const bool focused_);
	};

	/**/

	// valueComponent_ is kept as a view and must be a UikitComponentNames constant: the style cascade skips owned names
	[[nodiscard]] extern SharedPtr<InputText> makeInputText(const StringView valueComponent_ = UikitComponentNames::fieldText); // fieldMonoText for paths, keys, GUIDs
}
