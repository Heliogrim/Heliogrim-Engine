#pragma once

#include "Checkbox.hpp"
#include "InputChoice.hpp"

namespace hg::engine::reflow::uikit {
	/**
	 * Bindable Checkbox.
	 */
	class InputCheckbox :
		public InheritMeta<InputCheckbox, InputChoice<bool, Checkbox>> {
	public:
		using this_type = InputCheckbox;

	public:
		explicit InputCheckbox(SharedPtr<Checkbox> visual_);

		~InputCheckbox() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		void onLabelClick() override;

	protected:
		void present() override;
	};

	[[nodiscard]] extern SharedPtr<InputCheckbox> makeInputCheckbox(const CheckboxStyle style_, String label_ = {});
}
