#pragma once

#include <gtest/gtest.h>

/**/


#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace ReflowModule {
	using namespace hg;

	/**
	 * Paint leaf which counts the calls the engine issues against it.
	 */
	class ProbePaint final :
		public engine::reflow::uikit::Paint {
	public:
		mutable u32 prefetches = 0u;
		u32 computes = 0u;
		u32 applies = 0u;
		u32 ticks = 0u;
		bool ticking = false;
		bool remarkInApply = false;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override {
			return ticking;
		}

		void tick() override {
			++ticks;
			Paint::tick();
		}

		engine::reflow::PrefetchSizing prefetchSizing(
			const engine::reflow::ReflowAxis axis_,
			ref<const engine::reflow::ReflowState> state_
		) const override {
			++prefetches;
			return Paint::prefetchSizing(axis_, state_);
		}

		void computeSizing(
			const engine::reflow::ReflowAxis axis_,
			ref<const engine::reflow::ReflowPassState> passState_
		) override {
			++computes;
			Paint::computeSizing(axis_, passState_);
		}

		void applyLayout(ref<engine::reflow::ReflowState> state_) override {
			++applies;
			Paint::applyLayout(state_);
			if (std::exchange(remarkInApply, false)) {
				markLayoutPending();
			}
		}
	};

	class TreeFixture :
		public testing::Test {
	public:
		engine::reflow::LayoutContext ctx { .localOffset = math::vec2 { 0.F }, .localSize = math::vec2 { 320.F, 240.F }, .localScale = 1.F };
		engine::reflow::ReflowState state;

	public:
		template <class Type_>
		static void size(ref<const sptr<Type_>> widget_, const engine::reflow::ReflowUnit unit_) {
			if constexpr (requires { std::remove_cvref_t<decltype(widget_->getLayoutAttributes())>::isCompositeAttributes; }) {
				widget_->template set<engine::reflow::attr::BoxLayout::minWidth>(unit_);
				widget_->template set<engine::reflow::attr::BoxLayout::maxWidth>(unit_);
				widget_->template set<engine::reflow::attr::BoxLayout::minHeight>(unit_);
				widget_->template set<engine::reflow::attr::BoxLayout::maxHeight>(unit_);

			} else {
				auto& attributes = widget_->getLayoutAttributes();
				attributes.template update<engine::reflow::attr::BoxLayout::minWidth>(unit_);
				attributes.template update<engine::reflow::attr::BoxLayout::maxWidth>(unit_);
				attributes.template update<engine::reflow::attr::BoxLayout::minHeight>(unit_);
				attributes.template update<engine::reflow::attr::BoxLayout::maxHeight>(unit_);
			}
		}

		template <class Type_>
		static void size(ref<const sptr<Type_>> widget_, const float extent_) {
			size(widget_, engine::reflow::ReflowUnit { .type = engine::reflow::ReflowUnitType::eAbsolute, .value = extent_ });
		}

		void tick(const sptr<engine::reflow::Widget> root_) {
			engine::reflow::ReflowEngine::tick(state, root_, clone(ctx));
		}

		void TearDown() override {
			state.reset();
		}
	};
}
