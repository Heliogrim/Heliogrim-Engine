#include "TableGrowth.hpp"

using namespace hg::engine::graphics;
using namespace hg;

bool TableGrowth::grow(const u64 size_) {
	const auto keep = not pending && size > 0uLL;
	// A buffer created since the last accept was never uploaded, the source stays the one before it.
	if (not pending) {
		sourceSize = size;
	}

	size = size_;
	++generation;
	pending = true;
	return keep;
}

bool TableGrowth::accept() {
	pending = false;
	return std::exchange(sourceSize, 0uLL) > 0uLL;
}

u64 TableGrowth::copySize() const {
	return pending ? sourceSize : 0uLL;
}

u64 TableGrowth::fillSize() const {
	return pending ? size - sourceSize : 0uLL;
}
