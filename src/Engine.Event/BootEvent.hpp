#pragma once
#include "Event.hpp"

namespace hg {
	class BootEvent final :
		public StatelessEvent {
	public:
		using value_type = BootEvent;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

	public:
		inline static constexpr event_type_id typeId { "BootEvent"_typeId };

	public:
		/**
		 * Constructor taking the session.
		 *
		 * @param  session_ The session.
		 */
		explicit BootEvent(cref<ptr<void>> session_) noexcept :
			_session(session_) {}

		BootEvent(cref<BootEvent> other_) noexcept = default;

		BootEvent(mref<BootEvent> other_) noexcept = default;

		~BootEvent() noexcept override = default;

	public:
		BootEvent& operator=(cref<BootEvent> other_) = default;

		BootEvent& operator=(BootEvent&& other_) noexcept = default;

	private:
		/** The session */
		ptr<void> _session;

	public:
		[[nodiscard]] ptr<void> session() const noexcept {
			return _session;
		}
	};
}
