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

		NetworkStartupEvent(cref<NetworkStartupEvent> other_) noexcept = default;

		NetworkStartupEvent(mref<NetworkStartupEvent> other_) noexcept = default;

		~NetworkStartupEvent() noexcept override = default;

	public:
		NetworkStartupEvent& operator=(cref<NetworkStartupEvent> other_) noexcept = default;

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
