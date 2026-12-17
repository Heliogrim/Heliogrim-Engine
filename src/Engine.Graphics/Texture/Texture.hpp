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
		Texture() noexcept;

		Texture(cref<value_type>) = delete;

		Texture(value_type&& other_) noexcept;

		~Texture() override;

		Texture& operator=(cref<value_type>) = delete;

		/**
		 * Move assignment operator
		 *
		 * @param [in,out] other_ The other.
		 *
		 * @returns A reference to this.
		 */
		Texture& operator=(value_type&& other_) noexcept;

		explicit operator bool() const noexcept;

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
		TextureBuffer _buffer;

	public:
		[[nodiscard]] const TextureBuffer& buffer() const noexcept;

		[[nodiscard]] TextureBuffer& buffer() noexcept;

	protected:
		math::uivec3 _extent;

	public:
		[[nodiscard]] math::uivec3 extent() const noexcept;

		[[nodiscard]] math::uivec3& extent() noexcept;

		[[nodiscard]] math::uivec3::value_type depth() const noexcept;

		[[nodiscard]] math::uivec3::value_type height() const noexcept;

		[[nodiscard]] math::uivec3::value_type width() const noexcept;

		[[nodiscard]] math::uivec3::value_type layer() const noexcept;

	private:
		TextureFormat _format;

	public:
		[[nodiscard]] TextureFormat format() const noexcept;

		[[nodiscard]] TextureFormat& format() noexcept;

	private:
		u32 _mipLevels;

	public:
		[[nodiscard]] u32 mipLevels() const noexcept;

		[[nodiscard]] u32& mipLevels() noexcept;

	private:
		TextureType _type;

	public:
		[[nodiscard]] TextureType type() const noexcept;

		[[nodiscard]] TextureType& type() noexcept;

	private:
		VkImageView _view = nullptr;

	public:
		[[nodiscard]] vk::ImageView vkView() const noexcept;

		[[nodiscard]] ref<VkImageView> vkView() noexcept;
	};
}
