#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Service;
import Engine.Diagnostics;
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	class InputBindingProvider :
		public engine::reflow::CompoundWidget {
	public:
		using this_type = InputBindingProvider;

	public:
		InputBindingProvider();

		explicit InputBindingProvider(mref<SharedPtr<Widget>> content_);

		InputBindingProvider(
			Opt<ref<const service::InputBindingList>> bindings_,
			std::function<void(mref<engine::diag::Diagnostic>)> onError_,
			std::function<void(const StringView label_, const bool ok_, const StringView error_)> onDone_
		);

		~InputBindingProvider() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		String _input_binding_key;
		Opt<ref<const service::InputBindingList>> _input_bindings;
		std::function<void(mref<engine::diag::Diagnostic>)> _onError;
		std::function<void(const StringView label_, const bool ok_, const StringView error_)> _onDone;

	public:
		void setContent(mref<SharedPtr<Widget>> content_);

	public:
		engine::reflow::EventReply invokeOnBlur(cref<engine::reflow::FocusEvent> event_) override;

		engine::reflow::EventReply invokeOnFocus(cref<engine::reflow::FocusEvent> event_) override;

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::reflow::KeyboardEvent> event_) override;
	};
}
