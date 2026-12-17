#pragma once
#include "Event.hpp"

namespace hg {
	class TickEvent final :
		public StatelessEvent {
	public:
		using value_type = TickEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "TickEvent"_typeId };

	public:
		explicit TickEvent(const u64 tick_) noexcept :
			tick(tick_) {}

		TickEvent(cref<TickEvent> other_) noexcept = default;

		TickEvent(mref<TickEvent> other_) noexcept = default;

		~TickEvent() noexcept override = default;

	public:
		reference_type operator=(const_reference_type) = delete;

		reference_type operator=(mref<value_type>) = delete;

	public:
		const u64 tick;
	};
}
