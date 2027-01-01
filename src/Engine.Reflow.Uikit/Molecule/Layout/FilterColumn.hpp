#pragma once

#include "../../Atom/Layout/VerticalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/* A column whose hidden children take neither height nor width nor a gap. */
	class FilterColumn :
		public InheritMeta<FilterColumn, VerticalLayout> {
	public:
		using this_type = FilterColumn;

	public:
		FilterColumn();

		~FilterColumn() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		/* Moves no focus and ends no edit, so never hide what is in use. */
		/* A hidden child must not grow, applyLayout asserts getGrowFactor().y == 0. */
		/* A child that is removed while hidden stays hidden. */
		static void setShown(ref<const sptr<Widget>> child_, const bool shown_);

	public:
		PrefetchSizing prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const override;

		void computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) override;

		void applyLayout(ref<ReflowState> state_) override;
	};
}
