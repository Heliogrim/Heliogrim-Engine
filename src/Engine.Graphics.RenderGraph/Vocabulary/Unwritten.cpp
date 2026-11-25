#include "Unwritten.hpp"

using namespace hg::engine::render::graph;

bool hg::engine::render::graph::validUnwritten(Unwritten policy_, Lifetime lifetime_) noexcept {
	if (policy_ == Unwritten::eKeepLast) {
		return lifetime_ == Lifetime::ePersistent || lifetime_ == Lifetime::eHistory;
	}

	return true;
}
