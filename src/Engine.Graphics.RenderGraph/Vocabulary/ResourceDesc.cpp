#include "ResourceDesc.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] bool overlapsRange(ref<const Range> left_, ref<const Range> right_) noexcept;
}

ResourceView hg::engine::render::graph::whole(const ResourceHandle handle_) noexcept {
	return ResourceView {
		.handle = handle_,
		.mips = Range { 0, Range::remaining },
		.layers = Range { 0, Range::remaining },
		.aspect = vk::ImageAspectFlagBits::eColor | vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil
	};
}

bool hg::engine::render::graph::isDepthStencil(const vk::Format format_) noexcept {
	switch (format_) {
		case vk::Format::eD16Unorm:
		case vk::Format::eX8D24UnormPack32:
		case vk::Format::eD32Sfloat:
		case vk::Format::eS8Uint:
		case vk::Format::eD16UnormS8Uint:
		case vk::Format::eD24UnormS8Uint:
		case vk::Format::eD32SfloatS8Uint: return true;
		default: return false;
	}
}

vk::ImageAspectFlags hg::engine::render::graph::aspectsOf(const vk::Format format_, ref<const ResourceView> view_) noexcept {
	auto aspect = view_.aspect;
	if (not isDepthStencil(format_)) {
		aspect &= vk::ImageAspectFlagBits::eColor;

	} else if (format_ == vk::Format::eS8Uint) {
		aspect &= vk::ImageAspectFlagBits::eStencil;

	} else if (view_.aspect & vk::ImageAspectFlagBits::eColor) {
		aspect &= vk::ImageAspectFlagBits::eDepth;

	} else {
		aspect &= vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil;
	}

	return aspect;
}

bool hg::engine::render::graph::overlaps(ref<const ResourceView> left_, ref<const ResourceView> right_) noexcept {
	return left_.handle == right_.handle
		&& overlapsRange(left_.mips, right_.mips)
		&& overlapsRange(left_.layers, right_.layers)
		&& (left_.aspect & right_.aspect) != vk::ImageAspectFlags {};
}

SizeRule hg::engine::render::graph::fixedSize(const u64 bytes_) noexcept {
	return SizeRule {
		.mode = SizeRule::Mode::eFixed, .bytes = bytes_, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
	};
}

math::uivec3 hg::engine::render::graph::resolve(ref<const ExtentRule> rule_, ref<const TargetExtent> target_) noexcept {
	if (rule_.mode == ExtentRule::Mode::eFixed) {
		return rule_.fixed;
	}

	// A negative, NaN or oversized scale is rejected by validation; here it clamps instead of wrapping.
	const auto scaled = [&](const u32 v_) {
		const auto value = std::isfinite(rule_.scale) && rule_.scale > 0.F ? static_cast<double>(v_) * rule_.scale : 1.0;
		return static_cast<u32>(std::clamp(std::round(value), 1.0, static_cast<double>(std::numeric_limits<u32>::max())));
	};

	return math::uivec3 { scaled(target_.extent.x), scaled(target_.extent.y), scaled(target_.extent.z) };
}

u64 hg::engine::render::graph::resolve(ref<const SizeRule> rule_, const u64 count_) noexcept {
	// Saturates instead of wrapping, so an oversized rule fails the allocation rather than getting a tiny buffer
	constexpr auto mul = [](const u64 lhs_, const u64 rhs_) noexcept {
		return rhs_ != 0uLL && lhs_ > std::numeric_limits<u64>::max() / rhs_ ? std::numeric_limits<u64>::max() : lhs_ * rhs_;
	};

	switch (rule_.mode) {
		case SizeRule::Mode::eFixed: {
			return rule_.bytes;
		}
		case SizeRule::Mode::ePerTargetPixel:
		case SizeRule::Mode::ePerTargetTile: {
			return mul(rule_.stride, count_);
		}
		case SizeRule::Mode::eSceneCount: {
			auto cap = std::max<u64>(rule_.capacity, 1uLL);
			// A growth of at most one (or NaN) cannot outgrow the count, size to it directly; validation rejects the rule.
			if (not(rule_.growth > 1.F)) {
				return mul(rule_.stride, std::max(cap, count_));
			}

			while (cap < count_) {
				const auto grown = static_cast<double>(cap) * rule_.growth;
				// 2^64 as double: anything at or above it (or infinite) would overflow the cast.
				cap = grown >= 18446744073709551616.0 ? count_ : std::max<u64>(cap + 1uLL, static_cast<u64>(grown));
			}

			return mul(rule_.stride, cap);
		}
	}

	return 0uLL;
}

bool hg::engine::render::graph::compatible(ref<const ImageDesc> left_, ref<const ImageDesc> right_) noexcept {
	if (left_.format != right_.format || left_.samples != right_.samples || left_.layers != right_.layers
		|| left_.mips != right_.mips || left_.extent.mode != right_.extent.mode) {
		return false;
	}

	// Relative extents resolve equal for every target exactly when the scales match.
	return left_.extent.mode == ExtentRule::Mode::eFixed ?
		left_.extent.fixed == right_.extent.fixed :
		left_.extent.scale == right_.extent.scale;
}

/**/

namespace {
	[[nodiscard]] bool overlapsRange(ref<const Range> left_, ref<const Range> right_) noexcept {
		const auto end = [](ref<const Range> r_) {
			return r_.count == Range::remaining ? std::numeric_limits<u64>::max() : u64 { r_.first } + r_.count;
		};

		return left_.first < end(right_) && right_.first < end(left_);
	}
}
