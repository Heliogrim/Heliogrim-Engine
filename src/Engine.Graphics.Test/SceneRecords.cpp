#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;

namespace {
	struct CameraRelativeSample {
		math::ivec3 cell;
		math::fvec3 offset;
		math::ivec3 camCell;
		math::fvec3 camOffset;
	};

	[[nodiscard]] CameraRelativeSample cameraRelativeSample(const u32 index_) noexcept;
}

namespace hg::test {
	TEST(SceneRecords, Ids) {
		EXPECT_EQ(InstanceId {}.index, 0xFFFFFFFFu);
		EXPECT_EQ(GeometryId {}.index, 0xFFFFFFFFu);
		EXPECT_EQ((InstanceId { 1u, 2u }), (InstanceId { 1u, 2u }));
		EXPECT_NE((InstanceId { 1u, 2u }), (InstanceId { 1u, 3u }));
		EXPECT_EQ(GeometryId { 4u }, GeometryId { 4u });
		EXPECT_NE(GeometryId { 4u }, GeometryId {});
	}

	TEST(SceneRecords, InstanceTransformLayout) {
		EXPECT_EQ(sizeof(InstanceTransform), 64uz);
		EXPECT_EQ(alignof(InstanceTransform), 16uz);
		EXPECT_EQ(offsetof(InstanceTransform, row0), 0uz);
		EXPECT_EQ(offsetof(InstanceTransform, row1), 16uz);
		EXPECT_EQ(offsetof(InstanceTransform, row2), 32uz);
		EXPECT_EQ(offsetof(InstanceTransform, cell), 48uz);
		EXPECT_EQ(offsetof(InstanceTransform, reserved), 60uz);
		EXPECT_TRUE((std::is_same_v<InstancePrevious, InstanceTransform>));
	}

	TEST(SceneRecords, InstanceRefsLayout) {
		EXPECT_EQ(sizeof(InstanceRefs), 32uz);
		EXPECT_EQ(alignof(InstanceRefs), 4uz);
		EXPECT_EQ(offsetof(InstanceRefs, geometry), 0uz);
		EXPECT_EQ(offsetof(InstanceRefs, materialBase), 4uz);
		EXPECT_EQ(offsetof(InstanceRefs, flags), 8uz);
		EXPECT_EQ(offsetof(InstanceRefs, deform), 12uz);
		EXPECT_EQ(offsetof(InstanceRefs, layerMask), 16uz);
		EXPECT_EQ(offsetof(InstanceRefs, customData), 20uz);
		EXPECT_EQ(offsetof(InstanceRefs, reserved), 28uz);
		EXPECT_EQ(InstanceRefs {}.layerMask, 1u);
	}

	TEST(SceneRecords, Defaults) {
		constexpr auto refs = InstanceRefs {};
		EXPECT_EQ(refs.geometry, GeometryId {});
		EXPECT_EQ(refs.geometry.index, 0xFFFFFFFFu);
		EXPECT_EQ(refs.materialBase, 0u);
		EXPECT_EQ(refs.flags, 0u);
		EXPECT_EQ(refs.deform, 0u);
		EXPECT_EQ(refs.layerMask, defaultLayerMask);
		EXPECT_EQ(refs.customData, (std::array<u32, 2> {}));
		EXPECT_EQ(refs.reserved, 0u);
		EXPECT_EQ(InstanceTransform {}.reserved, 0u);
	}

	TEST(SceneRecords, InstanceFlagBits) {
		EXPECT_EQ(std::to_underlying(InstanceFlag::eVisible), 1u << 0);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eCastShadow), 1u << 1);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eUniformScale), 1u << 2);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eMirrored), 1u << 3);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eEscaped), 1u << 4);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eEditorSelected), 1u << 5);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eRtVisible), 1u << 6);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eRtOpaque), 1u << 7);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eRtMask), 0x0000FF00u);
		EXPECT_EQ(std::to_underlying(InstanceFlag::eGame), 0xFFFF0000u);
	}

	TEST(SceneRecords, InstanceBlockLayout) {
		EXPECT_EQ(sizeof(InstanceBlock), 48uz);
		EXPECT_EQ(alignof(InstanceBlock), 4uz);
		EXPECT_EQ(offsetof(InstanceBlock, cell), 0uz);
		EXPECT_EQ(offsetof(InstanceBlock, first), 12uz);
		EXPECT_EQ(offsetof(InstanceBlock, min), 16uz);
		EXPECT_EQ(offsetof(InstanceBlock, count), 28uz);
		EXPECT_EQ(offsetof(InstanceBlock, max), 32uz);
		EXPECT_EQ(offsetof(InstanceBlock, flags), 44uz);
	}

	TEST(SceneRecords, BlockFlagBits) {
		EXPECT_EQ(std::to_underlying(BlockFlag::eNoBlockCull), 1u << 0);
		EXPECT_EQ(std::to_underlying(BlockFlag::eIndirect), 1u << 1);
		EXPECT_EQ(std::to_underlying(BlockFlag::eEscapedList), 1u << 2);
		EXPECT_EQ(std::to_underlying(BlockFlag::eStatic), 1u << 3);
		EXPECT_EQ(std::to_underlying(BlockFlag::eInner), 1u << 4);
	}

	TEST(SceneRecords, PackCountRoundTrip) {
		for (const auto count : { 0u, 256u }) {
			const auto packed = packCount(count, 128.F);
			EXPECT_EQ(packed & 0x1FFu, count);
			EXPECT_EQ(packed & 0xFE00u, 0u);
			EXPECT_EQ(glm::unpackHalf2x16(packed >> 16).x, 128.F);
		}
	}

	TEST(SceneRecords, PackCountNeverStoresASmallerDistance) {
		constexpr auto inf = std::numeric_limits<f32>::infinity();
		const auto stored = [](const f32 distance_) { return glm::unpackHalf2x16(packCount(1u, distance_) >> 16).x; };

		// f16 steps by 2 above 2048, so this sits between two values and nearest-rounding would go down.
		EXPECT_EQ(stored(2048.5F), 2050.F);
		EXPECT_EQ(stored(65504.F), 65504.F);
		EXPECT_EQ(stored(65505.F), inf);
		EXPECT_EQ(stored(1.e9F), inf);
		EXPECT_EQ(stored(inf), inf);
		EXPECT_EQ(stored(0.F), 0.F);
	}

	TEST(SceneRecords, SceneCountsAndCullClassLayout) {
		EXPECT_EQ(sizeof(SceneCounts), 64uz);
		EXPECT_EQ(offsetof(SceneCounts, instanceCount), 0uz);
		EXPECT_EQ(offsetof(SceneCounts, instanceHighWater), 4uz);
		EXPECT_EQ(offsetof(SceneCounts, blockCount), 8uz);
		EXPECT_EQ(offsetof(SceneCounts, blockHighWater), 12uz);
		EXPECT_EQ(offsetof(SceneCounts, escapedCount), 16uz);
		EXPECT_EQ(offsetof(SceneCounts, escapedHighWater), 20uz);
		EXPECT_EQ(offsetof(SceneCounts, cullClassCount), 24uz);
		EXPECT_EQ(offsetof(SceneCounts, cullClassHighWater), 28uz);
		EXPECT_EQ(offsetof(SceneCounts, reserved), 32uz);

		EXPECT_EQ(sizeof(CullClass), 16uz);
		EXPECT_EQ(offsetof(CullClass, maxDistance), 0uz);
		EXPECT_EQ(offsetof(CullClass, minScreenSize), 4uz);
		EXPECT_EQ(offsetof(CullClass, shadowMaxDistance), 8uz);
		EXPECT_EQ(offsetof(CullClass, lodBias), 12uz);
	}

	TEST(SceneRecords, GeometryLayout) {
		EXPECT_EQ(sizeof(GeometryHeader), 16uz);
		EXPECT_EQ(sizeof(GeometryEntry), 64uz);
		EXPECT_EQ(alignof(GeometryEntry), 16uz);
		EXPECT_EQ(offsetof(GeometryEntry, header), 0uz);
		EXPECT_EQ(offsetof(GeometryEntry, localMin), 16uz);
		EXPECT_EQ(offsetof(GeometryEntry, kind), 28uz);
		EXPECT_EQ(offsetof(GeometryEntry, localMax), 32uz);
		EXPECT_EQ(offsetof(GeometryEntry, sectionCount), 44uz);
		EXPECT_EQ(offsetof(GeometryEntry, payload), 48uz);
		EXPECT_EQ(std::to_underlying(GeometryKind::eLegacy), 0u);
		EXPECT_EQ(std::to_underlying(GeometryKind::eCluster), 1u);
		EXPECT_EQ(std::to_underlying(GeometryKind::eProcedural), 2u);

		EXPECT_EQ(sizeof(GeometrySection), 16uz);
		EXPECT_EQ(offsetof(GeometrySection, firstIndex), 0uz);
		EXPECT_EQ(offsetof(GeometrySection, indexCount), 4uz);
		EXPECT_EQ(offsetof(GeometrySection, vertexOffset), 8uz);
		EXPECT_EQ(offsetof(GeometrySection, flags), 12uz);

		EXPECT_EQ(sizeof(MaterialSlot), 16uz);
		EXPECT_EQ(offsetof(MaterialSlot, classId), 0uz);
		EXPECT_EQ(offsetof(MaterialSlot, texture), 4uz);
	}

	TEST(CameraRelativeHost, MeetsBoundOverHashedPositions) {
		for (auto index = 0u; index < 0x10000u; ++index) {
			const auto s = cameraRelativeSample(index);
			const auto actual = cameraRelative(s.cell, s.offset, s.camCell, s.camOffset, 256.F);

			for (auto axis = 0uz; axis < 3uz; ++axis) {
				const auto expected = (static_cast<f64>(s.cell[axis]) - static_cast<f64>(s.camCell[axis])) * 256.0 +
					(static_cast<f64>(s.offset[axis]) - static_cast<f64>(s.camOffset[axis]));
				const auto bound = 0x1p-15 + 0x1p-24 * std::abs(expected);
				ASSERT_LE(std::abs(static_cast<f64>(actual[axis]) - expected), bound) << index << " axis " << axis;
			}
		}
	}

	TEST(CameraRelativeHost, EqualCellsGiveTheOffsetDifference) {
		const auto cell = math::ivec3 { 1000000000, -1000000000, 39000 };
		const auto actual = cameraRelative(cell, { 1.5F, -127.25F, 3.F }, cell, { 0.25F, 100.F, -3.F }, 256.F);
		EXPECT_EQ(actual, (math::fvec3 { 1.25F, -227.25F, 6.F }));
	}

	// Cells beyond 2^24 are not all representable in f32: converted first, these neighbours would coincide.
	TEST(CameraRelativeHost, SubtractsCellsAsIntegers) {
		const auto actual = cameraRelative(
			{ 16777217, -16777217, 33554433 },
			math::fvec3 { 0.F },
			{ 16777216, -16777216, 33554432 },
			math::fvec3 { 0.F },
			256.F
		);
		EXPECT_EQ(actual, (math::fvec3 { 256.F, -256.F, 256.F }));
	}
}

/**/

namespace {
	// Same generator as the GPU test `CameraRelative`.
	CameraRelativeSample cameraRelativeSample(const u32 index_) noexcept {

		const auto hash = [index_](const u32 salt_) {
			const auto state = (index_ * 16u + salt_) * 747796405u + 2891336453u;
			const auto word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
			return (word >> 22u) ^ word;
		};
		const auto wide = [&hash](const u32 salt_) { return static_cast<s32>(hash(salt_) % 78001u) - 39000; };
		const auto signed24 = [&hash](const u32 salt_) { return static_cast<f32>(static_cast<s32>(hash(salt_) >> 8u) - 8388608); };

		auto sample = CameraRelativeSample {};
		for (auto axis = 0uz; axis < 3uz; ++axis) {
			const auto salt = static_cast<u32>(axis);
			sample.camCell[axis] = wide(salt);
			sample.cell[axis] = (index_ & 1u) == 0u ?
				sample.camCell[axis] + static_cast<s32>(hash(3u + salt) % 9u) - 4 :
				wide(3u + salt);
			if ((index_ & 3u) == 0u) {
				sample.cell[axis] += 1 << 30;
				sample.camCell[axis] += 1 << 30;
			}
			sample.offset[axis] = signed24(6u + salt) * 0x1p-16F;
			sample.camOffset[axis] = signed24(9u + salt) * 0x1p-15F;
		}
		return sample;
	}
}
