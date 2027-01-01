#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "HostBuffer.hpp"
#include "MillionScene.hpp"
#include "SceneTablesUpload.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::test::gpu;

namespace gpuScene = hg::engine::graphics::scene;

namespace {
	constexpr auto cellsPerAxis = 8u;
	constexpr auto cellCount = cellsPerAxis * cellsPerAxis;
	constexpr auto cellMetres = 256u;
	constexpr auto meshesPerSubmit = 100uz;
	constexpr auto recordWords = sizeof(InstanceTransform) / sizeof(u32);

	[[nodiscard]] u32 below(ref<std::mt19937_64> random_, const u32 bound_);

	/** Metres in [origin_, origin_ + extent_), in steps of 1/1024 m. */
	[[nodiscard]] f32 metres(ref<std::mt19937_64> random_, const u32 origin_, const u32 extent_);

	[[nodiscard]] math::fmat4 placement(ref<std::mt19937_64> random_, ref<const math::fvec3> position_);

	void buildStrip(const u32 triangles_, ref<Vector<vertex>> vertices_, ref<Vector<u32>> indices_);
}

namespace hg::test::gpu {
	MillionScene makeMillionScene(const u64 seed_, const u32 instances_, const u32 geometries_) {
		auto random = std::mt19937_64 { seed_ };
		auto scene = MillionScene {};

		scene.geometries.reserve(geometries_);
		for (auto i = 0u; i < geometries_; ++i) {
			const auto triangles = 500u + below(random, 4501u);
			const auto first = 1u + below(random, triangles - 1u);
			scene.geometries.push_back({ .triangles = triangles, .sections = { first, triangles - first } });
		}

		const auto statics = instances_ / 10u * 9u;
		scene.instances.reserve(instances_);
		const auto add = [&](const u32 cellX_, const u32 cellZ_, const f32 x_, const f32 z_, const bool isStatic_) {
			const auto y = metres(random, 0u, 32u);
			scene.instances.push_back(
				{
					.world = placement(random, math::fvec3 { x_, y, z_ }),
					.cell = math::ivec3 { static_cast<s32>(cellX_), 0, static_cast<s32>(cellZ_) },
					.geometry = below(random, geometries_),
					.isStatic = isStatic_
				}
			);
		};

		for (auto cell = 0u; cell < cellCount; ++cell) {
			const auto count = statics / cellCount + (cell < statics % cellCount ? 1u : 0u);
			const auto cellX = cell % cellsPerAxis;
			const auto cellZ = cell / cellsPerAxis;
			for (auto i = 0u; i < count; ++i) {
				const auto x = metres(random, cellX * cellMetres, cellMetres);
				const auto z = metres(random, cellZ * cellMetres, cellMetres);
				add(cellX, cellZ, x, z, true);
			}
		}

		for (auto i = statics; i < instances_; ++i) {
			const auto x = metres(random, 0u, cellsPerAxis * cellMetres);
			const auto z = metres(random, 0u, cellsPerAxis * cellMetres);
			add(static_cast<u32>(x) / cellMetres, static_cast<u32>(z) / cellMetres, x, z, false);
		}

		return scene;
	}

	MillionScene makeDecisionMix(const u64 seed_) {
		constexpr auto geometryCount = 100'000u + 60'000u + 300u;
		auto scene = makeMillionScene(seed_);
		scene.geometries.assign(geometryCount, SceneGeometry { .triangles = 64u, .sections = { 32u, 32u } });

		auto geometries = Vector<u32> {};
		geometries.reserve(scene.instances.size());
		for (auto geometry = 0u; geometry < geometryCount; ++geometry) {
			const auto instances = geometry < 100'000u ? 1uz : geometry < 160'000u ? 10uz : 1000uz;
			geometries.insert(geometries.end(), instances, geometry);
		}

		::hg::assertrt(geometries.size() == scene.instances.size());
		auto random = std::mt19937_64 { seed_ };
		std::ranges::shuffle(geometries, random);
		for (const auto& [instance, geometry] : std::views::zip(scene.instances, geometries)) {
			instance.geometry = geometry;
		}

		return scene;
	}
}

namespace hg::test {
	void MillionSceneRunner::TearDown() {
		_tables.reset();
		if (_queue != nullptr) {
			_queue->drain();
		}

		// the order of the transformer's deleter
		auto vertices = ptr<const SparseBufferView> { nullptr };
		for (const auto& mesh : _meshes) {
			vertices = mesh.vertices != nullptr ? mesh.vertices.get() : vertices;
			if (vertices != nullptr) {
				pool::GlobalResourcePool::releaseOwnedGeometry(*vertices, mesh.geometry);
			}
		}

		for (auto& mesh : _meshes) {
			if (mesh.vertices != nullptr) {
				pool::GlobalResourcePool::releaseOwnedBuffer(std::move(mesh.vertices));
			}

			if (mesh.indices != nullptr) {
				pool::GlobalResourcePool::releaseOwnedBuffer(std::move(mesh.indices));
			}
		}
		_meshes.clear();

		gpu::EditorSceneBoot::TearDown();
	}

	void MillionSceneRunner::fill(const u32 instances_, const u32 geometries_) {
		fill(makeMillionScene(1uLL, instances_, geometries_));
	}

	void MillionSceneRunner::fill(mref<MillionScene> scene_) {
		_scene = std::move(scene_);

		auto uploaded = false;
		awaitOnFiber([&] { uploaded = uploadMeshes(); });
		ASSERT_TRUE(uploaded) << "pool allocation or geometry registration failed after " << _meshes.size() << " meshes";

		_queue = make_smr<RetireQueue>();
		// The bench takes once, so nothing may be deferred.
		const auto budget = GpuSceneBudget { .uploadBytesPerFrame = _scene.instances.size() * spawnUploadBytes };
		_tables = make_uptr<gpuScene::GpuSceneTables>(_queue, device(), budget);
		_ids.resize(_scene.instances.size());

		const auto start = std::chrono::steady_clock::now();

		auto centres = Vector<math::fvec3> {};
		for (auto first = 0uz; first < _scene.instances.size() && _scene.instances[first].isStatic;) {
			const auto cell = _scene.instances[first].cell;
			centres.clear();
			auto end = first;
			for (; end < _scene.instances.size() && _scene.instances[end].isStatic && _scene.instances[end].cell == cell; ++end) {
				centres.emplace_back(_scene.instances[end].world[3]);
			}

			const auto group = _tables->allocateGroup(cell, true, centres, std::span { _ids }.subspan(first, end - first));
			ASSERT_TRUE(group.has_value()) << "static group allocation failed at instance " << first;
			first = end;
		}

		for (auto idx = 0uz; idx < _scene.instances.size(); ++idx) {
			const auto& instance = _scene.instances[idx];
			if (not instance.isStatic) {
				const auto id = _tables->allocateDynamic();
				ASSERT_TRUE(id.has_value()) << "dynamic allocation failed at instance " << idx;
				_ids[idx] = *id;
			}
			writeInstance(*_tables, _ids[idx], { .world = instance.world, .geometry = _meshes[instance.geometry].geometry });
		}

		const auto filled = std::chrono::steady_clock::now();
		auto uploads = _tables->takeUploads();
		const auto taken = std::chrono::steady_clock::now();

		fillMillis = std::chrono::duration<f64, std::milli>(filled - start).count();
		takeMillis = std::chrono::duration<f64, std::milli>(taken - filled).count();
		uploadedBytes = 0uLL;
		for (const auto& upload : uploads.tables) {
			uploadedBytes += upload.bytes.size();
		}
		uploadedBytes += uploads.moves.size() * sizeof(ScatterEntry);

		_words = run(uploads);
		_tables->accept(std::move(uploads));
	}

	void MillionSceneRunner::expectScene() const {
		const auto& transforms = _words[static_cast<u32>(SceneTable::eInstanceTransform)];
		const auto& refs = _words[static_cast<u32>(SceneTable::eInstanceRefs)];
		const auto& blocks = _words[static_cast<u32>(SceneTable::eInstanceBlocks)];
		const auto& counts = _words[static_cast<u32>(SceneTable::eSceneCounts)];

		ASSERT_EQ(recordAt<gpuScene::SceneCounts>(counts, 0uLL).instanceCount, _scene.instances.size());
		const auto slots = recordAt<gpuScene::SceneCounts>(counts, 0uLL).instanceHighWater;
		ASSERT_GE(transforms.size(), slots * recordWords);
		ASSERT_GE(refs.size(), slots * (sizeof(InstanceRefs) / sizeof(u32)));

		auto owners = Vector<InstanceBlock>(slots);
		auto owned = Vector<bool>(slots);
		const auto blockCount = recordAt<gpuScene::SceneCounts>(counts, 0uLL).blockHighWater;
		ASSERT_GE(blocks.size(), blockCount * (sizeof(InstanceBlock) / sizeof(u32)));
		for (auto block = 0u; block < blockCount; ++block) {
			const auto record = recordAt<InstanceBlock>(blocks, block);
			for (auto slot = record.first; slot < record.first + (record.count & 0x1FFu) && slot < slots; ++slot) {
				owners[slot] = record;
				owned[slot] = true;
			}
		}

		auto wrongTransforms = 0uz;
		auto wrongRefs = 0uz;
		auto wrongBlocks = 0uz;
		for (auto idx = 0uz; idx < _scene.instances.size(); ++idx) {
			const auto& instance = _scene.instances[idx];
			const auto slot = _ids[idx].index;
			ASSERT_LT(slot, slots);

			const auto& world = instance.world;
			const auto transform = recordAt<InstanceTransform>(transforms, slot);
			wrongTransforms += transform.row0 != math::fvec4 { world[0].x, world[1].x, world[2].x, world[3].x } ||
				transform.row1 != math::fvec4 { world[0].y, world[1].y, world[2].y, world[3].y } ||
				transform.row2 != math::fvec4 { world[0].z, world[1].z, world[2].z, world[3].z } ||
				transform.cell != math::ivec3 { 0 };

			const auto ref = recordAt<InstanceRefs>(refs, slot);
			const auto expected = InstanceWrite {};
			wrongRefs += ref.geometry != _meshes[instance.geometry].geometry || ref.materialBase != expected.materialBase ||
				ref.flags != (expected.flags | static_cast<u32>(InstanceFlag::eUniformScale)) ||
				ref.layerMask != expected.layerMask;

			const auto& block = owners[slot];
			const auto isStatic = (block.flags & static_cast<u32>(BlockFlag::eStatic)) != 0u;
			wrongBlocks += not owned[slot] || isStatic != instance.isStatic ||
				(instance.isStatic && block.cell != instance.cell);
		}

		EXPECT_EQ(wrongTransforms, 0uz);
		EXPECT_EQ(wrongRefs, 0uz);
		EXPECT_EQ(wrongBlocks, 0uz);
	}

	bool MillionSceneRunner::uploadMeshes() {
		const auto& device = _pool->device();
		auto* const cmdQueue = device->transferQueue();
		auto* const cmdPool = cmdQueue->pool();

		auto vertices = Vector<vertex> {};
		auto indices = Vector<u32> {};
		auto owner = 0uz;
		_meshes.reserve(_scene.geometries.size());

		for (auto first = 0uz; first < _scene.geometries.size(); first += meshesPerSubmit) {
			const auto last = std::min(first + meshesPerSubmit, _scene.geometries.size());

			auto stageSize = 0uLL;
			for (auto idx = first; idx < last; ++idx) {
				const auto triangles = u64 { _scene.geometries[idx].triangles };
				stageSize += (triangles + 2uLL) * sizeof(vertex) + triangles * 3uLL * sizeof(u32);
			}
			const auto stage = HostBuffer { device, stageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
			const auto staged = reinterpret_cast<ptr<std::byte>>(stage.words().data());
			auto offset = 0uLL;
			auto copies = Vector<std::pair<VkBuffer, vk::BufferCopy>> {};

			for (auto idx = first; idx < last; ++idx) {
				const auto& geometry = _scene.geometries[idx];
				const auto shared = idx != 0uz && geometry == _scene.geometries[idx - 1uz];
				if (not shared) {
					owner = idx;
					buildStrip(geometry.triangles, vertices, indices);
				}

				const auto vertexSize = sizeof(vertex) * vertices.size();
				const auto indexSize = sizeof(u32) * indices.size();

				auto& mesh = _meshes.emplace_back();
				if (not shared) {
					mesh.indices = _pool->allocateIndexBuffer({ indexSize });
					mesh.vertices = _pool->allocateVertexBuffer({ vertexSize });
					if (mesh.indices == nullptr || mesh.vertices == nullptr) {
						return false;
					}
				}

				const auto copy = [&](ref<const SparseBufferView> target_, ptr<const void> data_, const u64 size_) {
					std::memcpy(staged + offset, data_, size_);
					copies.emplace_back(target_.owner().vkBuffer(), vk::BufferCopy { offset, target_.offset(), size_ });
					offset += size_;
				};
				if (not shared) {
					copy(*mesh.indices, indices.data(), indexSize);
					copy(*mesh.vertices, vertices.data(), vertexSize);
				}

				const auto& buffers = _meshes[owner];
				const auto indexBase = static_cast<u32>(buffers.indices->offset() / sizeof(u32));
				const auto sections = std::array {
					IndexRange { indexBase, geometry.sections[0] * 3u },
					IndexRange { indexBase + geometry.sections[0] * 3u, geometry.sections[1] * 3u }
				};
				const auto bounds = computeBounds(vertices);
				mesh.geometry = _pool->geometryTables().add(
					{
						.localSphere = bounds.localSphere,
						.localMin = bounds.localMin,
						.localMax = bounds.localMax,
						.vertexOffset = static_cast<u32>(buffers.vertices->offset() / sizeof(vertex)),
						.sections = sections
					},
					_pool->poolLimits()
				).value_or(GeometryId {});
				if (mesh.geometry == GeometryId {}) {
					return false;
				}
			}

			// nothing reads the meshes yet; a runner that draws them must add the transformer's post-copy barrier
			const auto lock = std::scoped_lock { cmdPool->lck() };
			auto cmd = cmdPool->make();
			cmd.begin();
			for (const auto& [target, region] : copies) {
				cmd.vkCommandBuffer().copyBuffer(stage.buffer.buffer, target, 1uL, &region);
			}
			cmd.end();
			cmd.submitWait();
			cmd.release();
		}
		return true;
	}
}

/**/

namespace {
	u32 below(ref<std::mt19937_64> random_, const u32 bound_) {
		return static_cast<u32>(random_() % bound_);
	}

	f32 metres(ref<std::mt19937_64> random_, const u32 origin_, const u32 extent_) {
		return static_cast<f32>(origin_ * 1024u + below(random_, extent_ * 1024u)) / 1024.F;
	}

	math::fmat4 placement(ref<std::mt19937_64> random_, ref<const math::fvec3> position_) {
		constexpr auto cosines = std::array { 1.F, 0.F, -1.F, 0.F };
		const auto turn = below(random_, 4u);
		const auto c = cosines[turn];
		const auto s = cosines[(turn + 3u) % 4u];
		const auto scale = static_cast<f32>(512u + below(random_, 1537u)) / 1024.F;

		auto world = math::fmat4 { 1.F };
		world[0] = math::fvec4 { c * scale, 0.F, -s * scale, 0.F };
		world[1] = math::fvec4 { 0.F, scale, 0.F, 0.F };
		world[2] = math::fvec4 { s * scale, 0.F, c * scale, 0.F };
		world[3] = math::fvec4 { position_, 1.F };
		return world;
	}

	void buildStrip(const u32 triangles_, ref<Vector<vertex>> vertices_, ref<Vector<u32>> indices_) {
		const auto count = triangles_ + 2u;
		vertices_.clear();
		for (auto i = 0u; i < count; ++i) {
			const auto x = static_cast<f32>(i / 2u) / static_cast<f32>(count / 2u);
			vertices_.push_back(
				vertex {
					{ x, static_cast<f32>(i & 1u), 0.F },
					vertex::color_type { 255u },
					math::vec3_zero,
					math::vec3_up,
					math::vec3_zero
				}
			);
		}

		indices_.clear();
		for (auto i = 0u; i < triangles_; ++i) {
			const auto odd = i & 1u;
			indices_.insert(indices_.end(), { i + odd, i + 1u - odd, i + 2u });
		}
	}
}
