#include "FoldStates.hpp"

using namespace hg::editor::ui;
using namespace hg;

void FoldStates::set(ref<const FoldKey> key_, const bool collapsed_) {

	const auto iter = std::ranges::find(_states, key_, &std::pair<FoldKey, bool>::first);
	if (iter != _states.end()) {
		iter->second = collapsed_;
		return;
	}

	_states.emplace_back(key_, collapsed_);
}

bool FoldStates::isCollapsed(ref<const FoldKey> key_, const bool initial_) const {
	const auto iter = std::ranges::find(_states, key_, &std::pair<FoldKey, bool>::first);
	return iter != _states.end() ? iter->second : initial_;
}
