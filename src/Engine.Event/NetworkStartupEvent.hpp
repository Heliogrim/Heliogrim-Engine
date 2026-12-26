#pragma once
#include "Event.hpp"

namespace hg {
	class NetworkStartupEvent final :
		public StatelessEvent {
	public:
		using value_type = NetworkStartupEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "NetworkStartupEvent"_typeId };

	public:
		/**
		 * Constructor taking the module pointer.
		 */
		explicit NetworkStartupEvent(ptr<void> module_) noexcept :
			_module(module_) {}

		/**
		 * Copy Constructor
		 *
		 * @param  other_ The other.
		 */
		NetworkStartupEvent(cref<NetworkStartupEvent> other_) noexcept = default;

		/**
		 * Move Constructor
		 *
		 * @param  other_ The other.
		 */
		NetworkStartupEvent(mref<NetworkStartupEvent> other_) noexcept = default;

		/**
		 * Destructor
		 */
		~NetworkStartupEvent() noexcept override = default;

	public:
		/**
		 * Copy Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		NetworkStartupEvent& operator=(cref<NetworkStartupEvent> other_) noexcept = default;

		/**
		 * Move Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		NetworkStartupEvent& operator=(NetworkStartupEvent&& other_) noexcept = default;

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
