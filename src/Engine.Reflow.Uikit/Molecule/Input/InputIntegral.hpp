#pragma once

#include "TextEditInput.hpp"
#include "../../Atom/Atom.hpp"
#include "../../Atom/Text.hpp"
#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	enum class InputIntegralPrecision {
		eS64,
		eU64,
		eS32,
		eU32,
		eS16,
		eU16,
		eS8,
		eU8
	};

	struct InputIntegralDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::limits, engine::reflow::DataAttribute<math::vec2_t<::hg::s64>>>,
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::precision, engine::reflow::DataAttribute<
				InputIntegralPrecision>>,
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::step, engine::reflow::DataAttribute<::hg::s64>>,
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<::hg::s64>>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	class InputIntegral :
		public engine::reflow::Input<s64>,
		public engine::reflow::uikit::Atom<InputIntegralDataAttributes, void, void> {
	public:
		using this_type = InputIntegral;
		using value_type = s64;

	public:
		InputIntegral(
			mref<SharedPtr<engine::reflow::uikit::Stack>> content_,
			mref<SharedPtr<engine::reflow::uikit::Text>> text_
		);

		~InputIntegral() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	private:
		SharedPtr<engine::reflow::uikit::Text> _text;
		engine::reflow::TextEditModel _edit;

		bool _downBeforeFocus = false;
		bool _keepSelection = false;

	public:
		[[nodiscard]] SharedPtr<engine::reflow::uikit::Stack> getContent() const noexcept;

		[[nodiscard]] SharedPtr<engine::reflow::uikit::Text> valueText() const noexcept;

		[[nodiscard]] value_type value() const noexcept override;

		void setValue(value_type next_);

		// Replaces the buffer as if typed: dirty and validated, not committed (gallery and tests)
		void setEditText(const StringView text_);

		[[nodiscard]] ref<const engine::reflow::TextEditModel> edit() const noexcept;

	private:
		void onEdited();

		// Limits narrowed to the range of the precision
		[[nodiscard]] math::vec2_t<::hg::s64> bounds() const noexcept;

		// Nothing for text which is not a number as a whole, overflow included
		[[nodiscard]] Opt<::hg::s64> parse() const noexcept;

		[[nodiscard]] String format(const ::hg::s64 value_) const;

	public:
		void updateValueAndValidity(bool propagate_, bool emit_) override;

	public:
		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::reflow::KeyboardEvent> event_) override;

		engine::reflow::EventReply invokeOnTextInput(ref<const engine::reflow::TextInputEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseButtonDown(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseButtonUp(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnFocus(cref<engine::reflow::FocusEvent> event_) override;

		engine::reflow::EventReply invokeOnBlur(cref<engine::reflow::FocusEvent> event_) override;

	public:
		void onAttachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) override;

		void onDetachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) override;
	};

	/**/

	[[nodiscard]] extern SharedPtr<InputIntegral> makeInputIntegral(const StringView unit_ = {});
}
