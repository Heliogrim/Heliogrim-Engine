#pragma once

#include <Engine.Accel.Pass/__fwd.hpp>
#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::graphics {
	class Framebuffer {
	public:
		/**
		 * Constructor
		 *
		 * @param  device_ The device.
		 */
		Framebuffer(cref<sptr<Device>> device_);

		/**
		 * Copy constructor
		 */
		Framebuffer(cref<Framebuffer>) = delete;

		/**
		 * Move Constructor
		 *
		 * @param  other_ The other.
		 */
		Framebuffer(mref<Framebuffer> other_) noexcept;

		/**
		 * Destructor
		 */
		~Framebuffer() noexcept;

		/**
		 * Destroys this
		 */
		void destroy();

		/**
		 * Setups this
		 */
		void setup();

	private:
		Vector<smr<TextureLikeObject>> _attachments;

	public:
		void addAttachment(mref<smr<TextureLikeObject>> textureLikeObject_);

		[[nodiscard]] cref<Vector<smr<TextureLikeObject>>> attachments() const noexcept;

	private:
		/**
		 * Extent
		 */
		math::uivec2 _extent;
		u32 _layer;

	public:
		/**
		 * Gets the extent
		 *
		 * @returns A cref&lt;math::uivec2&gt;
		 */
		[[nodiscard]] cref<math::uivec2> extent() const noexcept;

		/**
		 * Gets the width
		 *
		 * @returns An u32.
		 */
		[[nodiscard]] u32 width() const noexcept;

		/**
		 * Gets the height
		 *
		 * @returns An u32.
		 */
		[[nodiscard]] u32 height() const noexcept;

		[[nodiscard]] u32 layer() const noexcept;

		/**
		 * Sets an extent
		 *
		 * @param  extent_ The extent.
		 */
		void setExtent(cref<math::uivec2> extent_) noexcept;

		void setLayer(u32 layer_) noexcept;

	private:
		/**
		 * Device
		 */
		sptr<Device> _device;

	public:
		/**
		 * Gets the device
		 *
		 * @returns A const.
		 */
		[[nodiscard]] cref<sptr<Device>> device() const noexcept;

	private:
		/**
		 * Render Pass
		 */
		smr<const accel::AccelerationPass> _renderPass;

	public:
		[[nodiscard]] cref<smr<const accel::AccelerationPass>> renderPass() const noexcept;

		void setRenderPass(mref<smr<const accel::AccelerationPass>> renderPass_);

	private:
		/**
		 * Vulkan API
		 */
		vk::Framebuffer _vkFramebuffer;

	public:
		/**
		 * Gets the framebuffer
		 *
		 * @returns A reference to a const vk::Framebuffer.
		 */
		[[nodiscard]] const vk::Framebuffer& vkFramebuffer() const noexcept;

		/**
		 * Cast that converts this to a vk::Framebuffer
		 *
		 * @returns The result of the operation.
		 */
		operator vk::Framebuffer() const noexcept;
	};
}
