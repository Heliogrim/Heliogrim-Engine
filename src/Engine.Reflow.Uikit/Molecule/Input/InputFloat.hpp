#pragma once

#include "TextEditInput.hpp"
#include "../../Atom/Atom.hpp"
#include "../../Atom/Text.hpp"
#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	enum class InputFloatPrecision {
		eF64,
		eDouble = eF64,
		eF32,
		eFloat = eF32,
		eF16
	};

	/** value_ rounded to the precision, unclamped. */
	[[nodiscard]] extern ::hg::f64 narrowed(const ::hg::f64 value_, const InputFloatPrecision precision_) noexcept;

	/** The text a number field shows for value_. */
	[[nodiscard]] extern ::hg::String numberText(const ::hg::f64 value_, const InputFloatPrecision precision_);

	struct InputFloatDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::limits, engine::reflow::DataAttribute<math::vec2_t<::hg::f64>>>,
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::precision, engine::reflow::DataAttribute<InputFloatPrecision>>,
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::step, engine::reflow::DataAttribute<::hg::f64>>,
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<::hg::f64>>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	class InputFloat :
		public InheritMeta<InputFloat, engine::reflow::Input<f64>>,
		public engine::reflow::uikit::Atom<InputFloatDataAttributes, void, void> {
	private:
		friend struct TextEditSteps;

	public:
		using this_type = InputFloat;
		using value_type = f64;

	public:
		InputFloat(
			mref<SharedPtr<engine::reflow::uikit::Stack>> content_,
			mref<SharedPtr<engine::reflow::uikit::Text>> text_,
			mref<SharedPtr<engine::reflow::uikit::Text>> unit_
		);

		~InputFloat() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

		void onStyleStatesChanged() override;

	private:
		SharedPtr<engine::reflow::uikit::Text> _text;
		SharedPtr<engine::reflow::uikit::Text> _unit;
		engine::reflow::TextEditModel _edit;

		bool _downBeforeFocus = false;
		bool _keepSelection = false;

		Opt<value_type> _gestureStart;

		Opt<f32> _scrubPressX;
		// The caret before the press, which a drag that changes nothing goes back to
		Opt<engine::reflow::TextEditMarks> _pressMarks;
		bool _scrubbing = false;
		engine::reflow::uikit::ScrubAnchor _scrubAnchor;
		// The committed value, its warning and mixed state and the typed, uncommitted text a cancel goes back to
		value_type _scrubRestore = 0;
		Opt<String> _scrubTyped;
		bool _scrubWarned = false;
		bool _scrubMixed = false;

	public:
		[[nodiscard]] SharedPtr<engine::reflow::uikit::Stack> getContent() const noexcept;

		[[nodiscard]] SharedPtr<engine::reflow::uikit::Text> valueText() const noexcept;

		[[nodiscard]] SharedPtr<engine::reflow::uikit::Text> unitText() const noexcept;

		[[nodiscard]] value_type value() const noexcept override;

		void setValue(value_type next_);

		// Keeps typed text; setValue does not change the mixed state
		// Called during a scrub, a cancel restores the state from before the gesture
		void setMixed(const bool mixed_);

		// Replaces the buffer as if typed: dirty and validated, not committed (gallery and tests)
		void setEditText(const StringView text_);

		/** Up or down by step (fine_: step/10, coarse_: step*10) from gestureBase(); clamps with eWarning, sends one eCommit, selects all. No-op when gestureBase() is None. */
		void stepBy(const bool up_, const bool fine_, const bool coarse_ = false);

		/**
		 * Starts a scrub from gestureBase() if none runs (no-op when None): sets eDrag.
		 * Then sets the value for dx_ px from the start (clamped, eWarning when clamped), shows it
		 * and sends eLive when the value changed.
		 */
		void scrubBy(const f32 dx_, const u32 modifier_);

		/**
		 * eCommit: one eCommit, pristine. eCancel: back to the value and typed text from before the scrub, one eCancel.
		 * An eCommit on the start value restores the same way, sends eCancel and keeps the caret from before the press.
		 * All clear eDrag and clear the press; all but the latter select all. No-op when not scrubbing.
		 */
		void endScrub(const engine::reflow::InputChangePhase phase_);

		[[nodiscard]] ref<const engine::reflow::TextEditModel> edit() const noexcept;

		/**
		 * value() minus the gesture's start while a scrub or step runs (read it in InputChangeEvent listeners); 0 otherwise.
		 * While isMixed() is true during an event, set each object to its value from before the gesture plus the delta
		 * (a cancel reports 0, which restores it); otherwise set each object to value().
		 */
		[[nodiscard]] value_type gestureDelta() const noexcept;

		[[nodiscard]] bool isScrubbing() const noexcept;

		[[nodiscard]] bool isChanged() const noexcept override;

		[[nodiscard]] bool isEditing() const noexcept override;

	public:
		bool highlightValue(const StringView part_) override;

	public:
		void onBindingMissing(const StringView slot_, const bool missing_) override;

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

	private:
		void onEdited();

		// Nothing for text which is not a number as a whole (overflow included) or lies outside the limits
		[[nodiscard]] Opt<::hg::f64> parse() const noexcept;

		// Why parse() gave nothing
		[[nodiscard]] String rejectionReason() const;

		[[nodiscard]] String format(const ::hg::f64 value_) const;

		/** Dirty: parse() (None when invalid); pristine: value(). */
		[[nodiscard]] Opt<value_type> gestureBase() const noexcept;

		/** requested_ narrowed to the precision and clamped to the limits; true when it was outside of them. */
		[[nodiscard]] std::pair<value_type, bool> constrain(const value_type requested_) const noexcept;

		// The shared tail of a typed commit and a step
		void commitValue(const value_type requested_, const bool warned_ = false);

		// The text the edit model holds while pristine: empty while mixed
		[[nodiscard]] String shownText() const;

		void showEdit(const bool focused_);

	public:
		void reset() override;

		void updateValueAndValidity(bool propagate_, bool emit_) override;

	public:
		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::reflow::KeyboardEvent> event_) override;

		engine::reflow::EventReply invokeOnTextInput(ref<const engine::reflow::TextInputEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseButtonDown(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseButtonUp(ref<const engine::reflow::MouseEvent> event_) override;

		engine::reflow::EventReply invokeOnMouseMove(ref<const engine::reflow::MouseMoveEvent> event_) override;

		engine::reflow::EventReply invokeOnFocus(cref<engine::reflow::FocusEvent> event_) override;

		engine::reflow::EventReply invokeOnBlur(cref<engine::reflow::FocusEvent> event_) override;

		void settleEdit() override;
	};

	/**/

	[[nodiscard]] extern SharedPtr<InputFloat> makeInputFloat(
		const StringView unit_ = {},
		SharedPtr<Widget> leading_ = nullptr
	);
}
