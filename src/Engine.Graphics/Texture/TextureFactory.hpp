#pragma once

#include "SparseTexture.hpp"
#include "Texture.hpp"
#include "../vkinc.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	struct TextureBuildPayload {
		/**
		 * Extent ( Width | Height | Depth )
		 */
		math::uivec3 extent { 0uL };

		TextureFormat format = TextureFormat::eUndefined;

		u32 mipLevels = { 1 };

		TextureType type = TextureType::eUndefined;

		vk::ImageAspectFlags vkAspect;
		vk::ImageUsageFlags vkUsage;

		vk::MemoryPropertyFlags vkMemoryFlags;
		vk::SharingMode vkSharing;

		explicit operator bool() const;
	};

	struct SparseTextureBuildPayload {
		u32 layers;

		/**
		 * Extent ( Width | Height | Depth )
		 */
		math::uivec3 extent;

		TextureFormat format = TextureFormat::eUndefined;

		/**
		 * Mip Levels to use [min, max)
		 */
		math::uivec2 mipLevels;

		TextureType type = TextureType::eUndefined;

		vk::ImageAspectFlags vkAspect;
		vk::ImageUsageFlags vkUsage;

		vk::MemoryPropertyFlags vkMemoryFlags;
		vk::SharingMode vkSharing;

		explicit operator bool() const;
	};

	struct TextureViewBuildOptions {
		/**
		 * Range of layers `[min, max)`
		 */
		math::ivec2 layers = { -1L, -1L };

		/**
		 * Texture View Type
		 *
		 * @note TextureType used for the internal view has to be compatible with the underlying texture type
		 *
		 *  | Texture Type  | Compatible View Types
		 *  | ------------- | ---------------------
		 *  | eUndefined    | `-`
		 *  | e2d           | e2d
		 *  | e2dArray      | e2d, e2dArray
		 *  | e3d           | e3d
		 *  | eCube         | eCube
		 * 
		 */
		TextureType type = TextureType::eUndefined;

		/**
		 * Range of mip levels `[min, max)`
		 */
		math::ivec2 mipLevels = { -1L, -1L };

		/*
		 * TODO: Check for support:
		 *  - sub-planar slices
		 *  - sub-resource range texture format
		 *  - multi-aspect textures
		 *
		 * TODO: Check for requirement:
		 *  - view dependent component swizzle
		 */
	};

	class TextureFactory {
	public:
		[[nodiscard]] static ptr<TextureFactory> get() {
			return TextureFactory::_instance;
		}

		static void destroy();

	protected:
		static ptr<TextureFactory> _instance;

		TextureFactory(cref<sptr<Device>> device_);

		virtual ~TextureFactory() noexcept;

	protected:
		sptr<Device> _device;

	public:
		[[nodiscard]] cref<sptr<Device>> device() const noexcept;

	public:
		[[nodiscard]] virtual Texture build(
			const TextureBuildPayload& payload_
		) const = 0;

		virtual Texture& buildView(
			Texture& texture_,
			TextureViewBuildOptions options_ = {}
		) const = 0;

		virtual ref<TextureView> buildView(
			ref<TextureView> texture_,
			TextureViewBuildOptions options_ = {}
		) const = 0;

		virtual ref<SparseTexture> buildView(
			ref<SparseTexture> texture_,
			TextureViewBuildOptions options_ = {}
		) const = 0;

		virtual ref<SparseTextureView> buildView(
			ref<SparseTextureView> texture_,
			TextureViewBuildOptions options_ = {}
		) const = 0;

		[[nodiscard]] virtual ptr<SparseTexture> buildVirtual(
			const SparseTextureBuildPayload& payload_
		) const = 0;
	};
}
