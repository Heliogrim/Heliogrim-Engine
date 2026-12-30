#pragma once

#include "ListBinding.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/** bindChildren on a node of its own without a row gap, so that the rows can sit between fixed ones. */
	template <class Key_, class Item_, class Make_>
	[[nodiscard]] sptr<VerticalLayout> makeForEach(sptr<ListSource<Key_, Item_>> source_, Make_ make_) {
		auto node = make_sptr<VerticalLayout>();
		node->set<attr::FlexLayout::rowGap>(0.F);
		bindChildren(*node, std::move(source_), std::move(make_));
		return node;
	}
}
