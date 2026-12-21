#pragma once

#include "Notice.hpp"
#include "NotificationCenter.hpp"
#include "../../Molecule/Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * One toast: severity icon slot, title, description, up to two actions and a dismiss button.
	 * Hovering reports to the centre so the fade pauses; a click runs the first action or opens the history.
	 */
	class ToastCard final :
		public InheritMeta<ToastCard, Stack> {
	public:
		using this_type = ToastCard;

	public:
		ToastCard();

		~ToastCard() override;

	private:
		ptr<NotificationCenter> _center = nullptr;
		/** The centre may die before the card; every touch of it checks this first. */
		wptr<bool> _alive;
		u64 _noticeId = 0uLL;
		bool _hovered = false;
		std::function<void()> _primary;

	public:
		[[nodiscard]] u64 noticeId() const noexcept;

		[[nodiscard]] bool hovered() const noexcept;

		/** Carries the hover over to the card which replaces this one. */
		void adoptHover(const bool hovered_);

	public:
		EventReply invokeOnMouseEnter(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnMouseLeave(ref<const MouseMoveEvent> event_) override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

	public:
		[[nodiscard]] static sptr<ToastCard> make(
			ref<NotificationCenter> center_,
			ref<const Notice> notice_,
			std::function<void()> openHistory_
		);
	};
}
