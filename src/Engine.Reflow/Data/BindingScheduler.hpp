#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	class BindingBase;
}

namespace hg::engine::reflow {
	class BindingScheduler {
	private:
		friend class BindingBase;

	public:
		BindingScheduler() noexcept = default;

		BindingScheduler(ref<const BindingScheduler>) = delete;

		BindingScheduler(mref<BindingScheduler>) = delete;

		~BindingScheduler();

	public:
		ref<BindingScheduler> operator=(ref<const BindingScheduler>) = delete;

		ref<BindingScheduler> operator=(mref<BindingScheduler>) = delete;

	private:
		/* Detach empties an entry, so that the lists may change while a tick walks them. */
		Vector<ptr<BindingBase>> _attached;
		u32 _attachCount = 0u;

		/* Own Stream list (deferred changes): an entry is a due mark on a binding, merged and kept while the widget is hidden or
		 * edited, not a change to apply once, so ApplyQueue does not fit; SceneComponentQueue holds only scene component records. */
		Vector<ptr<BindingBase>> _queue;
		Vector<ptr<BindingBase>> _running;

	public:
		/* Due at once. */
		void attach(ref<BindingBase> binding_);

		void detach(ref<BindingBase> binding_);

		/** Runs the due, visible bindings; returns how many ran. */
		/* A signal set meanwhile reaches a binding still waiting; one which ran, or is running, runs again next tick. */
		u32 tick(const std::chrono::steady_clock::time_point now_);

	private:
		static void run(ref<BindingBase> binding_, const std::chrono::steady_clock::time_point now_);
	};
}
