#pragma once

#include <assert.h>

#include "Widget/NullWidget.hpp"
#include "Widget/Widget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	class Children :
		public Vector<sptr<Widget>> {};

	class NullChildren :
		public Children {};

	class SingleChildren :
		public Children {
	public:
		SingleChildren();

		explicit SingleChildren(ref<const sptr<Widget>> nonNullChild_);

		sptr<Widget> setChild(cref<sptr<Widget>> nextChild_);

		sptr<Widget> getChild() const noexcept;

		void resetChild();
	};

	template <u32 Count_>
	class FixedChildren :
		public Children {
	public:
		FixedChildren() :
			Children() {
			for (u32 left = Count_; left > 0; --left) {
				push_back(NullWidget::instance());
			}
		}

		sptr<Widget> setChild(const u32 idx_, cref<sptr<Widget>> nextChild_) {
			assert(idx_ < Count_);
			sptr<Widget> tmp = (*this)[idx_];
			(*this)[idx_] = nextChild_;
			return tmp;
		}

		template <u32 Idx_> requires (Idx_ < Count_)
		sptr<Widget> setChild(cref<sptr<Widget>> nextChild_) {
			return setChild(Idx_, nextChild_);
		}

		sptr<Widget> getChild(const u32 idx_) const {
			assert(idx_ < Count_);
			return (*this)[idx_];
		}

		template <u32 Idx_> requires (Idx_ < Count_)
		sptr<Widget> getChild() const {
			return getChild(Idx_);
		}
	};

	/**
	 * Swaps the single child of `owner_`, reparenting old and new content, and marks `owner_` pending.
	 */
	void replaceSingleChild(ref<Widget> owner_, ref<SingleChildren> children_, const sptr<Widget> content_);

	extern const non_owning_rptr<const NullChildren> get_null_children() noexcept;
}
