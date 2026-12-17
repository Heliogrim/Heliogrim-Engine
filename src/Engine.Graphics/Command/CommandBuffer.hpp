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

		constexpr ~CommandBuffer() noexcept = default;

	protected:
		u8 _initialized : 1;
		u8 _recording : 1;
		u8 _valid : 1;
		u8 _faf : 1;
		u8 _root : 1;

	public:
		void begin(vk::CommandBufferInheritanceInfo* = nullptr);

		void bindDescriptor(std::span<const vk::DescriptorSet> descriptors_);

		void bindDescriptor(const u32 id_, cref<vk::DescriptorSet> descriptor_);

		void pushConstants(const vk::ShaderStageFlags stages_, const u32 offset_, const u32 size_, const ptr<const void> data_);

		void bindIndexBuffer(const IndexBuffer& buffer_, u64 offset_);

		void bindIndexBuffer(const ptr<const SparseBuffer> buffer_, u64 offset_);

		void bindIndexBuffer(const ptr<const SparseBufferView> bufferView_);

		void bindIndexBuffer(cref<IndexBufferView> indexBufferView_);

	public:
		vk::PipelineLayout _pipelineLayout;
		vk::PipelineBindPoint _pipelineBindPoint;

	public:
		void bindVertexBuffer(const u32 index_, cref<VertexBufferView> vertexBufferView_);

		void blit(vk::ImageBlit blit_, TextureBuffer& src_, TextureBuffer& dst_);

		void copyBuffer(const Buffer& src_, Buffer& dst_, const vk::BufferCopy& region_);

		void copyBufferToImage(const Buffer& src_, TextureBuffer& dst_, const vk::BufferImageCopy& region_);

		void copyImage(const TextureBuffer& src_, TextureBuffer& dst_, const vk::ImageCopy& region_);

		void copyImageToBuffer(const TextureBuffer& src_, Buffer& dst_, const vk::BufferImageCopy& region_);

		void draw(u32 instanceCount_, u32 instanceOffset_, u32 vertexCount_, u32 vertexOffset_);

		void drawIndexed(u32 instanceCount_, u32 instanceOffset_, u32 indexCount_, u32 indexOffset_, u32 vertexOffset_);

		void drawIndirect(const TypeBuffer<vk::DrawIndirectCommand>& buffer_, u32 count_, u32 offset_ = 0);

		void drawIndexedIndirect(
			const TypeBuffer<vk::DrawIndexedIndirectCommand>& buffer_,
			u32 count_,
			u32 offset_ = 0
		);

		void end();

		void endRenderPass();

		void reset();

	protected:
		ptr<CommandPool> _pool;

	public:
		[[nodiscard]] ptr<CommandPool> pool() noexcept;

	public:
		[[nodiscard]] hg::concurrent::FiberMutex& lck() const;

		/**
		 * Submits this to the CommandQueue and waits until it's finished
		 */
		void submitWait();

		void release();

	protected:
		vk::CommandBuffer _vkCmd;

	public:
		[[nodiscard]] const vk::CommandBuffer& vkCommandBuffer() const noexcept;
	};
}
