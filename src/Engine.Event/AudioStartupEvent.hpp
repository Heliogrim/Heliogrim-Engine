#pragma once
#include "Event.hpp"

namespace hg {
	class AudioStartupEvent final :
		public StatelessEvent {
	public:
		using value_type = AudioStartupEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "AudioStartupEvent"_typeId };

	public:
		/**
		 * Constructor taking the module pointer.
		 */
		explicit AudioStartupEvent(ptr<void> module_) noexcept :
			_module(module_) {}

		AudioStartupEvent(cref<AudioStartupEvent> other_) noexcept = default;

		AudioStartupEvent(mref<AudioStartupEvent> other_) noexcept = default;

		~AudioStartupEvent() noexcept override = default;

	public:
		AudioStartupEvent& operator=(cref<AudioStartupEvent> other_) noexcept = default;

		AudioStartupEvent& operator=(AudioStartupEvent&& other_) noexcept = default;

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
