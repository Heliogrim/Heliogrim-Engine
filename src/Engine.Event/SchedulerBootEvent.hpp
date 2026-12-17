#pragma once
#include "Event.hpp"

namespace hg {
	class SchedulerBootEvent final :
		public StatelessEvent {
	public:
		using value_type = SchedulerBootEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "SchedulerBootEvent"_typeId };

	public:
		/**
		 * Constructor taking the module pointer.
		 */
		explicit SchedulerBootEvent(ptr<void> module_) noexcept :
			_module(module_) {}

		SchedulerBootEvent(cref<SchedulerBootEvent> other_) noexcept = default;

		SchedulerBootEvent(mref<SchedulerBootEvent> other_) noexcept = default;

		~SchedulerBootEvent() noexcept override = default;

	public:
		ref<SchedulerBootEvent> operator=(cref<SchedulerBootEvent> other_) noexcept = default;

		ref<SchedulerBootEvent> operator=(SchedulerBootEvent&& other_) noexcept = default;

	private:
		/** The module */
		ptr<void> _module;

	public:
		/**
		 * Get the module pointer
		 */
		[[nodiscard]] ptr<void> module() const noexcept {
			return _module;
		}
	};
}
