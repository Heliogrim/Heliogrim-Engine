#include "PhysicsTempAllocator.hpp"

/**/

#include <Jolt/Physics/Constraints/ContactConstraintManager.h>

/**/

#include <Engine.Common/__macro.hpp>

/**/

import Engine.Asserts;
import Engine.Common;
import Engine.Logging;
import Engine.Physics;
import std;

using namespace hg::engine::physics;
using namespace hg;

// PhysicsWorldLimits::tempBlockBytes() prices contacts from this constant; re-derive the formula when Jolt changes it.
static_assert(~JPH::uint(0) / JPH::ContactConstraintManager::cMaxContactConstraintsLimit == contactConstraintBytes);

namespace {
	[[nodiscard]] ptr<u8> allocateRaw(const u64 bytes_);

	void freeRaw(const ptr<u8> address_);
}

PhysicsTempAllocator::PhysicsTempAllocator(const u64 blockBytes_) :
	_base(nullptr),
	_size(blockBytes_),
	_top(0uLL),
	_peak(0uLL),
	_overflowCount(0uLL),
	_stepOverflowCount(0uLL),
	_stepOverflowBytes(0uLL),
	_liveFallbacks(0uLL) {

	if (blockBytes_ == 0uLL) {
		::hg::panic("PhysicsTempAllocator: blockBytes must not be zero.");
	}

	_base = allocateRaw(blockBytes_);
}

PhysicsTempAllocator::~PhysicsTempAllocator() {
	::hg::assertrt(_top == 0uLL);
	::hg::assertrt(_liveFallbacks == 0uLL);
	freeRaw(_base);
}

ptr<void> PhysicsTempAllocator::Allocate(const u32 size_) {

	if (size_ == 0u) {
		return nullptr;
	}

	const auto aligned = static_cast<u64>(JPH::AlignUp(size_, JPH_RVECTOR_ALIGNMENT));
	if (_top + aligned > _size) {
		++_overflowCount;
		++_stepOverflowCount;
		_stepOverflowBytes += aligned;
		const auto fallback = allocateRaw(size_);
		if (fallback == nullptr) {
			::hg::panic("PhysicsTempAllocator: the heap fallback ran out of memory.");
		}

		++_liveFallbacks;
		return fallback;
	}

	auto* const address = std::next(_base, static_cast<std::ptrdiff_t>(_top));
	_top += aligned;
	_peak = std::max(_peak, _top);
	return address;
}

void PhysicsTempAllocator::Free(const ptr<void> address_, const u32 size_) {

	if (address_ == nullptr) {
		::hg::assertrt(size_ == 0u);
		return;
	}

	const auto address = static_cast<ptr<u8>>(address_);
	if (address < _base || address >= std::next(_base, static_cast<std::ptrdiff_t>(_size))) {
		--_liveFallbacks;
		freeRaw(address);
		return;
	}

	_top -= static_cast<u64>(JPH::AlignUp(size_, JPH_RVECTOR_ALIGNMENT));
	::hg::assertrt(std::next(_base, static_cast<std::ptrdiff_t>(_top)) == address);
}

void PhysicsTempAllocator::beginStep() noexcept {
	_stepOverflowCount = 0uLL;
	_stepOverflowBytes = 0uLL;
}

void PhysicsTempAllocator::endStep() {

	if (_stepOverflowCount == 0uLL) {
		return;
	}

	IM_CORE_WARNF(
		"Physics temp block ({} B) was full: {} allocations ({} B) fell back to the heap this step, {} in total.",
		_size,
		_stepOverflowCount,
		_stepOverflowBytes,
		_overflowCount
	);
}

u64 PhysicsTempAllocator::overflowCount() const noexcept {
	return _overflowCount;
}

u64 PhysicsTempAllocator::peakBytes() const noexcept {
	return _peak;
}

/**/

namespace {
	[[nodiscard]] ptr<u8> allocateRaw(const u64 bytes_) {
		if constexpr (JPH::TempAllocator::needs_aligned_allocate) {
			return static_cast<ptr<u8>>(JPH::AlignedAllocate(bytes_, JPH_RVECTOR_ALIGNMENT));
		} else {
			return static_cast<ptr<u8>>(JPH::Allocate(bytes_));
		}
	}

	void freeRaw(const ptr<u8> address_) {
		if constexpr (JPH::TempAllocator::needs_aligned_allocate) {
			JPH::AlignedFree(address_);
		} else {
			JPH::Free(address_);
		}
	}
}
