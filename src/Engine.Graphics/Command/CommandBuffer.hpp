#pragma once

#include "CommandPool.hpp"
#include "../vkinc.hpp"
#include "../Buffer/Buffer.hpp"
#include "../Buffer/SparseBuffer.hpp"
#include "../Texture/TextureBuffer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
#endif

namespace hg::engine::graphics {
	class CommandBuffer {
	protected:
		friend class ::hg::engine::graphics::CommandPool;

		/**
		 * Constructor
		 *
		 * @param  pool_ The pool.
		 * @param  vkCmd_ The vk command.
		 * @param  faf_ Flag for Fire-And-Forget command buffers.
		 */
		CommandBuffer(ptr<CommandPool> pool_, const vk::CommandBuffer& vkCmd_, bool faf_ = false) noexcept;

	public:
		CommandBuffer(cref<CommandBuffer>) = delete;

		CommandBuffer(mref<CommandBuffer> other_) noexcept;

		/**
		 * Destructor
		 */
		constexpr ~CommandBuffer() noexcept = default;

	protected:
		u8 _initialized : 1;
		u8 _recording : 1;
		u8 _valid : 1;
		u8 _faf : 1;
		u8 _root : 1;

	public:
		/**
		 * Begins recording
		 */
		void begin(vk::CommandBufferInheritanceInfo* = nullptr);

		void bindDescriptor(std::span<const vk::DescriptorSet> descriptors_);

		void bindDescriptor(const u32 id_, cref<vk::DescriptorSet> descriptor_);

		void pushConstants(const vk::ShaderStageFlags stages_, const u32 offset_, const u32 size_, const ptr<const void> data_);

		/**
		 * Bind index buffer
		 *
		 * @param  buffer_ The buffer.
		 * @param  offset_ The offset.
		 */
		void bindIndexBuffer(const IndexBuffer& buffer_, u64 offset_);

		/**
		 * Bind index buffer
		 *
		 * @param  buffer_ The buffer to bind.
		 * @param  offset_ The offset into the buffer.
		 */
		void bindIndexBuffer(const ptr<const SparseBuffer> buffer_, u64 offset_);

		void bindIndexBuffer(const ptr<const SparseBufferView> bufferView_);

		void bindIndexBuffer(cref<IndexBufferView> indexBufferView_);

	public:
		/**
		 * Pipeline
		 */
		vk::PipelineLayout _pipelineLayout;
		vk::PipelineBindPoint _pipelineBindPoint;

	public:
		void bindVertexBuffer(const u32 index_, cref<VertexBufferView> vertexBufferView_);

		/**
		 * Blits
		 *
		 * @param 		   blit_ The blit.
		 * @param [in,out] src_ Source for the.
		 * @param [in,out] dst_ Destination for the.
		 */
		void blit(vk::ImageBlit blit_, TextureBuffer& src_, TextureBuffer& dst_);

		/**
		 * Copies the buffer
		 *
		 * @param 		   src_ Source for the.
		 * @param [in,out] dst_ Destination for the.
		 * @param 		   region_ The region.
		 */
		void copyBuffer(const Buffer& src_, Buffer& dst_, const vk::BufferCopy& region_);

		/**
		 * Copies the buffer to image
		 *
		 * @param 		   src_ Source for the.
		 * @param [in,out] dst_ Destination for the.
		 * @param 		   region_ The region.
		 */
		void copyBufferToImage(const Buffer& src_, TextureBuffer& dst_, const vk::BufferImageCopy& region_);

		/**
		 * Copies the image
		 *
		 * @param 		   src_ Source for the.
		 * @param [in,out] dst_ Destination for the.
		 * @param 		   region_ The copy.
		 */
		void copyImage(const TextureBuffer& src_, TextureBuffer& dst_, const vk::ImageCopy& region_);

		/**
		 * Copies the image to buffer
		 *
		 * @param 		   src_ Source for the.
		 * @param [in,out] dst_ Destination for the.
		 * @param 		   region_ The region.
		 */
		void copyImageToBuffer(const TextureBuffer& src_, Buffer& dst_, const vk::BufferImageCopy& region_);

		/**
		 * Draws
		 *
		 * @param  instanceCount_ Number of instances.
		 * @param  instanceOffset_ The instance offset.
		 * @param  vertexCount_ Number of vertices.
		 * @param  vertexOffset_ The vertex offset.
		 */
		void draw(u32 instanceCount_, u32 instanceOffset_, u32 vertexCount_, u32 vertexOffset_);

		/**
		 * Draw indexed
		 *
		 * @param  instanceCount_ Number of instances.
		 * @param  instanceOffset_ The instance offset.
		 * @param  indexCount_ Number of indexes.
		 * @param  indexOffset_ The index offset.
		 * @param  vertexOffset_ The vertex offset.
		 */
		void drawIndexed(u32 instanceCount_, u32 instanceOffset_, u32 indexCount_, u32 indexOffset_, u32 vertexOffset_);

		/**
		 * Draw indirect
		 *
		 * @param  buffer_ The buffer.
		 * @param  count_ Number of.
		 * @param  offset_ (Optional) The offset.
		 */
		void drawIndirect(const TypeBuffer<vk::DrawIndirectCommand>& buffer_, u32 count_, u32 offset_ = 0);

		/**
		 * Draw indexed indirect
		 *
		 * @param  buffer_ The buffer.
		 * @param  count_ Number of.
		 * @param  offset_ (Optional) The offset.
		 */
		void drawIndexedIndirect(
			const TypeBuffer<vk::DrawIndexedIndirectCommand>& buffer_,
			u32 count_,
			u32 offset_ = 0
		);

		/**
		 * Ends recording
		 */
		void end();

		/**
		 * Ends render pass
		 */
		void endRenderPass();

		/**
		 * Resets this
		 */
		void reset();

	protected:
		/**
		 * Command Pool
		 */
		ptr<CommandPool> _pool;

	public:
		/**
		 * Gets the CommandPool
		 *
		 * @returns A ptr&lt;CommandPool&gt;
		 */
		[[nodiscard]] ptr<CommandPool> pool() noexcept;

	public:
		/**
		 * Gets a mutable reference to synchronization lock
		 */
		[[nodiscard]] hg::concurrent::FiberMutex& lck() const;

		/**
		 * Submits this to the CommandQueue and waits until it's finished
		 */
		void submitWait();

		/**
		 * Releases this
		 */
		void release();

	protected:
		/**
		 * Vulkan API
		 */
		vk::CommandBuffer _vkCmd;

	public:
		/**
		 * Vk command buffer
		 *
		 * @returns A reference to a const vk::CommandBuffer.
		 */
		[[nodiscard]] const vk::CommandBuffer& vkCommandBuffer() const noexcept;
	};
}
