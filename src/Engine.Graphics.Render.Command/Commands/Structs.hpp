#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Command;
import Engine.Accel.Pass;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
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
		graph::ResourceView view;
		vk::ImageLayout layout;
		vk::AttachmentLoadOp load;
		vk::AttachmentStoreOp store;
		vk::ClearValue clear {};
	};

	/**
	 * The minimum for `vkCmdBeginRendering`; graph views resolved by the translator, no framebuffer.
	 * `colors` is read during the `beginRendering` call only: the command copies it.
	 */
	struct RenderingInfo {
		std::span<const RenderingAttachment> colors;
		Opt<RenderingAttachment> depth {};
		vk::Rect2D area;
		u32 layers = 1uL;
		/** Multiview: bit i renders view i; when non-zero, Vulkan ignores `layers`. */
		u32 viewMask = 0uL;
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
