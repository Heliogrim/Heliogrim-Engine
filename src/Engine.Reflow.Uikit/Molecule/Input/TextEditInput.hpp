#pragma once

#include "../../Atom/Text.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Clipboard seam: production wraps Platform::get() (no-op when absent), tests pass a fake.
	 */
	class TextClipboard {
	public:
		virtual ~TextClipboard() = default;

	public:
		[[nodiscard]] virtual String get() const = 0;

		virtual void set(const StringView utf8_) = 0;
	};

	/**/

	[[nodiscard]] extern ref<TextClipboard> platformTextClipboard() noexcept;

	/**
	 * Runs a key through the model and the clipboard. Cut and paste report eEdited or eSwallowed; eCancel stays unhandled.
	 */
	[[nodiscard]] extern std::pair<engine::reflow::EventReply, engine::reflow::TextEditKeyAction> routeTextEditKey(
		ref<engine::reflow::TextEditModel> model_,
		ref<const engine::reflow::KeyboardEvent> event_,
		ref<TextClipboard> clipboard_
	);

	/**
	 * Shows the model in the text, with composition and, while focused, caret and selection.
	 */
	extern void showTextEdit(ref<const engine::reflow::TextEditModel> model_, ref<Text> text_, const bool focused_);
}
