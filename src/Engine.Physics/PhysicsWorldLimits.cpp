#include "PhysicsWorldLimits.hpp"

/**/

import Engine.Common;
import std;

using namespace hg::engine::physics;
using namespace hg;

u64 PhysicsWorldLimits::tempBlockBytes() const noexcept {

	constexpr auto mebibyte = u64 { 1024u * 1024u };
	// Per contact: constraint + 4 (contact links, measured) + 12 (three u32 index arrays, worst case from the headers).
	constexpr auto bytesPerContact = contactConstraintBytes + 4uLL + 12uLL;
	// 64 per body is about 3x the measured 21.2 B.
	constexpr auto bytesPerBody = u64 { 64u };
	// In-flight body pairs (131,072 B) plus per-step structs.
	constexpr auto headroom = mebibyte;
	// Smallest block of a world; the default limits (10,240 contacts = 8.44 MiB) fall back to it.
	constexpr auto minBlockBytes = 10u * mebibyte;

	const auto bytes = std::max(
		minBlockBytes,
		static_cast<u64>(maxContactConstraints) * bytesPerContact + static_cast<u64>(maxBodies) * bytesPerBody + headroom
	);
	return (bytes + mebibyte - 1u) / mebibyte * mebibyte;
}
