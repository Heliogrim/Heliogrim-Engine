#pragma once
#include <Engine.Common/Sal.hpp>

#include "RenderCommandAllocator.hpp"
#include "RenderCommandBufferBase.hpp"
#include "RenderResourceTable.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Asserts;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Types;
import std;
#endif

namespace hg::engine::render::cmd {
	class RenderCommandBuffer :
		public RenderCommandBufferBase,
		protected RenderCommandAllocator {
	public:
		using this_type = RenderCommandBuffer;

	public:
		// shortcut: non-graph callers keep the pmr arena, move them when they record per frame
		RenderCommandBuffer() noexcept;

		explicit RenderCommandBuffer(ref<render::RecordingBump> bump_) noexcept;

	public:
		RenderCommandBuffer(mref<this_type> other_) noexcept;

		RenderCommandBuffer(cref<this_type>) = delete;

	public:
		~RenderCommandBuffer() noexcept override;

	protected:
		nmpt<RenderCommand> _begin;
		nmpt<RenderCommand> _last;

		RenderResourceTable _resourceTable;

	public:
		ref<this_type> operator=(mref<this_type>) noexcept = delete;

		ref<this_type> operator=(cref<this_type>) = delete;

	protected:
		[[nodiscard]] cref<RenderCommandAllocator> alloc() const noexcept;

		[[nodiscard]] ref<RenderCommandAllocator> alloc() noexcept;

	public:
		[[nodiscard]] nmpt<RenderCommand> root() const noexcept;

		void release(_Out_opt_ ptr<RenderResourceTable> resourceTable_ = nullptr);

	public:
		void begin() noexcept override;

		void beginAccelPass(mref<BeginAccelerationPassStruct>) noexcept override;

		void beginSubPass(mref<BeginSubPassStruct> = {}) noexcept override;

		void nextSubPass() noexcept override;

		void endSubPass() noexcept override;

		void endAccelPass() noexcept override;

		void end() noexcept override;

	public:
		void bindComputePipeline(
			mref<smr<const accel::ComputePipeline>> pipeline_
		) noexcept override;

		void bindGraphicsPipeline(
			mref<smr<const accel::GraphicsPipeline>> pipeline_
		) noexcept override;

		/** Non-owning bind; the pipeline must outlive the recorded stream. */
		void bindPipeline(nmpt<const accel::AccelerationPipeline> pipeline_) noexcept;

	public:
		void bindStaticMesh(
			const nmpt<const graphics::Mesh> mesh_
		) noexcept override;

		void bindStaticMeshInstance(
			const nmpt<const graphics::MeshInstanceView> view_
		) noexcept override;

		void bindSkeletalMesh(
			const nmpt<const graphics::Mesh> mesh_
		) noexcept override;

		void bindSkeletalMeshInstance(
			const nmpt<const graphics::MeshInstanceView> meshView_,
			const nmpt<const graphics::SkeletalBoneView> boneView_
		) noexcept override;

	public:
		void bindIndexBuffer(
			const nmpt<const graphics::IndexBufferView> indexView_
		) noexcept override;

		void bindVertexBuffer(
			const nmpt<const graphics::VertexBufferView> vertexView_
		) noexcept override;

	public:
		void bindStorage(
			mref<accel::lang::SymbolId> symbolId_,
			const nmpt<const graphics::StorageBufferView> storageView_
		) noexcept override;

		void bindTexture(
			mref<accel::lang::SymbolId> symbolId_,
			mref<nmpt<const graphics::TextureLikeObject>> texture_
		) noexcept override;

		void bindTextureSampler(
			mref<accel::lang::SymbolId> symbolId_,
			mref<nmpt<const graphics::TextureSampler>> sampler_
		) noexcept override;

		void bindUniform(
			mref<accel::lang::SymbolId> symbolId_,
			const nmpt<const graphics::UniformBufferView> uniformView_
		) noexcept override;

		void bind(
			mref<smr<engine::render::ResourceTable>> table_
		) noexcept override;

		void bind(
			std::initializer_list<std::pair<accel::lang::SymbolId, Resource>> list_
		) noexcept {

			::hg::breakpoint();
			return;

			auto* tmp = static_cast<ptr<engine::render::ResourceTable>>(nullptr);
			//tmp->bind(list_);
			//bind(std::move(tmp));
		}

		template <typename... Types_>
		void bind(std::pair<accel::lang::SymbolId, Types_>&&... args_) noexcept {

			::hg::breakpoint();
			return;

			auto* tmp = static_cast<ptr<engine::render::ResourceTable>>(nullptr);

			//(tmp->bind(
			//    std::make_pair<accel::lang::SymbolId, Resource>(
			//        std::move(args_.first),
			//        Resource(std::move(args_.second))
			//    )
			//), ...);

			//bind(std::move(tmp));
		}

	public:
		void drawSkeletalMesh(
			u32 instanceCount_,
			u32 instanceOffset_,
			u32 primitiveCount_,
			u32 primitiveOffset_
		) noexcept override;

		void drawSkeletalMeshIdx(
			u32 instanceCount_,
			u32 instanceOffset_,
			u32 primitiveCount_,
			u32 primitiveOffset_
		) noexcept override;

		void drawStaticMesh(
			u32 instanceCount_,
			u32 instanceOffset_,
			u32 primitiveCount_,
			u32 primitiveOffset_
		) noexcept override;

		void drawStaticMeshIdx(
			u32 instanceCount_,
			u32 instanceOffset_,
			u32 primitiveCount_,
			u32 primitiveOffset_
		) noexcept override;

		void drawMesh(
			const nmpt<const graphics::MeshDescription> meshDescription_,
			u32 instanceCount_,
			u32 instanceOffset_,
			u32 primitiveCount_,
			u32 primitiveOffset_
		) noexcept override;

		void drawMeshIdx(
			const nmpt<const graphics::MeshDescription> meshDescription_,
			u32 instanceCount_,
			u32 instanceOffset_,
			u32 primitiveCount_,
			u32 primitiveOffset_
		) noexcept override;

		void drawDispatch(
			u32 instanceCount_,
			u32 instanceOffset_,
			u32 vertexCount_,
			u32 vertexOffset_
		) noexcept override;

		void drawIndirect(ref<const graphics::IndirectBufferView> view_) noexcept override;

		void drawIndexedIndirect(ref<const graphics::IndirectBufferView> view_) noexcept;

		/** One indirect count draw per sub-range of `view_`, see `graphics::IndirectCountView`. */
		void drawIndexedIndirectCount(ref<const graphics::IndirectCountView> view_) noexcept;

		void dispatch(const u32 x_, const u32 y_, const u32 z_) noexcept override;

		void dispatchIndirect(ref<const graphics::IndirectBufferView> view_) noexcept override;

		void beginRendering(mref<RenderingInfo> info_) noexcept override;

		void endRendering() noexcept override;

		void barrier(mref<BarrierInfo> barriers_) noexcept override;

		void barrier(
			std::span<const vk::ImageMemoryBarrier2> images_,
			std::span<const vk::BufferMemoryBarrier2> buffers_
		) noexcept override;

	public:
		void lambda(
			mref<std::function<void(ref<accel::AccelCommandBuffer>)>> lambda_
		) noexcept override;

	public:
		/** Graph-handle bindings: resolved when the translator records, never by the pass body. */
		void bindImage(const StringView id_, const graph::ResourceView view_) noexcept;

		/** Material-class interface ids only (`mat-static-*`); see BindMaterialImageRCmd. */
		void bindMaterialImage(const StringView id_, const u64 nativeView_) noexcept;

		/** Binds one view per array element of the interface id (a `texture2d[N]`); no views records nothing. */
		void bindMaterialImages(const StringView id_, const std::span<const u64> nativeViews_) noexcept;

		void bindBuffer(const StringView id_, const graph::ResourceHandle buffer_, const u64 offset_, const u64 size_) noexcept;

		void bindSampler(const StringView id_, ref<const graphics::SamplerDesc> desc_) noexcept;

		/**
		 * Copies the bytes into the command arena; the translator moves them into the frame slot's upload arena
		 * and binds that slice to the symbol as a uniform or storage buffer, whichever the shader declares;
		 * at most `BindUniformDataRCmd::maxSize`.
		 */
		void bindData(const StringView id_, const std::span<const std::byte> data_) noexcept;

		/**
		 * Uploads packed bytes (region order, `bytes_.size() == sum(size)`) into the buffer;
		 * both spans must outlive translation of the frame.
		 * Sizes and offsets are multiples of 4; no regions records nothing.
		 */
		void uploadBuffer(
			const graph::ResourceHandle dst_,
			const std::span<const graphics::BufferRegion> regions_,
			const std::span<const std::byte> bytes_
		);

		void pushConstants(const u32 offset_, const std::span<const std::byte> data_) noexcept;

		/** Image to buffer, tightly packed. */
		void copy(
			const graph::ResourceView src_,
			const graph::ResourceHandle dstBuffer_,
			const u32 width_,
			const u32 height_,
			const u32 depth_ = 1u
		) noexcept;

		/** Buffer to buffer from offset 0; `bytes_` > 0 and within both buffers (the caller guarantees it; the resolver has no sizes). */
		void copyBuffer(const graph::ResourceHandle src_, const graph::ResourceHandle dst_, const u64 bytes_) noexcept;

		/** Writes `value_` into every u32 of [offset_, offset_ + size_); both multiples of 4, size > 0, inside the buffer. Record outside rendering (transfer or compute pass). */
		void fillBuffer(const graph::ResourceHandle dst_, const u64 offset_, const u64 size_, const u32 value_ = 0uL) noexcept;

		/** Resets [first_, first_ + count_) of `pool_` before writing them again. Record outside rendering. */
		void resetTimestamps(ref<const graphics::TimestampPool> pool_, const u32 first_, const u32 count_) noexcept;

		/** Writes the GPU timestamp of `stage_` into query `index_`, which must have been reset. */
		void writeTimestamp(ref<const graphics::TimestampPool> pool_, const u32 index_, const vk::PipelineStageFlagBits2 stage_) noexcept;

		/** Image to image, whole mip 0, linear filter; `src_` in TransferSrc, `dst_` in TransferDst. */
		void blit(const graph::ResourceView src_, const graph::ResourceView dst_) noexcept;

		/** Inside beginRendering only. */
		void scissor(const vk::Rect2D rect_) noexcept;

	public:
		void attach(
			mref<smr<void>> obj_
		) noexcept override;
	};
}
