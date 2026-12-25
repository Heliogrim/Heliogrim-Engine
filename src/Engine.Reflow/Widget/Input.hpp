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

		bool _dirty = false;
		bool _touched = false;

		nmpt<Widget> _stateFollower {};

	public:
		[[nodiscard]] bool isEnabled() const noexcept;

		[[nodiscard]] bool isPristine() const noexcept;

		[[nodiscard]] bool isDirty() const noexcept;

		[[nodiscard]] bool isTouched() const noexcept;

	public:
		/**
		 * Forwards style state changes to the follower, which cannot see them through its parent.
		 */
		void setStateFollower(const nmpt<Widget> follower_) noexcept;

		void onStyleStatesChanged() override;

	public:
		virtual void enable();

		virtual void disable();

		virtual void markAsDirty();

		virtual void markAsPristine();

		virtual void markAsTouched();

		virtual void markAsUntouched();

		virtual void reset();

	public:
		virtual void updateValueAndValidity(const bool propagate_ = false, const bool emit_ = true);

	public:
		EventReply invokeOnFocus(cref<FocusEvent> event_) override;

		EventReply invokeOnBlur(cref<FocusEvent> event_) override;

	protected:
		/**
		 * Applies a validation result: syncs the invalid style bit and keeps a disabled input disabled.
		 */
		void settleStatus(const InputControlStatus next_) noexcept;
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

	public:
		[[nodiscard]] virtual input_type value() const noexcept = 0;

		[[nodiscard]] bool isMixed() const noexcept {
			return _mixed;
		}
	};
}
