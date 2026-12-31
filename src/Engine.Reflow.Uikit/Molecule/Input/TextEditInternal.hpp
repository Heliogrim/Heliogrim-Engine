#pragma once

// Excluded from the module interface; include from .cpp files of this bundle only

#include "TextEditInput.hpp"
#include "../Layout/Stack.hpp"

namespace hg::engine::reflow::uikit {
	class InputFloat;

	/** Empty parses as zero; a leading plus is accepted although from_chars takes none. */
	template <class Type_>
	[[nodiscard]] Opt<Type_> parseNumber(StringView text_, ptr<bool> overflow_ = nullptr) noexcept {

		if (text_.empty()) {
			return Some(Type_ {});
		}

		if (text_.starts_with('+') && not text_.starts_with("+-")) {
			text_.remove_prefix(1uz);
		}

		auto result = Type_ {};
		const auto [end, error] = std::from_chars(text_.data(), text_.data() + text_.size(), result);
		const auto whole = end == text_.data() + text_.size();
		if (overflow_ != nullptr) {
			*overflow_ = error == std::errc::result_out_of_range && whole;
		}
		if (error != std::errc {} || not whole) {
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

	// Sideways travel of a held press before it scrubs
	inline constexpr f32 scrubThreshold = 3.F;

	/** Ctrl: 10, else Shift: 0.1, else 1. */
	[[nodiscard]] extern f64 scrubFactor(const u32 modifier_) noexcept;

	/**
	 * from + (dx_ - fromDx) * step_ * scrubFactor / 10.
	 * A target outside the limits stays unclamped, so the caller can warn.
	 * A change of the factor moves the anchor to the last position within [low_, high_]. step_ <= 0 returns from.
	 */
	[[nodiscard]] extern f64 scrubTarget(
		ref<ScrubAnchor> anchor_,
		const f32 dx_,
		const f64 step_,
		const u32 modifier_,
		const f64 low_,
		const f64 high_
	) noexcept;

	/**/

	/**
	 * Fills content_ (a Stack with the fieldHost class) with the field well and a row
	 * [fieldPad, value_, fieldGap + unit_, fieldPad].
	 * leading_ sits in front of the first pad, as high as the row; nullptr adds nothing.
	 * unit_ nullptr: no unit slot (InputText). Otherwise the slot stays even with an empty text.
	 * axis_ (inside a vector): an empty unit has no gap.
	 * The value grows, so the unit sits at the right edge. Text children use input_ as state host.
	 */
	extern void buildFieldContent(
		ref<engine::reflow::InputBase> input_,
		ref<Stack> content_,
		mref<sptr<Text>> value_,
		mref<sptr<Text>> unit_,
		sptr<Widget> leading_ = nullptr,
		const bool axis_ = false
	);
}
