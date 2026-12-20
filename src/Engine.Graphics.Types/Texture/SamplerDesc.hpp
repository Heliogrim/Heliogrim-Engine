#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/**
	 * Value description of a sampler; the device caches one vk sampler per distinct desc.
	 *
	 * @details Zero-initialized members map to the first enumerator (nearest / repeat / opaque-black float border).
	 */
	struct SamplerDesc {
		::vk::Filter minFilter {};
		::vk::Filter magFilter {};
		::vk::SamplerMipmapMode mipmapMode {};
		::vk::SamplerAddressMode addressU {};
		::vk::SamplerAddressMode addressV {};
		::vk::SamplerAddressMode addressW {};
		float mipLodBias = 0.F;
		/** 0 disables anisotropic filtering */
		float maxAnisotropy = 0.F;
		Opt<::vk::CompareOp> compare {};
		float minLod = 0.F;
		float maxLod = 0.F;
		::vk::BorderColor border {};

		/** Defaulted `==` is deleted through Opt's templated comparison; defined in the .cpp. */
		[[nodiscard]] bool operator==(ref<const SamplerDesc> other_) const noexcept;
	};
}

namespace std {
	template <>
	struct hash<::hg::engine::graphics::SamplerDesc> {
		[[nodiscard]] std::size_t operator()(::hg::ref<const ::hg::engine::graphics::SamplerDesc> desc_) const noexcept;
	};
}
