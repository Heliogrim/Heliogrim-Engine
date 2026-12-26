#include "RenderCommandBuffer.hpp"

#include <cassert>

#include "RenderCommandIterator.hpp"
#include "Commands/Barrier.hpp"
#include "Commands/Begin.hpp"
#include "Commands/BeginAccelerationPass.hpp"
#include "Commands/BeginRendering.hpp"
#include "Commands/BeginSubPass.hpp"
#include "Commands/BindBuffer.hpp"
#include "Commands/BindImage.hpp"
#include "Commands/BindIndexBuffer.hpp"
#include "Commands/BindPipeline.hpp"
#include "Commands/BindResourceTable.hpp"
#include "Commands/BindSampler.hpp"
#include "Commands/BindSkeletalMesh.hpp"
#include "Commands/BindStaticMesh.hpp"
#include "Commands/BindStorageBuffer.hpp"
#include "Commands/BindTexture.hpp"
#include "Commands/BindTextureSampler.hpp"
#include "Commands/BindUniformBuffer.hpp"
#include "Commands/BindUniformData.hpp"
#include "Commands/BindVertexBuffer.hpp"
#include "Commands/Blit.hpp"
#include "Commands/Copy.hpp"
#include "Commands/Dispatch.hpp"
#include "Commands/DispatchIndirect.hpp"
#include "Commands/DrawDispatch.hpp"
#include "Commands/DrawDispatchIndirect.hpp"
#include "Commands/DrawMesh.hpp"
#include "Commands/DrawSkeletalMesh.hpp"
#include "Commands/End.hpp"
#include "Commands/EndAccelerationPass.hpp"
#include "Commands/EndRendering.hpp"
#include "Commands/EndSubPass.hpp"
#include "Commands/Fill.hpp"
#include "Commands/Lambda.hpp"
#include "Commands/NextSubpass.hpp"
#include "Commands/PushConstants.hpp"
#include "Commands/Scissor.hpp"
#include "Commands/Timestamp.hpp"
#include "Commands/UploadBuffer.hpp"

import Engine.Accel.Pipeline;
import Engine.Graphics;
import Engine.Graphics.Geometry;
import std;

using namespace hg::engine::render::cmd;
using namespace hg;

static void link(ref<nmpt<RenderCommand>> prev_, mref<ptr<RenderCommand>> next_);

static void linkSafe(
	ref<nmpt<RenderCommand>> begin_,
	ref<nmpt<RenderCommand>> last_,
	mref<ptr<RenderCommand>> next_
);

/**/

RenderCommandBuffer::RenderCommandBuffer() noexcept :
	RenderCommandBufferBase(),
	RenderCommandAllocator(),
	_begin(nullptr),
	_last(nullptr) {}

RenderCommandBuffer::RenderCommandBuffer(ref<render::RecordingBump> bump_) noexcept :
	RenderCommandBufferBase(),
	RenderCommandAllocator(bump_),
	_begin(nullptr),
	_last(nullptr) {}

RenderCommandBuffer::RenderCommandBuffer(mref<this_type> other_) noexcept :
	RenderCommandAllocator(std::move(other_)),
	_begin(std::exchange(other_._begin, nullptr)),
	_last(std::exchange(other_._last, nullptr)) {}

RenderCommandBuffer::~RenderCommandBuffer() noexcept {
	release();
}

cref<RenderCommandAllocator> RenderCommandBuffer::alloc() const noexcept {
	return *this;
}

ref<RenderCommandAllocator> RenderCommandBuffer::alloc() noexcept {
	return *this;
}

nmpt<RenderCommand> RenderCommandBuffer::root() const noexcept {
	return _begin;
}

void RenderCommandBuffer::release(ptr<RenderResourceTable> resourceTable_) {

	// `resourceTable_` is ignored; stored resources are destroyed with the commands.

	_last = nullptr;
	RenderCommandIterator iter { std::exchange(_begin, nmpt<RenderCommand> { nullptr }).get() };

	while (iter.valid()) {
		visit(*iter++, [](const auto& cmd_) { std::destroy_at(std::addressof(cmd_)); });
	}

	alloc().release();
}

void RenderCommandBuffer::begin() noexcept {
	const auto result = alloc().allocateCommand<BeginRCmd>();

	if (_begin == nullptr) {
		_begin = result.value();
	}

	if (_last != nullptr) {
		_last->next = result.value();
	}

	_last = result.value();
}

void RenderCommandBuffer::beginAccelPass(mref<BeginAccelerationPassStruct> data_) noexcept {
	const auto result = alloc().allocateCommand<BeginAccelerationPassRCmd>(std::move(data_));
	link(_last, result.value());
}

void RenderCommandBuffer::beginSubPass(mref<BeginSubPassStruct> data_) noexcept {
	const auto result = alloc().allocateCommand<BeginSubPassRCmd>(std::move(data_));
	link(_last, result.value());
}

void RenderCommandBuffer::nextSubPass() noexcept {
	const auto result = alloc().allocateCommand<NextSubpassRCmd>();
	link(_last, result.value());
}

void RenderCommandBuffer::endSubPass() noexcept {
	const auto result = alloc().allocateCommand<EndSubPassRCmd>();
	link(_last, result.value());
}

void RenderCommandBuffer::endAccelPass() noexcept {
	const auto result = alloc().allocateCommand<EndAccelerationPassRCmd>();
	link(_last, result.value());
}

void RenderCommandBuffer::end() noexcept {
	auto result = alloc().allocateCommand<EndRCmd>();
	link(_last, result.value());
}

void RenderCommandBuffer::bindComputePipeline(mref<smr<const accel::ComputePipeline>> pipeline_) noexcept {
	const auto result = alloc().allocateCommand<BindPipelineRCmd>(
		pipeline_.into<const accel::AccelerationPipeline>(),
		BindPipelineFeatureSet::eCompute
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindGraphicsPipeline(mref<smr<const accel::GraphicsPipeline>> pipeline_) noexcept {
	const auto result = alloc().allocateCommand<BindPipelineRCmd>(
		pipeline_.into<const accel::AccelerationPipeline>(),
		BindPipelineFeatureSet::eGraphics
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindPipeline(nmpt<const accel::AccelerationPipeline> pipeline_) noexcept {
	const auto result = alloc().allocateCommand<BindPipelineRefRCmd>(
		pipeline_,
		Cast<accel::ComputePipeline>(pipeline_.get()) != nullptr ? BindPipelineFeatureSet::eCompute : BindPipelineFeatureSet::eGraphics
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindStaticMesh(const nmpt<const graphics::Mesh> mesh_) noexcept {
	const auto result = alloc().allocateCommand<BindStaticMeshRCmd>(std::move(mesh_));
	link(_last, result.value());
}

void RenderCommandBuffer::bindStaticMeshInstance(const nmpt<const graphics::MeshInstanceView> view_) noexcept {

	if constexpr (true) {

		const graphics::StorageBufferView* const sbv {};
		const auto result = alloc().allocateCommand<BindStorageBufferRCmd>(accel::lang::SymbolId {}, std::move(sbv));
		link(_last, result.value());

	} else {

		const graphics::VertexBufferView* const vbv {};
		const auto result = alloc().allocateCommand<BindVertexBufferRCmd>(graphics::VertexBufferView {});
		link(_last, result.value());
	}

}

void RenderCommandBuffer::bindSkeletalMesh(const nmpt<const graphics::Mesh> mesh_) noexcept {
	const auto result = alloc().allocateCommand<BindSkeletalMeshRCmd>(std::move(mesh_));
	link(_last, result.value());
}

void RenderCommandBuffer::bindSkeletalMeshInstance(
	const nmpt<const graphics::MeshInstanceView> meshView_,
	const nmpt<const graphics::SkeletalBoneView> boneView_
) noexcept {

	if constexpr (true) {

		const graphics::StorageBufferView* const isbv {};
		const graphics::StorageBufferView* const bsbv {};

		const auto instanceResult = alloc().allocateCommand<BindStorageBufferRCmd>(
			accel::lang::SymbolId {},
			std::move(isbv)
		);
		link(_last, instanceResult.value());

		const auto boneResult = alloc().allocateCommand<BindStorageBufferRCmd>(
			accel::lang::SymbolId {},
			std::move(bsbv)
		);
		link(_last, boneResult.value());

	} else {

		const graphics::VertexBufferView* const ivbv {};
		const graphics::StorageBufferView* const bsbv {};

		const auto instanceResult = alloc().allocateCommand<BindVertexBufferRCmd>(
			graphics::VertexBufferView {}
		);
		link(_last, instanceResult.value());

		const auto boneResult = alloc().allocateCommand<BindStorageBufferRCmd>(
			accel::lang::SymbolId {},
			std::move(bsbv)
		);
		link(_last, boneResult.value());
	}

}

void RenderCommandBuffer::bindIndexBuffer(const nmpt<const graphics::IndexBufferView> indexView_) noexcept {
	const auto result = alloc().allocateCommand<BindIndexBufferRCmd>(
		*indexView_
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindVertexBuffer(const nmpt<const graphics::VertexBufferView> vertexView_) noexcept {
	const auto result = alloc().allocateCommand<BindVertexBufferRCmd>(
		*vertexView_
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindStorage(
	mref<accel::lang::SymbolId> symbolId_,
	const nmpt<const graphics::StorageBufferView> storageView_
) noexcept {
	const auto result = alloc().allocateCommand<BindStorageBufferRCmd>(
		std::move(symbolId_),
		std::move(storageView_)
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindTexture(
	mref<accel::lang::SymbolId> symbolId_,
	mref<nmpt<const graphics::TextureLikeObject>> texture_
) noexcept {

	assert(texture_);

	const auto result = alloc().allocateCommand<BindTextureRCmd>(
		std::move(symbolId_),
		std::move(texture_)
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindTextureSampler(
	mref<accel::lang::SymbolId> symbolId_,
	mref<nmpt<const graphics::TextureSampler>> sampler_
) noexcept {

	assert(sampler_);

	const auto result = alloc().allocateCommand<BindTextureSamplerRCmd>(
		std::move(symbolId_),
		std::move(sampler_)
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindUniform(
	mref<accel::lang::SymbolId> symbolId_,
	const nmpt<const graphics::UniformBufferView> uniformView_
) noexcept {
	const auto result = alloc().allocateCommand<BindUniformBufferRCmd>(
		std::move(symbolId_),
		std::move(uniformView_)
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bind(mref<smr<engine::render::ResourceTable>> table_) noexcept {
	const auto result = alloc().allocateCommand<BindResourceTableRCmd>(
		std::move(table_)
	);
	link(_last, result.value());
}

void RenderCommandBuffer::drawSkeletalMesh(
	u32 instanceCount_,
	u32 instanceOffset_,
	u32 primitiveCount_,
	u32 primitiveOffset_
) noexcept {
	const auto result = alloc().allocateCommand<DrawSkeletalMeshRCmd>(
		instanceCount_,
		instanceOffset_,
		primitiveCount_,
		primitiveOffset_,
		false
	);
	link(_last, result.value());
}

void RenderCommandBuffer::drawSkeletalMeshIdx(
	u32 instanceCount_,
	u32 instanceOffset_,
	u32 primitiveCount_,
	u32 primitiveOffset_
) noexcept {
	const auto result = alloc().allocateCommand<DrawSkeletalMeshRCmd>(
		instanceCount_,
		instanceOffset_,
		primitiveCount_,
		primitiveOffset_,
		true
	);
	link(_last, result.value());
}

void RenderCommandBuffer::drawStaticMesh(
	u32 instanceCount_,
	u32 instanceOffset_,
	u32 primitiveCount_,
	u32 primitiveOffset_
) noexcept {
	this_type::drawMesh(
		graphics::GetStaticMeshLayout().get(),
		instanceCount_,
		instanceOffset_,
		primitiveCount_,
		primitiveOffset_
	);
}

void RenderCommandBuffer::drawStaticMeshIdx(
	u32 instanceCount_,
	u32 instanceOffset_,
	u32 primitiveCount_,
	u32 primitiveOffset_
) noexcept {
	this_type::drawMeshIdx(
		graphics::GetStaticMeshLayout().get(),
		instanceCount_,
		instanceOffset_,
		primitiveCount_,
		primitiveOffset_
	);
}

void RenderCommandBuffer::drawMesh(
	const nmpt<const graphics::MeshDescription> meshDescription_,
	u32 instanceCount_,
	u32 instanceOffset_,
	u32 primitiveCount_,
	u32 primitiveOffset_
) noexcept {
	const auto result = alloc().allocateCommand<DrawMeshRCmd>(
		meshDescription_,
		instanceCount_,
		instanceOffset_,
		primitiveCount_,
		primitiveOffset_,
		false
	);
	link(_last, result.value());
}

void RenderCommandBuffer::drawMeshIdx(
	const nmpt<const graphics::MeshDescription> meshDescription_,
	u32 instanceCount_,
	u32 instanceOffset_,
	u32 primitiveCount_,
	u32 primitiveOffset_
) noexcept {
	const auto result = alloc().allocateCommand<DrawMeshRCmd>(
		meshDescription_,
		instanceCount_,
		instanceOffset_,
		primitiveCount_,
		primitiveOffset_,
		true
	);
	link(_last, result.value());
}

void RenderCommandBuffer::drawDispatch(
	u32 instanceCount_,
	u32 instanceOffset_,
	u32 vertexCount_,
	u32 vertexOffset_
) noexcept {
	const auto result = alloc().allocateCommand<DrawDispatchRCmd>(
		instanceCount_,
		instanceOffset_,
		vertexCount_,
		vertexOffset_,
		false
	);
	link(_last, result.value());
}

void RenderCommandBuffer::drawIndirect(ref<const graphics::IndirectBufferView> view_) noexcept {
	link(_last, alloc().allocateCommand<DrawDispatchIndirectRCmd>(view_, false).value());
}

void RenderCommandBuffer::drawIndexedIndirect(ref<const graphics::IndirectBufferView> view_) noexcept {
	link(_last, alloc().allocateCommand<DrawDispatchIndirectRCmd>(view_, true).value());
}

void RenderCommandBuffer::drawIndexedIndirectCount(ref<const graphics::IndirectCountView> view_) noexcept {
	link(_last, alloc().allocateCommand<DrawIndexedIndirectCountRCmd>(view_).value());
}

void RenderCommandBuffer::dispatch(const u32 x_, const u32 y_, const u32 z_) noexcept {
	link(_last, alloc().allocateCommand<DispatchRCmd>(x_, y_, z_).value());
}

void RenderCommandBuffer::dispatchIndirect(ref<const graphics::IndirectBufferView> view_) noexcept {
	link(_last, alloc().allocateCommand<DispatchIndirectRCmd>(view_).value());
}

void RenderCommandBuffer::beginRendering(mref<RenderingInfo> info_) noexcept {
	link(_last, BeginRenderingRCmd::make(alloc(), info_));
}

void RenderCommandBuffer::endRendering() noexcept {
	link(_last, alloc().allocateCommand<EndRenderingRCmd>().value());
}

void RenderCommandBuffer::barrier(mref<BarrierInfo> barriers_) noexcept {
	barrier(std::span<const vk::ImageMemoryBarrier2> { barriers_.images }, std::span<const vk::BufferMemoryBarrier2> { barriers_.buffers });
}

void RenderCommandBuffer::barrier(
	const std::span<const vk::ImageMemoryBarrier2> images_,
	const std::span<const vk::BufferMemoryBarrier2> buffers_
) noexcept {
	link(_last, BarrierRCmd::make(alloc(), images_, buffers_));
}

void RenderCommandBuffer::lambda(mref<std::function<void(ref<accel::AccelCommandBuffer>)>> lambda_) noexcept {
	const auto result = alloc().allocateCommand<LambdaRCmd>(
		std::move(lambda_)
	);
	link(_last, result.value());
}

void RenderCommandBuffer::bindImage(const StringView id_, const graph::ResourceView view_) noexcept {
	link(_last, alloc().allocateCommand<BindImageRCmd>(id_, view_).value());
}

void RenderCommandBuffer::bindMaterialImage(const StringView id_, const u64 nativeView_) noexcept {
	bindMaterialImages(id_, std::span<const u64> { &nativeView_, 1uz });
}

void RenderCommandBuffer::bindMaterialImages(const StringView id_, const std::span<const u64> nativeViews_) noexcept {
	if (nativeViews_.empty()) {
		return;
	}

	auto* const cmd = alloc().allocateCommandExtra<BindMaterialImageRCmd>(
		nativeViews_.size() * sizeof(u64), id_, static_cast<u32>(nativeViews_.size())
	).value();
	CopyTo(nativeViews_, cmd->data());
	link(_last, cmd);
}

void RenderCommandBuffer::bindBuffer(
	const StringView id_,
	const graph::ResourceHandle buffer_,
	const u64 offset_,
	const u64 size_
) noexcept {
	link(_last, alloc().allocateCommand<BindBufferRCmd>(id_, buffer_, offset_, size_).value());
}

void RenderCommandBuffer::bindSampler(const StringView id_, ref<const graphics::SamplerDesc> desc_) noexcept {
	link(_last, alloc().allocateCommand<BindSamplerRCmd>(id_, desc_).value());
}

void RenderCommandBuffer::bindData(const StringView id_, const std::span<const std::byte> data_) noexcept {
	link(_last, BindUniformDataRCmd::make(alloc(), id_, data_));
}

void RenderCommandBuffer::uploadBuffer(
	const graph::ResourceHandle dst_,
	const std::span<const graphics::BufferRegion> regions_,
	const std::span<const std::byte> bytes_
) {
	if (regions_.empty()) {
		return;
	}

	auto total = 0uLL;
	for (const auto& region : regions_) {
		assertrt(region.size > 0uLL && "UploadBuffer region must not be empty (Vulkan needs size > 0).");
		total += region.size;
	}
	assertrt(total == bytes_.size() && "UploadBuffer bytes must equal the sum of region sizes.");

	link(_last, alloc().allocateCommand<UploadBufferRCmd>(dst_, regions_, bytes_).value());
}

void RenderCommandBuffer::pushConstants(const u32 offset_, const std::span<const std::byte> data_) noexcept {
	link(_last, PushConstantsRCmd::make(alloc(), offset_, data_));
}

void RenderCommandBuffer::copy(
	const graph::ResourceView src_,
	const graph::ResourceHandle dstBuffer_,
	const u32 width_,
	const u32 height_,
	const u32 depth_
) noexcept {
	link(_last, alloc().allocateCommand<CopyRCmd>(src_, dstBuffer_, width_, height_, depth_).value());
}

void RenderCommandBuffer::copyBuffer(const graph::ResourceHandle src_, const graph::ResourceHandle dst_, const u64 bytes_) noexcept {
	link(_last, alloc().allocateCommand<CopyBufferRCmd>(src_, dst_, bytes_).value());
}

void RenderCommandBuffer::fillBuffer(const graph::ResourceHandle dst_, const u64 offset_, const u64 size_, const u32 value_) noexcept {
	link(_last, alloc().allocateCommand<FillBufferRCmd>(dst_, offset_, size_, value_).value());
}

void RenderCommandBuffer::resetTimestamps(ref<const graphics::TimestampPool> pool_, const u32 first_, const u32 count_) noexcept {
	assertrt(count_ > 0uL && first_ <= pool_.count() && count_ <= pool_.count() - first_ && "Timestamp reset range exceeds the pool.");
	link(_last, alloc().allocateCommand<ResetTimestampsRCmd>(pool_.pool(), first_, count_).value());
}

void RenderCommandBuffer::writeTimestamp(
	ref<const graphics::TimestampPool> pool_,
	const u32 index_,
	const vk::PipelineStageFlagBits2 stage_
) noexcept {
	assertrt(index_ < pool_.count() && "Timestamp index exceeds the pool.");
	link(_last, alloc().allocateCommand<WriteTimestampRCmd>(pool_.pool(), index_, stage_).value());
}

void RenderCommandBuffer::blit(const graph::ResourceView src_, const graph::ResourceView dst_) noexcept {
	link(_last, alloc().allocateCommand<BlitRCmd>(src_, dst_).value());
}

void RenderCommandBuffer::scissor(const vk::Rect2D rect_) noexcept {
	link(_last, alloc().allocateCommand<ScissorRCmd>(rect_).value());
}

void RenderCommandBuffer::attach(mref<smr<void>> obj_) noexcept {}

/**/

void link(ref<nmpt<RenderCommand>> prev_, mref<ptr<RenderCommand>> next_) {
	prev_->next = next_;
	prev_ = next_;
}

void linkSafe(
	ref<nmpt<RenderCommand>> begin_,
	ref<nmpt<RenderCommand>> last_,
	mref<ptr<RenderCommand>> next_
) {
	if (begin_ == nullptr) {
		begin_ = next_;
	}

	if (last_ != nullptr) {
		last_->next = next_;
	}

	last_ = next_;
}
