#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif
#endif

namespace hg::test {
	/* The allocations of this thread, always zero without the gate. */
	[[nodiscard]] inline u64 allocations() noexcept {
		#if defined(HG_ALLOC_GATE)
		return engine::memory::gate::thisThread().totalAllocs;
		#else
		return 0u;
		#endif
	}

	/* An actor in a volatile domain; the first component is its root. */
	template <class... Components_>
	[[nodiscard]] VolatileActor<> spawnActor() {
		auto& registry = *engine::ActorModule::get()->getRegistry();
		auto created = CreateActor();
		((::hg::discard = created->addComponent<Components_>()), ...);
		auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
		return VolatileActor<> { std::move(moved) };
	}

	/* One field or panel in a ticked window. */
	struct FieldHost {
		engine::reflow::BindingScheduler scheduler;
		sptr<engine::reflow::Window> window = make_sptr<engine::reflow::Window>();
		std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

		void show(ref<const sptr<engine::reflow::Widget>> widget_) {
			window->setBindingScheduler(&scheduler);
			window->setClientSize(math::vec2 { 320.F, 240.F });
			window->setContent(widget_);
			reflow();
			tick();
		}

		/* Without an argument no time passes. */
		void tick(const std::chrono::milliseconds passed_ = {}) {
			now += passed_;
			::hg::discard = scheduler.tick(now);
		}

		/* A field shows a bound value only in the reflow pass after the binding wrote it. */
		void reflow() {
			engine::reflow::ReflowState state;
			const engine::reflow::LayoutContext context { math::vec2 { 0.F }, math::vec2 { 320.F, 240.F }, 1.F };
			engine::reflow::ReflowEngine::tick(state, window, clone(context));
		}

		~FieldHost() {
			window->setContent(engine::reflow::NullWidget::instance());
			window->setBindingScheduler(nullptr);
		}
	};

	inline void type(ref<engine::reflow::uikit::InputFloat> input_, const StringView text_) {
		input_.setEditText(text_);
		input_.updateValueAndValidity(true, true);
	}

	[[nodiscard]] inline sptr<engine::reflow::Widget> childOf(ref<const sptr<engine::reflow::Widget>> widget_, const size_t index_) {
		return *std::next(widget_->children()->begin(), static_cast<std::ptrdiff_t>(index_));
	}
}
