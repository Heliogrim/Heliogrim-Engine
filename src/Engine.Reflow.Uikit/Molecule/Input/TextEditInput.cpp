#include "TextEditInput.hpp"

#include "TextEditInternal.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Platform;
import Engine.Reflow;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	class PlatformTextClipboard final :
		public TextClipboard {
	public:
		[[nodiscard]] String get() const override {
			const auto platform = engine::Platform::get();
			return platform != None ? platform.value().clipboardText() : String {};
		}

		void set(const StringView utf8_) override {
			if (auto platform = engine::Platform::get(); platform != None) {
				platform.value().setClipboardText(utf8_);
			}
		}
	};
}

ref<TextClipboard> uikit::platformTextClipboard() noexcept {
	static PlatformTextClipboard clipboard {};
	return clipboard;
}

std::pair<EventReply, TextEditKeyAction> uikit::routeTextEditKey(
	ref<TextEditModel> model_,
	ref<const KeyboardEvent> event_,
	ref<TextClipboard> clipboard_,
	const bool readOnly_
) {
	// The model edits as it reads the key, so a read-only field tries the key on a copy first
	if (readOnly_) {
		auto probe = model_;
		const auto would = applyTextEditKey(probe, event_);
		if (would == TextEditKeyAction::eEdited || would == TextEditKeyAction::eCut || would == TextEditKeyAction::ePaste) {
			return { EventResponse::eConsumed, TextEditKeyAction::eSwallowed };
		}
	}

	const auto composing = not model_.composition().empty();
	auto action = applyTextEditKey(model_, event_);

	// Escape and the ctrl chords (undo, redo, select-all, paste, ...) would leave the composition at a stale caret
	const auto moves = action == TextEditKeyAction::eCancel ||
		((event_._modifier & input::mod::ctrl) != 0u && action != TextEditKeyAction::eCopy);
	if (composing && action != TextEditKeyAction::eUnhandled && moves) {
		endTextComposition(model_);

		// Escape takes one layer per press, the composition is the innermost one
		if (action == TextEditKeyAction::eCancel) {
			return { EventResponse::eConsumed, TextEditKeyAction::eSwallowed };
		}
	}

	if (action == TextEditKeyAction::eUnhandled) {
		return { EventResponse::eUnhandled, action };
	}

	if (action == TextEditKeyAction::eCopy) {
		if (model_.hasSelection()) {
			clipboard_.set(model_.selectedText());
		}

	} else if (action == TextEditKeyAction::eCut) {
		action = TextEditKeyAction::eSwallowed;
		if (model_.hasSelection()) {
			clipboard_.set(model_.selectedText());
			model_.erase(TextEditMove::eCharLeft);
			action = TextEditKeyAction::eEdited;
		}

	} else if (action == TextEditKeyAction::ePaste) {
		action = model_.insert(clipboard_.get()) ? TextEditKeyAction::eEdited : TextEditKeyAction::eSwallowed;
	}

	return { EventResponse::eConsumed, action };
}

sptr<Widget> uikit::textEditEscapeTarget(ref<const sptr<Widget>> field_) {
	const sptr<Widget> scope = nearestScope(field_);
	for (auto target = field_; target != nullptr; target = target->parent()) {
		if (target->getMetaClass()->is<TextEditEscapeStop>()) {
			return target;
		}

		if (scope != nullptr && target->parent() == scope) {
			return target != field_ ? target : scope;
		}
	}

	return field_->root();
}

void uikit::showTextEdit(
	ref<const TextEditModel> model_,
	ref<Text> text_,
	const bool focused_,
	const StringView emptyText_
) {

	// One setText per call: a second one would keep the text pending forever
	auto shown = model_.displayText();
	text_.setText(shown.empty() && not emptyText_.empty() ? String { emptyText_ } : ::hg::move(shown));

	// The caret follows the composition; its selection is replaced on commit, so none is shown meanwhile
	auto marks = model_.marks();
	if (const auto composing = model_.composition().size(); composing != 0uz) {
		marks.caret += composing;
		marks.anchor = marks.caret;
	}
	text_.setEditMarks(focused_ ? Opt<TextEditMarks> { marks } : Opt<TextEditMarks> {});

	// One line box, so an empty field keeps its caret where a filled one has it
	const auto& style = text_.getStyleAttributes();
	const auto& padding = text_.getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
	const auto lineBox = style.valueOf<attr::TextStyle::fontSize>() * style.valueOf<attr::TextStyle::lineHeight>()
		+ padding.y + padding.w;

	::hg::discard = text_.getLayoutAttributes().update<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, lineBox });
}
