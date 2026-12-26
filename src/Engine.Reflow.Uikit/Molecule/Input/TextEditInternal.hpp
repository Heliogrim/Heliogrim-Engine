#pragma once

// Excluded from the module interface; include from .cpp files of this bundle only

#include <Engine.Reflow.Attributes/Data/Base/InputDataAttributes.hpp>

#include "TextEditInput.hpp"
#include "../Layout/Stack.hpp"

namespace hg::engine::reflow::uikit {
	/** Empty parses as zero; a leading plus is accepted although from_chars takes none. */
	template <class Type_>
	[[nodiscard]] Opt<Type_> parseNumber(StringView text_) noexcept {

		if (text_.empty()) {
			return Some(Type_ {});
		}

		if (text_.starts_with('+') && not text_.starts_with("+-")) {
			text_.remove_prefix(1uz);
		}

		auto result = Type_ {};
		const auto [end, error] = std::from_chars(text_.data(), text_.data() + text_.size(), result);
		if (error != std::errc {} || end != text_.data() + text_.size()) {
			return None;
		}

		return Some(result);
	}

	/*
	 * The click which focuses a field keeps its select-all; later presses place the caret.
	 * The router may deliver that click before or after the focus, hence the two flags.
	 */
	extern void focusTextClick(ref<bool> downBeforeFocus_, ref<bool> keepSelection_, const bool pressed_) noexcept;

	[[nodiscard]] extern engine::reflow::EventReply pressTextClick(
		ref<bool> downBeforeFocus_,
		ref<bool> keepSelection_,
		const bool focused_,
		ref<engine::reflow::TextEditModel> model_,
		ref<Text> text_,
		ref<const engine::reflow::MouseEvent> event_,
		const StringView emptyText_ = {}
	);

	extern void releaseTextClick(ref<bool> downBeforeFocus_, ref<bool> keepSelection_) noexcept;

	/**/

	/**
	 * Drops an open composition, in the model and on the platform.
	 */
	extern void endTextComposition(ref<engine::reflow::TextEditModel> model_);

	/**
	 * On an Enter press, ends the open composition and hands out its text for the caller to insert; empty otherwise.
	 */
	[[nodiscard]] extern String takeCompositionOnEnter(
		ref<engine::reflow::TextEditModel> model_,
		ref<const engine::reflow::KeyboardEvent> event_
	);

	/**/

	// Shown by a field which stands for differing values
	inline constexpr auto mixedFieldWord = StringView { "mixed" };

	/**
	 * Keys value_ fieldMixedText while mixed_, else fieldKey_; restyles only on a change.
	 * fieldKey_ is kept as a view and must be a UikitComponentNames constant.
	 */
	extern void showMixedKey(ref<Text> value_, const bool mixed_, const StringView fieldKey_);

	/**/

	/** Binding steps of the text-edit fields; a field befriends it and supplies shownText(), showEdit(), isEditing() and its mixed state. */
	struct TextEditSteps {
		template <class Field_>
		[[nodiscard]] static bool isEditing(ref<const Field_> field_, const bool scrubbing_ = false) noexcept {
			return field_.isDirty() || not field_._edit.composition().empty() || scrubbing_;
		}

		// A missing value shows nothing, also while mixed
		template <class Field_>
		[[nodiscard]] static StringView emptyText(ref<const Field_> field_) noexcept {
			return field_._mixed && not field_._missing ? mixedFieldWord : StringView {};
		}

		// Commit and Escape keep the focus; an unchanged text keeps its caret and selection
		template <class Field_>
		static void tickFocused(ref<Field_> field_) {
			const auto shown = field_.shownText();
			if (not field_.isEditing() && field_._edit.displayText() != shown) {
				field_._edit.reset(shown);
				field_.showEdit(true);
			}
		}

		// The value slot keeps its old value, so no mark leads to tick()
		template <class Field_>
		static void onBindingMissing(ref<Field_> field_, const StringView slot_) {
			if (slot_ == engine::reflow::attr::InputData::value) {
				field_._edit.reset(field_.shownText());
				field_.showEdit(field_.state().isFocus());
			}
		}

		// What Escape does, for a field which stops taking input
		template <class Field_>
		static void dropEdit(ref<Field_> field_) {
			if (not isEditing(field_)) {
				return;
			}

			if (not field_._edit.composition().empty()) {
				endTextComposition(field_._edit);
			}
			field_._edit.reset(field_.shownText());
			field_.settleStatus(engine::reflow::InputControlStatus::eValid);
			field_.markAsPristine();
			field_.showEdit(field_.state().isFocus());
		}

		// A bound value may have arrived while focused
		template <class Field_>
		static void resetPristine(ref<Field_> field_) {
			if (field_.isPristine()) {
				field_._edit.reset(field_.shownText());
			}
		}

		// Ends the composition and commits what was typed; rejected text stays dirty
		template <class Field_>
		static void commitEdit(ref<Field_> field_) {
			if (not field_._edit.composition().empty()) {
				endTextComposition(field_._edit);
			}
			if (field_.isDirty()) {
				field_.updateValueAndValidity(true, true);
			}
		}

		// Commits, drops what was rejected and keeps the focus
		template <class Field_>
		static void settle(ref<Field_> field_) {
			commitEdit(field_);
			dropEdit(field_);
			// A reset of an unchanged text would lose its selection
			if (field_._edit.displayText() != field_.shownText()) {
				resetPristine(field_);
			}
			// The field may show another object next, undo must not reach back over this point
			field_._edit.forgetHistory();
			field_.showEdit(field_.state().isFocus());
		}
	};

	/**/

	// Sideways travel of a held press before it scrubs
	inline constexpr f32 scrubThreshold = 3.F;

	/** start_ + dx_ * step_ / 10 (Shift: / 100); Ctrl rounds to a multiple of step_. Unclamped. step_ <= 0 returns start_. */
	[[nodiscard]] extern f64 scrubTarget(const f64 start_, const f32 dx_, const f64 step_, const u32 modifier_) noexcept;

	/**/

	/**
	 * Fills content_ (a Stack with the fieldHost class) with the field well and a row
	 * [fieldPad, value_, fieldGap + unit_, fieldPad].
	 * unit_ nullptr: no unit slot (InputText). Otherwise the slot stays even with an empty text.
	 * The value grows, so the unit sits at the right edge. Text children use input_ as state host.
	 */
	extern void buildFieldContent(
		ref<engine::reflow::InputBase> input_,
		ref<Stack> content_,
		mref<sptr<Text>> value_,
		mref<sptr<Text>> unit_
	);
}
