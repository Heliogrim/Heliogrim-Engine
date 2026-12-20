#include "VkDescriptorArena.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import std;

using namespace hg::driver::vk;
using namespace hg;

namespace {
	inline constexpr auto startSets = 64uL;
	inline constexpr auto startDescriptors = 128uL;
}

VkDescriptorArena::VkDescriptorArena(ref<const ::vk::Device> device_) :
	_device(device_) {
	grow(0uL, {});
}

VkDescriptorArena::VkDescriptorArena(mref<this_type> other_) noexcept :
	_device(std::exchange(other_._device, nullptr)),
	_pools(std::move(other_._pools)),
	_maxSets(std::move(other_._maxSets)),
	_share(std::move(other_._share)),
	_current(std::exchange(other_._current, 0uz)),
	_createFlags(other_._createFlags),
	_nextScale(other_._nextScale),
	_failedAttempts(other_._failedAttempts) {
	other_._pools.clear();
}

VkDescriptorArena::~VkDescriptorArena() {
	destroy();
}

ref<VkDescriptorArena> VkDescriptorArena::operator=(mref<this_type> other_) noexcept {
	if (this != std::addressof(other_)) {
		destroy();
		_device = std::exchange(other_._device, nullptr);
		_pools = std::move(other_._pools);
		other_._pools.clear();
		_maxSets = std::move(other_._maxSets);
		other_._maxSets.clear();
		_share = std::move(other_._share);
		other_._share.clear();
		_createFlags = other_._createFlags;
		_current = std::exchange(other_._current, 0uz);
		_nextScale = other_._nextScale;
		_failedAttempts = other_._failedAttempts;
	}

	return *this;
}

void VkDescriptorArena::grow(const u32 minSets_, ref<const VkDescriptorDemand> demand_) {
	const auto maxSets = std::max(startSets * _nextScale, minSets_ == 0uL ? 0uL : std::bit_ceil(minSets_));
	constexpr auto defaultShare = startDescriptors / startSets;
	// Per type: the default share for every set, plus the requesting sets' own arrays (u64, so it cannot wrap).
	const auto countOf = [&](const std::size_t type_) {
		const auto total = static_cast<u64>(maxSets) * defaultShare + static_cast<u64>(minSets_) * demand_[type_];
		if (total > std::numeric_limits<u32>::max()) {
			throw ::vk::SystemError(
				::vk::make_error_code(::vk::Result::eErrorUnknown),
				"VkDescriptorArena::grow: descriptor count exceeds u32"
			);
		}
		return static_cast<u32>(total);
	};
	const auto sizes = std::array<::vk::DescriptorPoolSize, 6> {
		::vk::DescriptorPoolSize { ::vk::DescriptorType::eSampledImage, countOf(0uz) },
		::vk::DescriptorPoolSize { ::vk::DescriptorType::eSampler, countOf(1uz) },
		::vk::DescriptorPoolSize { ::vk::DescriptorType::eCombinedImageSampler, countOf(2uz) },
		::vk::DescriptorPoolSize { ::vk::DescriptorType::eUniformBuffer, countOf(3uz) },
		::vk::DescriptorPoolSize { ::vk::DescriptorType::eStorageBuffer, countOf(4uz) },
		::vk::DescriptorPoolSize { ::vk::DescriptorType::eStorageImage, countOf(5uz) },
	};
	auto share = demand_;
	for (auto& count : share) {
		count = std::max(count, static_cast<u32>(defaultShare));
	}

	// Reserved first so a failing push_back cannot leak the new pool.
	_pools.reserve(_pools.size() + 1uz);
	_maxSets.reserve(_maxSets.size() + 1uz);
	_share.reserve(_share.size() + 1uz);

	const auto info = ::vk::DescriptorPoolCreateInfo { {}, maxSets, sizes };
	_createFlags = static_cast<u32>(static_cast<VkDescriptorPoolCreateFlags>(info.flags));
	_pools.push_back(::vk::Device { _device }.createDescriptorPool(info));
	_maxSets.push_back(maxSets);
	_share.push_back(share);
	_current = _pools.size() - 1uz;
	_nextScale = std::max(_nextScale * 2uL, maxSets / startSets * 2uL);
}

void VkDescriptorArena::destroy() noexcept {
	for (const auto pool : _pools) {
		::vk::Device { _device }.destroyDescriptorPool(pool);
	}

	_pools.clear();
	_maxSets.clear();
	_share.clear();
}

void VkDescriptorArena::allocate(
	std::span<const VkDescriptorSetLayout> layouts_,
	std::span<VkDescriptorSet> out_,
	ref<const VkDescriptorDemand> demand_
) {
	assert(layouts_.size() == out_.size());
	const auto count = static_cast<u32>(layouts_.size());
	auto fresh = false;
	const auto tooSmall = [&](const std::size_t pool_) {
		return _maxSets[pool_] < count || std::ranges::any_of(std::views::iota(0uz, demand_.size()), [&](const auto t_) { return _share[pool_][t_] < demand_[t_]; });
	};

	for (;;) {
		// Pools too small for the request are skipped without trying, which validation would flag.
		while (tooSmall(_current) && _current + 1uz < _pools.size()) {
			++_current;
		}

		if (tooSmall(_current)) {
			grow(count, demand_);
			fresh = true;
		}

		const auto info = ::vk::DescriptorSetAllocateInfo {
			_pools[_current],
			count,
			reinterpret_cast<const ::vk::DescriptorSetLayout*>(layouts_.data())
		};
		const auto result = ::vk::Device { _device }.allocateDescriptorSets(
			std::addressof(info),
			reinterpret_cast<::vk::DescriptorSet*>(out_.data())
		);

		if (result == ::vk::Result::eSuccess) {
			return;
		}

		++_failedAttempts;

		// A fresh pool sized for the request failing too means the layouts use a type the pool does not carry.
		if (
			fresh ||
			(result != ::vk::Result::eErrorOutOfPoolMemory && result != ::vk::Result::eErrorFragmentedPool)
		) {
			throw ::vk::SystemError(::vk::make_error_code(result), "VkDescriptorArena::allocate");
		}

		// Prefer a pool kept by reset() before creating a bigger one.
		if (_current + 1uz < _pools.size()) {
			++_current;

		} else {
			grow(count, demand_);
			fresh = true;
		}
	}
}

void VkDescriptorArena::reset() {
	for (const auto pool : _pools) {
		::vk::Device { _device }.resetDescriptorPool(pool);
	}

	_current = 0uz;
}

std::size_t VkDescriptorArena::poolCount() const noexcept {
	return _pools.size();
}

std::size_t VkDescriptorArena::failedAttempts() const noexcept {
	return _failedAttempts;
}

u32 VkDescriptorArena::poolCreateFlags() const noexcept {
	return _createFlags;
}
