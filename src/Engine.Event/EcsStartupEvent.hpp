#pragma once
#include "Event.hpp"

namespace hg {
	class EcsStartupEvent final :
		public StatelessEvent {
	public:
		using value_type = EcsStartupEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "EcsStartupEvent"_typeId };

	public:
		/**
		 * Constructor taking the module pointer.
		 */
		explicit EcsStartupEvent(ptr<void> module_) noexcept :
			_module(module_) {}

		/**
		 * Copy Constructor
		 *
		 * @param  other_ The other.
		 */
		EcsStartupEvent(cref<EcsStartupEvent> other_) noexcept = default;

		/**
		 * Move Constructor
		 *
		 * @param  other_ The other.
		 */
		EcsStartupEvent(mref<EcsStartupEvent> other_) noexcept = default;

		/**
		 * Destructor
		 */
		~EcsStartupEvent() noexcept override = default;

	public:
		/**
		 * Copy Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		EcsStartupEvent& operator=(cref<EcsStartupEvent> other_) noexcept = default;

		/**
		 * Move Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		EcsStartupEvent& operator=(EcsStartupEvent&& other_) noexcept = default;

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
