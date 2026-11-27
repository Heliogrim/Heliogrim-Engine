#include "SamplerDesc.hpp"

using namespace hg::engine::graphics;
using namespace hg;

// Update == and hash when adding a field.
static_assert(sizeof(SamplerDesc) == 56uz);

bool SamplerDesc::operator==(ref<const SamplerDesc> other_) const noexcept {
	return minFilter == other_.minFilter && magFilter == other_.magFilter && mipmapMode == other_.mipmapMode
		&& addressU == other_.addressU && addressV == other_.addressV && addressW == other_.addressW
		&& mipLodBias == other_.mipLodBias && maxAnisotropy == other_.maxAnisotropy
		&& compare.has_value() == other_.compare.has_value()
		&& (not compare.has_value() || *compare == *other_.compare)
		&& minLod == other_.minLod && maxLod == other_.maxLod && border == other_.border;
}

std::size_t std::hash<SamplerDesc>::operator()(::hg::ref<const SamplerDesc> desc_) const noexcept {
	auto seed = std::size_t {};
	const auto mix = [&seed](const std::size_t value_) noexcept {
		seed ^= value_ + 0x9e3779b97f4a7c15uz + (seed << 6uz) + (seed >> 2uz);
	};

	mix(static_cast<std::size_t>(desc_.minFilter));
	mix(static_cast<std::size_t>(desc_.magFilter));
	mix(static_cast<std::size_t>(desc_.mipmapMode));
	mix(static_cast<std::size_t>(desc_.addressU));
	mix(static_cast<std::size_t>(desc_.addressV));
	mix(static_cast<std::size_t>(desc_.addressW));
	mix(std::hash<float> {}(desc_.mipLodBias));
	mix(std::hash<float> {}(desc_.maxAnisotropy));
	mix(desc_.compare.has_value() ? static_cast<std::size_t>(*desc_.compare) + 1uz : 0uz);
	mix(std::hash<float> {}(desc_.minLod));
	mix(std::hash<float> {}(desc_.maxLod));
	mix(static_cast<std::size_t>(desc_.border));
	return seed;
}
