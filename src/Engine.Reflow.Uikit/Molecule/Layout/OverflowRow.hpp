#pragma once

#include "../../Atom/Layout/HorizontalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/** One row of items; those which do not fit fold away behind the "more" widget. */
	class OverflowRow :
		public InheritMeta<OverflowRow, HorizontalLayout> {
	public:
		using this_type = OverflowRow;

	public:
		OverflowRow(sptr<Widget> more_, sptr<Widget> trailing_);

		~OverflowRow() override;

	private:
		sptr<Widget> _more;
		sptr<Widget> _trailing;
		u32 _itemCount = 0u;
		Opt<u32> _current {};
		u32 _hidden = 0u;
		bool _currentHidden = false;
		bool _focusCheck = false;

	public:
		/*
		 * Runs inside the layout pass when count or flag changed; may only set texts and style states.
		 * The width of the "more" widget must not depend on a text set here.
		 */
		std::function<void(u32 hidden_, bool currentHidden_)> onOverflow;

	public:
		/*
		 * The first one never folds and shrinks. None of them grows. A bindSlot in a folded item pauses.
		 * The row owns the visibility of its items.
		 */
		void setItems(ref<const Vector<sptr<Widget>>> items_);

		void setCurrent(Opt<u32> index_);

		/* Right after the next layout */
		[[nodiscard]] u32 hiddenCount() const noexcept;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

		PrefetchSizing prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const override;

		void computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) override;

		void applyLayout(ref<ReflowState> state_) override;
	};

	[[nodiscard]] extern SharedPtr<OverflowRow> makeOverflowRow(sptr<Widget> more_, sptr<Widget> trailing_ = nullptr);
}
