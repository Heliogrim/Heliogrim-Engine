#pragma once

// Excluded from the module interface; include from .cpp files of this bundle only

#include <Engine.Reflow.Attributes/Data/Base/InputDataAttributes.hpp>

#include "TextEditInternal.hpp"

namespace hg::engine::reflow::uikit {
	constexpr auto notANumberReason = std::string_view { "Not a number." };
	constexpr auto tooLargeReason = std::string_view { "The number is too large." };

	/** Binding steps of the text-edit fields; a field befriends it and supplies shownText(), showEdit(), isEditing() and its mixed state. */
	struct TextEditSteps {
		template <class Field_>
		[[nodiscard]] static bool isEditing(ref<const Field_> field_, const bool scrubbing_ = false) noexcept {
			return field_.isDirty() || not field_._edit.composition().empty() || scrubbing_;
		}

		// An empty bound text means no bound
		[[nodiscard]] static String numberReason(const StringView min_, const StringView max_) {
			if (min_.empty()) {
				return std::format("Must be at most {}.", max_);
			}

			if (max_.empty()) {
				return std::format("Must be at least {}.", min_);
			}

			return std::format("Must be between {} and {}.", min_, max_);
		}

		// Tells why a commit failed and which value stays in use
		template <class Field_>
		static void rejectEdit(ref<Field_> field_, const StringView reason_, const StringView unit_ = {}) {
			if (field_._mixed) {
				field_.settleMessage(std::format("{} The last valid values are used until fixed.", reason_));
				return;
			}

			const auto shown = field_.shownText();
			const auto last = shown.empty() ?
				String {} :
				std::format(" ({}{}{})", shown, unit_.empty() ? "" : " ", unit_);
			field_.settleMessage(std::format("{} The last valid value{} is used until fixed.", reason_, last));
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
				// Typed text has no value to go to, a blur must not commit it
				if (field_._missing) {
					dropEdit(field_);
				}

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
}
