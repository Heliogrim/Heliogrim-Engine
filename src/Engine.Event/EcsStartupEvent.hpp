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

		EcsStartupEvent(cref<EcsStartupEvent> other_) noexcept = default;

		EcsStartupEvent(mref<EcsStartupEvent> other_) noexcept = default;

		~EcsStartupEvent() noexcept override = default;

	public:
		EcsStartupEvent& operator=(cref<EcsStartupEvent> other_) noexcept = default;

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
