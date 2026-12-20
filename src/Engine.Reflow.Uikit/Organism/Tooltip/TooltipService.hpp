#pragma once

#include "TooltipContent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Opens the tooltip of the deepest hovered widget after a delay, on the tooltip layer of its window.
	 * Driven by the router (hover path, dismiss input) and a periodic tick.
	 */
	class TooltipService final :
		public RouterObserver {
	public:
		using this_type = TooltipService;

	private:
		struct Entry {
			wptr<Widget> widget;
			TooltipContent content;
		};

		struct Open {
			wptr<Window> window;
			sptr<Host> host;
			wptr<Widget> target;
		};

	public:
		TooltipService() noexcept;

		~TooltipService() override;

	private:
		DenseMap<nmpt<const Widget>, Entry> _entries;

		wptr<Window> _window;
		wptr<Widget> _target;

		Opt<Open> _open;

		// Delay start, stamped at the first tick after the target changed.
		Opt<std::chrono::steady_clock::time_point> _stamp;
		Opt<std::chrono::steady_clock::time_point> _closedAt;
		std::chrono::steady_clock::time_point _lastTick;

		// Dismissed by input, stays closed until the hover leaves the target.
		bool _suppressed = false;
		// The target changed while a tooltip was open, the next one opens without the delay.
		bool _carried = false;

	public:
		void attach(ref<const sptr<Widget>> widget_, mref<TooltipContent> content_);

		void detach(ref<const Widget> widget_);

		void tick(const std::chrono::steady_clock::time_point now_);

		void clear();

		[[nodiscard]] bool isOpen() const noexcept;

	public:
		void onHoverPath(ref<const sptr<Window>> window_, ref<const Vector<wptr<Widget>>> path_) override;

		void onDismissInput(ref<const sptr<Window>> window_) override;

		void onWindowRemoved(ref<const sptr<Window>> window_) override;

	private:
		void close();

		void show(ref<const sptr<Window>> window_, ref<const sptr<Widget>> target_);
	};
}
