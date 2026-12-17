#pragma once

#include "../vkinc.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg::engine::graphics {
	class TextureSampler :
		public InheritBase<TextureSampler> {
	public:
		TextureSampler() noexcept;

		~TextureSampler() noexcept override;

		void setup(cref<sptr<Device>> device_);

		void destroy();

	private:
		sptr<Device> _device;

	private:
		float _anisotropy;

	public:
		[[nodiscard]] float anisotropy() const noexcept;

		[[nodiscard]] float& anisotropy() noexcept;

	private:
		u8 _lods;

	public:
		[[nodiscard]] u8 lods() const noexcept;

		[[nodiscard]] u8& lods() noexcept;

	private:
		vk::Filter _magnification;

	public:
		[[nodiscard]] vk::Filter magnification() const noexcept;

		[[nodiscard]] ref<vk::Filter> magnification() noexcept;

	private:
		vk::Filter _minification;

	public:
		[[nodiscard]] vk::Filter minification() const noexcept;

		[[nodiscard]] ref<vk::Filter> minification() noexcept;

	private:
		vk::SamplerMipmapMode _mipMode;

	public:
		[[nodiscard]] ref<vk::SamplerMipmapMode> mipMode() noexcept;

	private:
		vk::SamplerAddressMode _addressModeU;
		vk::SamplerAddressMode _addressModeV;
		vk::SamplerAddressMode _addressModeW;

	public:
		[[nodiscard]] vk::SamplerAddressMode addressModeU() const noexcept;

		[[nodiscard]] vk::SamplerAddressMode& addressModeU() noexcept;

		[[nodiscard]] vk::SamplerAddressMode addressModeV() const noexcept;

		[[nodiscard]] vk::SamplerAddressMode& addressModeV() noexcept;

		[[nodiscard]] vk::SamplerAddressMode addressModeW() const noexcept;

		[[nodiscard]] vk::SamplerAddressMode& addressModeW() noexcept;

	private:
		vk::BorderColor _borderColor;

	public:
		[[nodiscard]] vk::BorderColor& borderColor() noexcept;

	private:
		vk::Sampler _vkSampler;

	public:
		[[nodiscard]] const vk::Sampler& vkSampler() const noexcept;
	};
}
