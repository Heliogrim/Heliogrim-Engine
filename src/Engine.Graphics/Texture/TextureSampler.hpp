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
		/**
		 * Default constructor
		 */
		TextureSampler() noexcept;

		/**
		 * Destructor
		 */
		~TextureSampler() noexcept override;

		/**
		 * Setups with given device
		 *
		 * @param  device_ The device.
		 */
		void setup(cref<sptr<Device>> device_);

		/**
		 * Destroys this 
		 */
		void destroy();

	private:
		/**
		 * Device
		 */
		sptr<Device> _device;

	private:
		/**
		 * Anisotropy
		 */
		float _anisotropy;

	public:
		/**
		 * Gets the anisotropy
		 *
		 * @returns A float.
		 */
		[[nodiscard]] float anisotropy() const noexcept;

		/**
		 * Gets the anisotropy
		 *
		 * @returns A reference to the float.
		 */
		[[nodiscard]] float& anisotropy() noexcept;

	private:
		/**
		 * Lod's
		 */
		u8 _lods;

	public:
		/**
		 * Gets the lod count
		 *
		 * @returns An u8.
		 */
		[[nodiscard]] u8 lods() const noexcept;

		/**
		 * Gets the lod count
		 *
		 * @returns A reference to an u8.
		 */
		[[nodiscard]] u8& lods() noexcept;

	private:
		/**
		 * Magnification
		 */
		vk::Filter _magnification;

	public:
		/**
		 * Gets the magnification
		 *
		 * @returns A vk::Filter.
		 */
		[[nodiscard]] vk::Filter magnification() const noexcept;

		[[nodiscard]] ref<vk::Filter> magnification() noexcept;

	private:
		/**
		 * Minification
		 */
		vk::Filter _minification;

	public:
		/**
		 * Gets the minification
		 *
		 * @returns A vk::Filter.
		 */
		[[nodiscard]] vk::Filter minification() const noexcept;

		[[nodiscard]] ref<vk::Filter> minification() noexcept;

	private:
		/**
		 * Mip Mode
		 */
		vk::SamplerMipmapMode _mipMode;

	public:
		/**
		 * Sampler Mipmap Mode
		 *
		 * @returns A reference to the vk::SamplerMipmapMode.
		 */
		[[nodiscard]] ref<vk::SamplerMipmapMode> mipMode() noexcept;

	private:
		/**
		 * Addressing
		 */
		vk::SamplerAddressMode _addressModeU;
		vk::SamplerAddressMode _addressModeV;
		vk::SamplerAddressMode _addressModeW;

	public:
		/**
		 * Address mode u
		 *
		 * @returns A vk::SamplerAddressMode.
		 */
		[[nodiscard]] vk::SamplerAddressMode addressModeU() const noexcept;

		/**
		 * Address mode u
		 *
		 * @returns A reference to a vk::SamplerAddressMode.
		 */
		[[nodiscard]] vk::SamplerAddressMode& addressModeU() noexcept;

		/**
		 * Address mode v
		 *
		 * @returns A vk::SamplerAddressMode.
		 */
		[[nodiscard]] vk::SamplerAddressMode addressModeV() const noexcept;

		/**
		 * Address mode v
		 *
		 * @returns A reference to a vk::SamplerAddressMode.
		 */
		[[nodiscard]] vk::SamplerAddressMode& addressModeV() noexcept;

		/**
		 * Address mode w
		 *
		 * @returns A vk::SamplerAddressMode.
		 */
		[[nodiscard]] vk::SamplerAddressMode addressModeW() const noexcept;

		/**
		 * Address mode w
		 *
		 * @returns A reference to a vk::SamplerAddressMode.
		 */
		[[nodiscard]] vk::SamplerAddressMode& addressModeW() noexcept;

	private:
		/**
		 * Border
		 */
		vk::BorderColor _borderColor;

	public:
		[[nodiscard]] vk::BorderColor& borderColor() noexcept;

	private:
		/**
		 * Vulkan API
		 */
		vk::Sampler _vkSampler;

	public:
		[[nodiscard]] const vk::Sampler& vkSampler() const noexcept;
	};
}
