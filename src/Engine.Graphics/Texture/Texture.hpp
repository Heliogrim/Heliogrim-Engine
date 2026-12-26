#pragma once


#include "__fwd.hpp"
#include "TextureBuffer.hpp"
#include "TextureObject.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Types;
#endif

namespace hg::engine::graphics {
	class Texture :
		public InheritMeta<Texture, TextureObject> {
	public:
		using value_type = Texture;
		using reference_type = Texture&;
		using const_reference_type = const Texture&;

	public:
		/**
		 * Default constructor
		 */
		Texture() noexcept;

		/**
		 * Copy Constructor
		 */
		Texture(cref<value_type>) = delete;

		/**
		 * Move Constructor
		 *
		 * @param [in,out] other_ The other.
		 */
		Texture(value_type&& other_) noexcept;

		/**
		 * Destructor
		 */
		~Texture() override;

		/**
		 * Copy assignment operator
		 *
		 * @returns A reference to this.
		 */
		Texture& operator=(cref<value_type>) = delete;

		/**
		 * Move assignment operator
		 *
		 * @param [in,out] other_ The other.
		 *
		 * @returns A reference to this.
		 */
		Texture& operator=(value_type&& other_) noexcept;

		/**
		 * Cast that converts the given  to a bool
		 *
		 * @returns The result of the operation.
		 */
		explicit operator bool() const noexcept;

		/**
		 * Destroys this 
		 */
		void destroy();

	public:
		/**
		 * Create an sub-resource view of this texture
		 *
		 * @param layers_ The set of layers `[min, max]` to include
		 * @param extent_ The offset-ed sub-dimensions of the view
		 * @param mipLevels_ The set of mip levels `[min, max]` to include
		 */
		[[nodiscard]] uptr<TextureView> makeView(
			math::uivec2 layers_,
			math::Extent3u32 extent_,
			math::uivec2 mipLevels_
		);

	private:
		/**
		 * Buffer
		 */
		TextureBuffer _buffer;

	public:
		/**
		 * Gets a const reference to the buffer
		 *
		 * @returns A reference to a const texture::TextureBuffer.
		 */
		[[nodiscard]] const TextureBuffer& buffer() const noexcept;

		/**
		 * Gets a mutable reference to the buffer
		 *
		 * @returns A reference to a texture::TextureBuffer.
		 */
		[[nodiscard]] TextureBuffer& buffer() noexcept;

	protected:
		/**
		 * Extent
		 */
		math::uivec3 _extent;

	public:
		/**
		 * Gets the extent
		 *
		 * @returns A types::uivec3.
		 */
		[[nodiscard]] math::uivec3 extent() const noexcept;

		/**
		 * Gets the extent
		 */
		[[nodiscard]] math::uivec3& extent() noexcept;

		/**
		 * Gets the depth
		 *
		 * @returns A types::uivec3::value_type.
		 */
		[[nodiscard]] math::uivec3::value_type depth() const noexcept;

		/**
		 * Gets the height
		 *
		 * @returns A types::uivec3::value_type.
		 */
		[[nodiscard]] math::uivec3::value_type height() const noexcept;

		/**
		 * Gets the width
		 *
		 * @returns A types::uivec3::value_type.
		 */
		[[nodiscard]] math::uivec3::value_type width() const noexcept;

		/**
		 * Gets the amount of layers
		 *
		 * @return A types::uivec3::value_type.
		 */
		[[nodiscard]] math::uivec3::value_type layer() const noexcept;

	private:
		/**
		 * Format
		 */
		TextureFormat _format;

	public:
		/**
		 * Gets the format
		 *
		 * @returns The formatted value.
		 */
		[[nodiscard]] TextureFormat format() const noexcept;

		/**
		 * Gets the format
		 *
		 * @returns The formatted value.
		 */
		[[nodiscard]] TextureFormat& format() noexcept;

	private:
		/**
		 * Mip Levels
		 */
		u32 _mipLevels;

	public:
		/**
		 * Gets MIP-level
		 *
		 * @returns An u32.
		 */
		[[nodiscard]] u32 mipLevels() const noexcept;

		/**
		 * Gets mutable reference to Mip levels
		 *
		 * @returns A reference to an u32.
		 */
		[[nodiscard]] u32& mipLevels() noexcept;

	private:
		/**
		 * Texture Type
		 */
		TextureType _type;

	public:
		/**
		 * Gets the type
		 *
		 * @returns A texture::TextureType.
		 */
		[[nodiscard]] TextureType type() const noexcept;

		/**
		 * Gets the type
		 *
		 * @returns A reference to a texture::TextureType.
		 */
		[[nodiscard]] TextureType& type() noexcept;

	private:
		/**
		 * View
		 */
		VkImageView _view = nullptr;

	public:
		/**
		 * Vk view
		 *
		 * @returns The vk::ImageView.
		 */
		[[nodiscard]] vk::ImageView vkView() const noexcept;

		/**
		 * Vk view
		 *
		 * @returns A reference to the VkImageView.
		 */
		[[nodiscard]] ref<VkImageView> vkView() noexcept;
	};
}
