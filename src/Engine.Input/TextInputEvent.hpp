#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Event;
#endif

namespace hg::engine::input::event {
	class TextInputEvent final :
		public StatelessEvent {
	public:
		using this_type = TextInputEvent;
		using reference_type = ref<this_type>;
		using const_reference_type = cref<this_type>;

	public:
		inline constexpr static event_type_id typeId { "TextInputEvent"_typeId };

	public:
		TextInputEvent(mref<String> text_, const bool composing_) noexcept;

		TextInputEvent(ref<const this_type> other_) noexcept = default;

		TextInputEvent(mref<this_type> other_) noexcept = default;

		~TextInputEvent() noexcept override = default;

	public:
		// UTF-8
		String _text;
		// true: IME composition preview, false: committed text
		bool _composing;
	};
}
