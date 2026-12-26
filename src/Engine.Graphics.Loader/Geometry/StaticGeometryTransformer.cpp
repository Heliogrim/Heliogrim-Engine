#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

/**/

#include "StaticGeometryTransformer.hpp"

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>
#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics;
import Engine.Logging;
import Engine.Resource;
import Engine.Storage.System;

using namespace hg::engine::graphics::loader;
using namespace hg::engine::graphics;
using namespace hg;

static smr<StaticGeometryResource> loadWithAssimp(
	non_owning_rptr<const engine::assets::StaticGeometry> request_,
	mref<engine::resource::loader::SourceLoaderResponse<void>::type> src_,
	non_owning_rptr<pool::GlobalResourcePool> pool_,
	cref<StaticGeometryTransformer::request_type::options> options_
);

static Buffer createStageBuffer(cref<sptr<Device>> device_, u64 byteSize_);

StaticGeometryTransformer::StaticGeometryTransformer(const non_owning_rptr<pool::GlobalResourcePool> pool_) :
	Transformer(),
	_pool(pool_) {}

StaticGeometryTransformer::response_type::type StaticGeometryTransformer::operator()(
	mref<request_type::type> request_,
	mref<request_type::options> options_,
	cref<next_type> next_
) const {

	auto asset = static_cast<non_owning_rptr<const assets::Asset>>(request_);
	auto src = next_(std::move(asset), next_type::next_request_type::options {});

	/**/

	return loadWithAssimp(std::move(request_), std::move(src), _pool, std::move(options_));
}

/* Assimp Implementation */

static smr<StaticGeometryResource> loadWithAssimp(
	const non_owning_rptr<const engine::assets::StaticGeometry> request_,
	mref<engine::resource::loader::SourceLoaderResponse<void>::type> src_,
	const non_owning_rptr<pool::GlobalResourcePool> pool_,
	cref<StaticGeometryTransformer::request_type::options> options_
) {

	/**/

	Assimp::Importer importer {};
	constexpr u32 ppFlags = { aiProcess_PreTransformVertices | aiProcess_Triangulate };

	/**/

	const auto ioResult = src_.first.query(
		::hg::move(src_.second),
		[](_In_ cref<engine::resource::Blob> blob_) {

			auto srcSize = blob_.size();
			::hg::assertrt(srcSize > 0);

			Vector<_::byte> chunk {};
			chunk.resize(blob_.size(), _::byte {});

			std::ignore = blob_.read(streamoff {}, std::span { chunk.data(), chunk.size() });
			return chunk;
		}
	);

	::hg::assertrt(ioResult.has_value());
	auto buffer = ::hg::move(ioResult).value();

	/**/

	// ReadFileFromMemory() gets no file name, so the extension is passed as format hint; files referenced by the source are not resolved.
	const char* pHint = "";
	const auto sourceExt = static_cast<ref<const std::filesystem::path>>(request_->sources().front().path()).extension();
	if (sourceExt == ".obj") {
		pHint = "obj";
	} else if (sourceExt == ".fbx") {
		pHint = "fbx";
	} else if (sourceExt == ".gltf") {
		pHint = "gltf";
	}

	auto* const scene = importer.ReadFileFromMemory(buffer.data(), buffer.size(), ppFlags, pHint);

	if (scene == nullptr) {
		IM_CORE_ERRORF(
			"Could not load asset `{}` with assimp due to the following error:\n{}",
			request_->getAssetName(),
			importer.GetErrorString()
		);
		return {};
	}

	/**/

	Vector<u32> indices {};
	Vector<vertex> vertices {};
	// One per source mesh, relative to this asset's own indices.
	auto sections = Vector<IndexRange> {};

	/**/

	{

		auto** meshes = scene->mMeshes;
		const auto meshCount = scene->mNumMeshes;

		for (auto meshIdx = 0; meshIdx < meshCount; ++meshIdx) {

			auto* mesh = meshes[meshIdx];
			const auto fc = mesh->mNumFaces;
			const auto vc = mesh->mNumVertices;

			/**/

			indices.reserve(indices.size() + fc * 3uL);
			// face indices are mesh-local; they address this mesh's vertices, appended after the previous meshes'
			const auto vertexBase = static_cast<u32>(vertices.size());
			const auto firstIndex = static_cast<u32>(indices.size());

			for (u32 j = 0; j < fc; ++j) {

				const auto& face = mesh->mFaces[j];
				for (u8 k = 0; k < face.mNumIndices; ++k) {
					indices.push_back(vertexBase + face.mIndices[k]);
				}
			}
			sections.push_back({ firstIndex, static_cast<u32>(indices.size()) - firstIndex });

			/**/

			vertices.reserve(vertices.size() + vc);

			auto* const vcc = mesh->mColors[0];
			auto* const vtc = mesh->mTextureCoords[0];
			auto* const vn = mesh->mNormals;
			auto* const vta = mesh->mTangents;

			using Vertex = vertex;

			constexpr Vertex::color_type white = Vertex::color_type { 255u };

			for (u32 j = 0; j < vc; ++j) {

				const auto& vertex = mesh->mVertices[j];

				vertices.push_back(
					Vertex {
						{ vertex.x, vertex.y, vertex.z },
						vcc ?
						Vertex::color_type {
							static_cast<u8>(vcc[j].r * 255.0F),
							static_cast<u8>(vcc[j].g * 255.0F),
							static_cast<u8>(vcc[j].b * 255.0F)
						} :
						white,
						vtc ? Vertex::uvm_type { vtc[j].x, 1.0F - vtc[j].y, vtc[j].z } : math::vec3_zero,
						vn ? Vertex::normal_type { vn[j].x, vn[j].y, vn[j].z } : math::vec3_up,
						vta ? Vertex::tangent_type { vta[j].x, vta[j].y, vta[j].z } : math::vec3_zero
					}
				);

			}

		}

	}

	/**/

	uptr<SparseBufferView> indexBuffer {};
	uptr<SparseBufferView> vertexBuffer {};

	Buffer indexStage {};
	Buffer vertexStage {};

	/**/

	{
		const auto indexSize = sizeof(u32) * indices.size();
		indexBuffer = pool_->allocateIndexBuffer({ indexSize });

		const auto vertexSize = sizeof(vertex) * vertices.size();
		vertexBuffer = pool_->allocateVertexBuffer({ vertexSize });
	}

	if (indexBuffer == nullptr || vertexBuffer == nullptr) {
		// The pool already logged the exhaustion; hand back the half that succeeded.
		if (indexBuffer != nullptr) {
			pool::GlobalResourcePool::releaseOwnedBuffer(std::move(indexBuffer));
		}
		if (vertexBuffer != nullptr) {
			pool::GlobalResourcePool::releaseOwnedBuffer(std::move(vertexBuffer));
		}

		return {};
	}

	/**/

	auto* const cmdQueue = pool_->device()->transferQueue();
	auto* const cmdPool = cmdQueue->pool();
	cmdPool->lck().lock();

	CommandBuffer cmd = cmdPool->make();
	cmd.begin();

	Array<vk::BufferMemoryBarrier, 2> prevBarriers {
		vk::BufferMemoryBarrier {
			vk::AccessFlags {}, vk::AccessFlagBits::eTransferWrite,
			VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
			indexBuffer->owner().vkBuffer(), indexBuffer->offset(), indexBuffer->size()
		},
		vk::BufferMemoryBarrier {
			vk::AccessFlags {}, vk::AccessFlagBits::eTransferWrite,
			VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
			vertexBuffer->owner().vkBuffer(), vertexBuffer->offset(), vertexBuffer->size()
		}
	};
	cmd.vkCommandBuffer().pipelineBarrier(
		vk::PipelineStageFlagBits::eAllCommands,
		vk::PipelineStageFlagBits::eTransfer,
		vk::DependencyFlags {},
		0uL,
		nullptr,
		static_cast<u32>(prevBarriers.size()),
		prevBarriers.data(),
		0uL,
		nullptr
	);

	/**/

	{
		const auto indexSize = sizeof(u32) * indices.size();
		const auto firstPage = indexBuffer->pages().front();
		const auto alignment = firstPage->memory()->allocated()->layout.align;

		const auto required = (indexSize / alignment) + ((indexSize % alignment) ? 1uLL : 0uLL);

		/**/

		indexStage = createStageBuffer(pool_->device(), required * alignment);
		indexStage.write<u32>(indices.data(), indices.size());

		/**/

		for (u32 page = 0; page < required; ++page) {

			const auto pageSize = std::min(indexSize - (page * alignment), alignment);

			// exact: ranges in the pooled buffer are packed byte-exact, a rounded copy overwrites the next mesh; vkCmdCopyBuffer needs no alignment
			const auto patchSize = static_cast<u64>(pageSize);

			/**/

			auto patchOff = (page * alignment);

			auto cpyData = vk::BufferCopy { patchOff, indexBuffer->offset() + patchOff, patchSize };
			cmd.vkCommandBuffer().copyBuffer(indexStage.buffer, indexBuffer->owner().vkBuffer(), 1uL, &cpyData);
		}
	}

	/**/

	{
		const auto vertexSize = sizeof(vertex) * vertices.size();
		const auto firstPage = vertexBuffer->pages().front();
		const auto alignment = firstPage->memory()->allocated()->layout.align;

		const auto required = (vertexSize / alignment) + ((vertexSize % alignment) ? 1uLL : 0uLL);

		/**/

		vertexStage = createStageBuffer(pool_->device(), required * alignment);
		vertexStage.write<vertex>(vertices.data(), vertices.size());

		/**/

		for (u32 page = 0; page < required; ++page) {

			const auto pageSize = std::min(vertexSize - (page * alignment), alignment);

			// exact: ranges in the pooled buffer are packed byte-exact, a rounded copy overwrites the next mesh; vkCmdCopyBuffer needs no alignment
			const auto patchSize = static_cast<u64>(pageSize);

			/**/

			auto patchOff = (page * alignment);

			auto cpyData = vk::BufferCopy { patchOff, vertexBuffer->offset() + patchOff, patchSize };
			cmd.vkCommandBuffer().copyBuffer(vertexStage.buffer, vertexBuffer->owner().vkBuffer(), 1uL, &cpyData);
		}
	}

	/**/

	Array<vk::BufferMemoryBarrier, 2> nextBarriers = {
		vk::BufferMemoryBarrier {
			vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eShaderRead,
			VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
			indexBuffer->owner().vkBuffer(), indexBuffer->offset(), indexBuffer->size()
		},
		vk::BufferMemoryBarrier {
			vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eShaderRead,
			VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
			vertexBuffer->owner().vkBuffer(), vertexBuffer->offset(), vertexBuffer->size()
		}
	};
	cmd.vkCommandBuffer().pipelineBarrier(
		vk::PipelineStageFlagBits::eTransfer,
		vk::PipelineStageFlagBits::eAllCommands,
		vk::DependencyFlags {},
		0uL,
		nullptr,
		static_cast<u32>(nextBarriers.size()),
		nextBarriers.data(),
		0uL,
		nullptr
	);

	/**/

	cmd.end();
	cmd.submitWait();
	cmd.release();

	cmdPool->lck().unlock();

	/**/

	indexStage.destroy();
	vertexStage.destroy();

	/**/

	const auto firstPooledIndex = static_cast<u32>(indexBuffer->offset() / sizeof(u32));
	for (auto& section : sections) {
		section.firstIndex += firstPooledIndex;
	}

	const auto bounds = computeBounds(vertices);
	// An invalid id if there are no sections or a range lies outside the pools; the mesh still loads.
	const auto geometry = pool_->geometryTables().add(
		{
			.localSphere = bounds.localSphere,
			.localMin = bounds.localMin,
			.localMax = bounds.localMax,
			.vertexOffset = static_cast<u32>(vertexBuffer->offset() / sizeof(vertex)),
			.sections = sections
		},
		pool_->poolLimits()
	).value_or(GeometryId {});

	using derived_type = ::hg::engine::resource::CopyOnWriteResource<StaticGeometryResource::value_type>;
	auto dst = smr<StaticGeometryResource> { nullptr };
	try {
		dst = make_smr<StaticGeometryResource, derived_type>(
			new derived_type(
				pool_->device()->graphicsQueue()->retire(),
				new StaticGeometryResource::value_type(std::move(vertexBuffer), std::move(indexBuffer), geometry),
				[](ptr<StaticGeometryResource::value_type> value_) {
					// Ranges go back to the pool that owns them (found from the view, see releaseOwnedBuffer).
					const auto id = value_->geometry();
					auto vertices = std::move(value_->vertices());
					auto indices = std::move(value_->indices());
					delete value_;

					if (vertices != nullptr) {
						pool::GlobalResourcePool::releaseOwnedGeometry(*vertices, id);
					}
					pool::GlobalResourcePool::releaseOwnedBuffer(std::move(vertices));
					pool::GlobalResourcePool::releaseOwnedBuffer(std::move(indices));
				}
			)
		);
	} catch (...) {
		if (geometry != GeometryId {}) {
			pool_->geometryTables().remove(geometry);
		}
		throw;
	}

	dst->setAssociation(request_);

	return dst;
}

/**/

static Buffer createStageBuffer(cref<sptr<Device>> device_, const u64 byteSize_) {

	Buffer stage {};

	/**
	 * Setup vulkan stage buffer to eager load geometry
	 */
	vk::BufferCreateInfo bci {
		vk::BufferCreateFlags(),
		MAX(byteSize_, 128uLL),
		vk::BufferUsageFlagBits::eTransferSrc,
		vk::SharingMode::eExclusive,
		0,
		nullptr
	};

	stage.buffer = device_->vkDevice().createBuffer(bci);
	stage.device = device_->vkDevice();

	const auto allocResult {
		memory::allocate(
			*device_->allocator(),
			device_,
			stage.buffer,
			MemoryProperties { MemoryProperty::eHostVisible | MemoryProperty::eHostCoherent },
			stage.memory
		)
	};
	assert(stage.buffer);
	assert(stage.memory);

	stage.size = stage.memory->size;
	stage.usageFlags = vk::BufferUsageFlagBits::eTransferSrc;

	/**
	 *
	 */
	stage.bind();

	return stage;
}
