#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Command;
import Engine.Accel.Pass;
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
	struct BeginAccelerationPassStruct {
		nmpt<const accel::AccelerationPass> pass;
		nmpt<const graphics::Framebuffer> framebuffer;

		/**/

		// TODO: Rework
		Vector<vk::ClearValue> clearValues {};
	};

	struct BeginSubPassStruct {
		nmpt<const graphics::Framebuffer> framebuffer = nullptr;
	};

	struct RenderingAttachment {
		vk::ImageView view;
		vk::ImageLayout layout;
		vk::AttachmentLoadOp load;
		vk::AttachmentStoreOp store;
		vk::ClearValue clear {};
	};

	/** The minimum for `vkCmdBeginRendering`; resolved views, no framebuffer. */
	struct RenderingInfo {
		Vector<RenderingAttachment> colors;
		Opt<RenderingAttachment> depth {};
		vk::Rect2D area;
		u32 layers = 1uL;
	};

	/**
	 * One `vkCmdPipelineBarrier2`; resolved images and buffers, so the command bundle stays independent of the graph's
	 * `BarrierSet` (its views are handles). The executor performs that conversion.
	 */
	struct BarrierInfo {
		Vector<vk::ImageMemoryBarrier2> images;
		Vector<vk::BufferMemoryBarrier2> buffers;
	};
}
