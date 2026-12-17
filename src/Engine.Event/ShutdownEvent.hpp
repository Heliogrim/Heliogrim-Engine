#pragma once
#include "Event.hpp"

namespace hg {
	class ShutdownEvent final :
		public StatelessEvent {
	public:
		using value_type = ShutdownEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "ShutdownEvent"_typeId };

	public:
		explicit ShutdownEvent() noexcept = default;

		ShutdownEvent(cref<ShutdownEvent> other_) noexcept = default;

		ShutdownEvent(mref<ShutdownEvent> other_) noexcept = default;

		~ShutdownEvent() noexcept override = default;

	public:
		ref<ShutdownEvent> operator=(cref<ShutdownEvent> other_) noexcept = default;

		ref<ShutdownEvent> operator=(ShutdownEvent&& other_) noexcept = default;
	};
}
