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

		/**
		 * Copy Constructor
		 *
		 * @param  other_ The other.
		 */
		SchedulerBootEvent(cref<SchedulerBootEvent> other_) noexcept = default;

		/**
		 * Move Constructor
		 *
		 * @param  other_ The other.
		 */
		SchedulerBootEvent(mref<SchedulerBootEvent> other_) noexcept = default;

		/**
		 * Destructor
		 */
		~SchedulerBootEvent() noexcept override = default;

	public:
		/**
		 * Copy Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		ref<SchedulerBootEvent> operator=(cref<SchedulerBootEvent> other_) noexcept = default;

		/**
		 * Move Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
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
