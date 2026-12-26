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
		/**
		 * Default constructor
		 */
		explicit ShutdownEvent() noexcept = default;

		/**
		 * Copy Constructor
		 *
		 * @param  other_ The other.
		 */
		ShutdownEvent(cref<ShutdownEvent> other_) noexcept = default;

		/**
		 * Move Constructor
		 *
		 * @param  other_ The other.
		 */
		ShutdownEvent(mref<ShutdownEvent> other_) noexcept = default;

		/**
		 * Destructor
		 */
		~ShutdownEvent() noexcept override = default;

	public:
		/**
		 * Copy Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		ref<ShutdownEvent> operator=(cref<ShutdownEvent> other_) noexcept = default;

		/**
		 * Move Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		ref<ShutdownEvent> operator=(ShutdownEvent&& other_) noexcept = default;
	};
}
