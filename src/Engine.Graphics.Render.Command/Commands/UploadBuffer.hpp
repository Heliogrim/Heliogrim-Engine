#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::cmd {
	/**
	 * Copies packed CPU bytes into regions of a buffer through the frame's upload arena.
	 * The spans are not owned: regions and bytes must outlive translation of the frame.
	 */
	class UploadBufferRCmd final :
		public RenderCommand {
	public:
		UploadBufferRCmd(
			const graph::ResourceHandle dst_,
			const std::span<const graphics::BufferRegion> regions_,
			const std::span<const std::byte> bytes_
		) noexcept :
			dst(dst_),
			regions(regions_),
			bytes(bytes_) {}

	public:
		graph::ResourceHandle dst;
		std::span<const graphics::BufferRegion> regions;
		/* packed in region order */
		std::span<const std::byte> bytes;
	};
}
