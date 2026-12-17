#pragma once
#include "Event.hpp"

namespace hg {
	class GraphicStartupEvent final :
		public StatelessEvent {
	public:
		using value_type = GraphicStartupEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "GraphicStartupEvent"_typeId };

	public:
		/**
		 * Constructor taking the module pointer.
		 */
		explicit GraphicStartupEvent(ptr<void> module_) noexcept :
			_module(module_) {}

		GraphicStartupEvent(cref<GraphicStartupEvent> other_) noexcept = default;

		GraphicStartupEvent(mref<GraphicStartupEvent> other_) noexcept = default;

		~GraphicStartupEvent() noexcept override = default;

	public:
		ref<GraphicStartupEvent> operator=(cref<GraphicStartupEvent> other_) noexcept = default;

		GraphicStartupEvent& operator=(GraphicStartupEvent&& other_) noexcept = default;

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
