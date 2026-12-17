#pragma once
#include "Event.hpp"

namespace hg {
	class SceneStartupEvent final :
		public StatelessEvent {
	public:
		using value_type = SceneStartupEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "SceneStartupEvent"_typeId };

	public:
		/**
		 * Constructor taking the module pointer.
		 */
		explicit SceneStartupEvent(ptr<void> module_) noexcept :
			_module(module_) {}

		SceneStartupEvent(cref<SceneStartupEvent> other_) noexcept = default;

		SceneStartupEvent(mref<SceneStartupEvent> other_) noexcept = default;

		~SceneStartupEvent() noexcept override = default;

	public:
		SceneStartupEvent& operator=(cref<SceneStartupEvent> other_) noexcept = default;

		SceneStartupEvent& operator=(SceneStartupEvent&& other_) noexcept = default;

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
