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

	[[nodiscard]] extern ref<TextClipboard> platformTextClipboard() noexcept;

	/**
	 * Runs a key through the model and the clipboard. Cut and paste report eEdited or eSwallowed; eCancel is consumed, or eSwallowed if it ended a composition.
	 * A key which would change a read-only model is eSwallowed.
	 */
	[[nodiscard]] extern std::pair<engine::reflow::EventReply, engine::reflow::TextEditKeyAction> routeTextEditKey(
		ref<engine::reflow::TextEditModel> model_,
		ref<const engine::reflow::KeyboardEvent> event_,
		ref<TextClipboard> clipboard_,
		const bool readOnly_ = false
	);

	/**
	 * Marks a widget which a pristine Escape in a field below it focuses, so its key handlers stay on the path.
	 * List it as a further InheritMeta base; the lookup goes through the meta class.
	 */
	struct TextEditEscapeStop {};

	/** A scrub counts from where its speed last changed. */
	struct ScrubAnchor {
		// Unrounded, so whole number fields do not drift
		f64 from = 0.;
		f32 fromDx = 0.F;
		f32 lastDx = 0.F;
		bool fine = false;
	};

	/**
	 * Where a pristine Escape moves focus: the nearest `TextEditEscapeStop` or content of a focus scope, whichever comes first.
	 * Falls back to the scope if the field is its content, and to the root if neither exists.
	 */
	[[nodiscard]] extern sptr<engine::reflow::Widget> textEditEscapeTarget(ref<const sptr<engine::reflow::Widget>> field_);

	/**
	 * Shows the model in the text, with composition and, while focused, caret and selection.
	 * emptyText_ is shown, never entered, when there is nothing else to show.
	 */
	extern void showTextEdit(
		ref<const engine::reflow::TextEditModel> model_,
		ref<Text> text_,
		const bool focused_,
		const StringView emptyText_ = {}
	);
}
