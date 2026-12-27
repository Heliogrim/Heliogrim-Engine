#pragma once

#include "InputChoice.hpp"
#include "Toggle.hpp"

namespace hg::engine::reflow::uikit {
	/**
	 * Bindable Toggle.
	 */
	class InputSwitch :
		public InheritMeta<InputSwitch, InputChoice<bool, Toggle>> {
	public:
		using this_type = InputSwitch;

	public:
		explicit InputSwitch(SharedPtr<Toggle> visual_);

		~InputSwitch() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		void onLabelClick() override;

	protected:
		void present() override;
	};

	[[nodiscard]] extern SharedPtr<InputSwitch> makeInputSwitch();
}
