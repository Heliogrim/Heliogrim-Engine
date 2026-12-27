#pragma once

#include "../../Atom/Text.hpp"
#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * The closed look of a dropdown: the field surface, the picked label and the caret.
	 */
	class DropdownField :
		public InheritMeta<DropdownField, Stack> {
	public:
		using this_type = DropdownField;

	public:
		DropdownField();

		~DropdownField() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		SharedPtr<Text> _text;
		SharedPtr<Text> _caret;

	public:
		[[nodiscard]] SharedPtr<Text> valueText() const noexcept;

		[[nodiscard]] SharedPtr<Text> caretText() const noexcept;

		void setEnabled(const bool enabled_);

		void show(const StringView text_, const bool mixed_);

		/** input_ owns this field and gives the surface its states. */
		void build(ref<InputBase> input_, const StringView text_);
	};
}
