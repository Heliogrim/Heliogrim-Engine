#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Event;
#endif

namespace hg::engine::core {
	/**
	 * Nothing emits this event. After shutdown the scheduler may not run further jobs, and emitter or listeners may already be destroyed.
	 */
	class EngineExitEvent final :
		public StatelessEvent {
	public:
		using this_type = EngineExitEvent;

	public:
		inline static constexpr event_type_id typeId { "EngineExitEvent"_typeId };

	public:
		constexpr EngineExitEvent() noexcept = default;

		constexpr ~EngineExitEvent() noexcept override = default;
	};
}
