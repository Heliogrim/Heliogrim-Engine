#pragma once

#include "__fwd.hpp"
#include "TextureLikeObject.hpp"
#include "../API/__vkFwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	class Device;
}

namespace hg::engine::graphics {
	class TextureView final :
		public InheritMeta<TextureView, TextureLikeObject> {
	public:
		friend class ::hg::engine::graphics::Texture;

	public:
		using this_type = TextureView;

	protected:
		TextureView(
			non_owning_rptr<Texture> owner_,
			math::uivec2 layers_,
			math::Extent3u32 extent_,
			math::uivec2 mipLevels_
		);

	public:
		TextureView(cref<this_type>) = delete;

		TextureView(mref<this_type>) noexcept = delete;

	public:
		~TextureView() override;

	public:
		ref<this_type> operator=(cref<this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) noexcept = delete;

	private:
		non_owning_rptr<Texture> _owner;

	public:
		[[nodiscard]] const non_owning_rptr<const Texture> owner() const noexcept;

		[[nodiscard]] const non_owning_rptr<Texture> owner() noexcept;

	private:
		math::uivec2 _layers;

	public:
		[[nodiscard]] math::uivec2::value_type baseLayer() const noexcept;

		[[nodiscard]] math::uivec2::value_type layers() const noexcept;

	private:
		math::Extent3u32 _extent;

	public:
		[[nodiscard]] math::Extent3u32::off_type offsetX() const noexcept;

		[[nodiscard]] math::Extent3u32::off_type offsetY() const noexcept;

		[[nodiscard]] math::Extent3u32::off_type offsetZ() const noexcept;

		[[nodiscard]] math::uivec3 extent() const noexcept;

		[[nodiscard]] math::Extent3u32::value_type width() const noexcept;

		[[nodiscard]] math::Extent3u32::value_type height() const noexcept;

		[[nodiscard]] math::Extent3u32::value_type depth() const noexcept;

	public:
		[[nodiscard]] math::vec2 minSt() const noexcept;

		[[nodiscard]] math::vec2 maxSt() const noexcept;

	private:
		math::uivec2 _mipLevels;

	public:
		[[nodiscard]] math::uivec2::value_type minMipLevel() const noexcept;

		[[nodiscard]] math::uivec2::value_type mipLevels() const noexcept;

		[[nodiscard]] math::uivec2::value_type maxMipLevel() const noexcept;

	private:
	public:
		_::VkImageView _vkImageView;

	public:
		/**
		 * Device the view was built with, destroys the view
		 */
		sptr<Device> _vkDevice;
	};
}
