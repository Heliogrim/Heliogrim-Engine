#include "SwitchState.hpp"

using namespace hg::engine::render::graph;
using namespace hg;

void SwitchState::select(const StringView switchName_, const u32 branch_) {
	const auto found = _branches.find(String { switchName_ });
	if (found != _branches.end()) {
		found->second = branch_;
		return;
	}

	_branches.emplace(String { switchName_ }, branch_);
}

u32 SwitchState::branchOf(const StringView switchName_) const {
	const auto found = _branches.find(String { switchName_ });
	return found != _branches.end() ? found->second : 0uL;
}
