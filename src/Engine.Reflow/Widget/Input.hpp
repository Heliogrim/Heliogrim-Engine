#pragma once

#include <Engine.Common/__macro.hpp>

#include "CompoundWidget.hpp"

namespace hg::engine::reflow {
	enum class InputControlStatus {
		eValid,
		eInvalid,
		ePending,
		eDisabled
	};

	class macro_novtable InputBase : public CompoundWidget {
	protected:
		using CompoundWidget::CompoundWidget;

	protected:
		bool _resettable = false;

		/**
		 * @see https://angular.io/api/forms/AbstractControl
		 */
		InputControlStatus _status = InputControlStatus::eValid;
		// The bound value has no source; disables without touching _status
		bool _missing = false;
		// Focus, selection and copy work, changing does not
		bool _readOnly = false;

		bool _dirty = false;
		bool _touched = false;
		String _message {};

		nmpt<Widget> _stateFollower {};

	public:
		[[nodiscard]] bool isEnabled() const noexcept;

		[[nodiscard]] bool isReadOnly() const noexcept;

		/** Enabled and not read-only. */
		[[nodiscard]] bool isEditable() const noexcept;

		[[nodiscard]] bool isPristine() const noexcept;

		[[nodiscard]] bool isDirty() const noexcept;

		// Empty without a rejected commit
		[[nodiscard]] StringView message() const noexcept;

		[[nodiscard]] bool isTouched() const noexcept;

		[[nodiscard]] virtual bool isChanged() const noexcept;

		/** An open edit, which a bound value waits for. */
		[[nodiscard]] virtual bool isEditing() const noexcept;

	public:
		/* Marks part_ in the shown value and returns whether it is there. An input without a value text has none. */
		virtual bool highlightValue(const StringView part_);

		/* The user is in the middle of something here, so it must not vanish. Focus is the caller's check. */
		[[nodiscard]] virtual bool isInUse() const noexcept;

	public:
		[[nodiscard]] bool defersBinding(const StringView slot_) const noexcept override;

		void onBindingMissing(const StringView slot_, const bool missing_) override;

	public:
		/**
		 * Forwards style state changes to the follower, which cannot see them through its parent.
		 */
		void setStateFollower(const nmpt<Widget> follower_) noexcept;

		void onStyleStatesChanged() override;

	public:
		virtual void enable();

		virtual void disable();

		virtual void setReadOnly(const bool readOnly_);

		virtual void markAsDirty();

		virtual void markAsPristine();

		virtual void markAsTouched();

		virtual void markAsUntouched();

		virtual void reset();

	public:
		// Checkbox and switch toggle on it
		virtual void onLabelClick();

	public:
		virtual void updateValueAndValidity(const bool propagate_ = false, const bool emit_ = true);

	public:
		EventReply invokeOnBlur(cref<FocusEvent> event_) override;

	protected:
		/**
		 * Applies a validation result: syncs the invalid style bit and keeps a disabled input disabled.
		 */
		void settleStatus(const InputControlStatus next_) noexcept;

		// Why the last commit was rejected; markAsPristine() clears it
		void settleMessage(mref<String> message_) noexcept;
	};

	template <typename InputType_>
	class Input :
		public InputBase {
	public:
		using this_type = Input<InputType_>;
		using input_type = std::decay_t<InputType_>;

	protected:
		using InputBase::InputBase;

	public:
		~Input() override = default;

	protected:
		// The field stands for objects which differ in value; display only, value() keeps what it has
		bool _mixed = false;

		// What reset() goes to, a valid value from the caller; without one nothing differs
		Opt<input_type> _default = None;

	public:
		virtual void setDefaultValue(Opt<input_type> default_) {
			_default = ::hg::move(default_);
		}

		[[nodiscard]] ref<const Opt<input_type>> defaultValue() const noexcept {
			return _default;
		}

		[[nodiscard]] virtual input_type value() const noexcept = 0;

		[[nodiscard]] virtual bool isMixed() const noexcept {
			return _mixed;
		}

		[[nodiscard]] bool isChanged() const noexcept override {
			return not _missing && _default != None && (_mixed || value() != _default.value());
		}
	};
}
