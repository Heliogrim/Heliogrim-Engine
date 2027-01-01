#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::test {
	/* One field or panel in a ticked window. */
	struct FieldHost {
		constexpr static math::vec2 defaultSize { 320.F, 240.F };

		~FieldHost() {
			window->setContent(engine::reflow::NullWidget::instance());
			window->setBindingScheduler(nullptr);
		}

		engine::reflow::BindingScheduler scheduler;
		std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

		sptr<engine::reflow::Window> window = make_sptr<engine::reflow::Window>();

	private:
		math::vec2 _size = defaultSize;

	public:
		void resize(const math::vec2 size_) {
			_size = size_;
		}

		void show(ref<const sptr<engine::reflow::Widget>> widget_) {
			window->setBindingScheduler(&scheduler);
			window->setClientSize(_size);
			window->setContent(widget_);
			reflow();
			tick();
		}

		/* A field shows a bound value only in the reflow pass after the binding wrote it. */
		void reflow() {
			engine::reflow::ReflowState state;
			const engine::reflow::LayoutContext context { math::vec2 { 0.F }, _size, 1.F };
			engine::reflow::ReflowEngine::tick(state, window, clone(context));
		}

		/* Without an argument no time passes. */
		void tick(const std::chrono::milliseconds passed_ = {}) {
			now += passed_;
			::hg::discard = scheduler.tick(now);
		}

		/* One frame is a tick, then a reflow. */
		void frames(const u32 count_, const std::chrono::milliseconds step_ = std::chrono::milliseconds { 50 }) {
			for (auto i = 0u; i < count_; ++i) {
				tick(step_);
				reflow();
			}
		}
	};
}
