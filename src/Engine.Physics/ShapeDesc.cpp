#include "ShapeDesc.hpp"

/**/

import Engine.Common;
import std;

using namespace hg::engine::physics;
using namespace hg;

bool ShapeDesc::operator==(ref<const ShapeDesc> other_) const noexcept {
	return kind == other_.kind &&
		halfExtent.x == other_.halfExtent.x &&
		halfExtent.y == other_.halfExtent.y &&
		halfExtent.z == other_.halfExtent.z &&
		radius == other_.radius;
}

u64 ShapeDesc::contentHash() const noexcept {

	auto seed = u64 { 0uLL };
	hash::hashCombine(
		seed,
		static_cast<u64>(kind),
		static_cast<u64>(std::bit_cast<u32>(halfExtent.x)),
		static_cast<u64>(std::bit_cast<u32>(halfExtent.y)),
		static_cast<u64>(std::bit_cast<u32>(halfExtent.z)),
		static_cast<u64>(std::bit_cast<u32>(radius))
	);
	return seed;
}
