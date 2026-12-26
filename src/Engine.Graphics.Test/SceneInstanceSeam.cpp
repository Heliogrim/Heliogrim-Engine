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
	constexpr auto coveredMask = 0x1FFu;

	struct SeamTables {
	public:
		SeamTables();

	public:
		Arc<RetireQueue> queue;
		GpuSceneTables tables;
		std::array<Vector<u8>, sceneTableCount> bytes {};
		std::array<std::size_t, sceneTableCount> regions {};
		std::size_t moves = 0uz;

	public:
		void take();

		template <typename Record_>
		[[nodiscard]] Record_ at(const SceneTable table_, const u32 index_) const {
			auto record = Record_ {};
			const auto& table = bytes[static_cast<u32>(table_)];
			const auto offset = index_ * sizeof(Record_);
			EXPECT_LE(offset + sizeof(Record_), table.size());
			if (offset + sizeof(Record_) <= table.size()) {
				std::memcpy(&record, table.data() + offset, sizeof(Record_));
			}
			return record;
		}

		[[nodiscard]] InstanceTransform transform(const InstanceId id_) const {
			return at<InstanceTransform>(SceneTable::eInstanceTransform, id_.index);
		}

		[[nodiscard]] InstanceRefs refs(const InstanceId id_) const {
			return at<InstanceRefs>(SceneTable::eInstanceRefs, id_.index);
		}

		[[nodiscard]] u32 flagsOf(const InstanceId id_, ref<const InstanceWrite> write_);
	};

	[[nodiscard]] math::fmat4 basis(ref<const math::fvec3> x_, ref<const math::fvec3> y_, ref<const math::fvec3> z_);

	[[nodiscard]] bool has(const u32 flags_, const InstanceFlag flag_);
}

namespace hg::test {
	TEST(SceneInstanceSeam, TranslationLandsInTheFourthColumnOfTheRows) {
		const auto split = splitTranslation({ 1.F, 2.F, 3.F });
		EXPECT_EQ(split.cell, (math::ivec3 { 0, 0, 0 }));
		EXPECT_EQ(split.offset, (math::fvec3 { 1.F, 2.F, 3.F }));

		auto t = SeamTables {};
		const auto id = *t.tables.allocateDynamic();
		auto world = basis({ 1.F, 2.F, 3.F }, { 4.F, 5.F, 6.F }, { 7.F, 8.F, 10.F });
		world[3] = math::fvec4 { 4.F, 5.F, 6.F, 1.F };
		writeInstance(t.tables, id, { .world = world, .geometry = { 3u }, .materialBase = 7u, .layerMask = 6u });
		t.take();

		const auto transform = t.transform(id);
		EXPECT_EQ(transform.row0, (math::fvec4 { 1.F, 4.F, 7.F, 4.F }));
		EXPECT_EQ(transform.row1, (math::fvec4 { 2.F, 5.F, 8.F, 5.F }));
		EXPECT_EQ(transform.row2, (math::fvec4 { 3.F, 6.F, 10.F, 6.F }));
		EXPECT_EQ(transform.cell, (math::ivec3 { 0, 0, 0 }));

		const auto refs = t.refs(id);
		EXPECT_EQ(refs.geometry, GeometryId { 3u });
		EXPECT_EQ(refs.materialBase, 7u);
		EXPECT_EQ(refs.layerMask, 6u);
		EXPECT_TRUE(has(refs.flags, InstanceFlag::eVisible));
		EXPECT_TRUE(has(refs.flags, InstanceFlag::eCastShadow));
	}

	TEST(SceneInstanceSeam, NegativeDeterminantIsMirrored) {
		auto t = SeamTables {};
		const auto id = *t.tables.allocateDynamic();
		const auto mirrored = basis({ -1.F, 0.F, 0.F }, { 0.F, 1.F, 0.F }, { 0.F, 0.F, 1.F });
		EXPECT_TRUE(has(t.flagsOf(id, { .world = mirrored }), InstanceFlag::eMirrored));

		const auto flags = static_cast<u32>(InstanceFlag::eMirrored);
		EXPECT_FALSE(has(t.flagsOf(id, { .flags = flags }), InstanceFlag::eMirrored));
	}

	TEST(SceneInstanceSeam, EqualScaleOfOrthogonalAxesIsUniform) {
		auto t = SeamTables {};
		const auto id = *t.tables.allocateDynamic();
		const auto uniform = [&](ref<const math::fmat4> world_) {
			const auto flags = static_cast<u32>(InstanceFlag::eUniformScale);
			return has(t.flagsOf(id, { .world = world_, .flags = flags }), InstanceFlag::eUniformScale);
		};

		EXPECT_TRUE(uniform(basis({ 0.F, 3.F, 0.F }, { -3.F, 0.F, 0.F }, { 0.F, 0.F, 3.F })));
		EXPECT_FALSE(uniform(basis({ 1.F, 0.F, 0.F }, { 0.F, 2.F, 0.F }, { 0.F, 0.F, 1.F })));
		EXPECT_FALSE(uniform(basis({ 5.F, 0.F, 0.F }, { 3.F, 4.F, 0.F }, { 0.F, 0.F, 5.F })));
		EXPECT_FALSE(uniform(basis({}, {}, {})));
		constexpr auto infinity = std::numeric_limits<f32>::infinity();
		EXPECT_FALSE(uniform(basis({ infinity, 0.F, 0.F }, { 0.F, 1.F, 0.F }, { 0.F, 0.F, 1.F })));
	}

	TEST(SceneInstanceSeam, CallerFlagsSurviveBesideTheDerivedOnes) {
		auto t = SeamTables {};
		const auto id = *t.tables.allocateDynamic();
		constexpr auto gameBit = 1u << 16;
		const auto kept = static_cast<u32>(InstanceFlag::eEditorSelected) | gameBit;
		const auto derived = static_cast<u32>(InstanceFlag::eMirrored) | static_cast<u32>(InstanceFlag::eUniformScale);
		const auto mirrored = basis({ -1.F, 0.F, 0.F }, { 0.F, 2.F, 0.F }, { 0.F, 0.F, 1.F });
		const auto plain = basis({ 1.F, 0.F, 0.F }, { 0.F, 2.F, 0.F }, { 0.F, 0.F, 1.F });

		EXPECT_EQ(
			t.flagsOf(id, { .world = mirrored, .flags = kept | derived }),
			kept | static_cast<u32>(InstanceFlag::eMirrored)
		);
		EXPECT_EQ(t.flagsOf(id, { .world = plain, .flags = kept | derived }), kept);
	}

	TEST(SceneInstanceSeam, UnchangedWriteMarksNothing) {
		auto t = SeamTables {};
		const auto id = *t.tables.allocateDynamic();
		const auto write = InstanceWrite { .geometry = { 3u } };
		writeInstance(t.tables, id, write);
		t.take();

		writeInstance(t.tables, id, write);
		t.take();
		EXPECT_EQ(t.regions[static_cast<u32>(SceneTable::eInstanceTransform)], 0uz);
		EXPECT_EQ(t.regions[static_cast<u32>(SceneTable::eInstanceRefs)], 0uz);
		EXPECT_EQ(t.moves, 0uz);
	}

	TEST(SceneInstanceSeam, GeometryOrMaterialChangeRewritesTheRefs) {
		auto t = SeamTables {};
		const auto id = *t.tables.allocateDynamic();
		writeInstance(t.tables, id, { .geometry = { 3u } });
		t.take();

		writeInstance(t.tables, id, { .geometry = { 4u } });
		t.take();
		EXPECT_EQ(t.refs(id).geometry, GeometryId { 4u });
		EXPECT_EQ(t.regions[static_cast<u32>(SceneTable::eInstanceTransform)], 0uz);
		EXPECT_EQ(t.moves, 0uz);

		writeInstance(t.tables, id, { .geometry = { 4u }, .materialBase = 9u });
		t.take();
		EXPECT_EQ(t.refs(id).materialBase, 9u);
	}

	TEST(SceneInstanceSeam, RemoveClearsVisibleAndLowersTheBlockCount) {
		auto t = SeamTables {};
		const auto first = *t.tables.allocateDynamic();
		const auto second = *t.tables.allocateDynamic();
		const auto& highest = first.index < second.index ? second : first;
		writeInstance(t.tables, first, { .geometry = { 3u } });
		writeInstance(t.tables, second, { .geometry = { 3u } });
		t.take();
		const auto before = t.at<InstanceBlock>(SceneTable::eInstanceBlocks, 0u).count & coveredMask;

		removeInstance(t.tables, highest);
		t.take();
		EXPECT_FALSE(has(t.refs(highest).flags, InstanceFlag::eVisible));
		EXPECT_EQ(t.at<InstanceBlock>(SceneTable::eInstanceBlocks, 0u).count & coveredMask, before - 1u);
	}

	TEST(SceneInstanceSeam, OnlyATeleportIsSentAsDiscontinuity) {
		auto t = SeamTables {};
		const auto id = t.tables.allocateDynamic();
		ASSERT_TRUE(id.has_value());
		const auto write = [&](const f32 x_, const bool teleported_) {
			auto world = math::fmat4 { 1.F };
			world[3] = math::fvec4 { x_, 0.F, 0.F, 1.F };
			writeInstance(t.tables, *id, { .world = world, .teleported = teleported_ });
			auto uploads = t.tables.takeUploads();
			const auto moves = uploads.moves;
			t.tables.accept(std::move(uploads));
			return moves;
		};
		write(0.F, false);

		const auto teleported = write(1.F, true);
		ASSERT_EQ(teleported.size(), 1uz);
		EXPECT_NE(teleported[0].flags & static_cast<u32>(ScatterFlag::eDiscontinuity), 0u);

		const auto moved = write(2.F, false);
		ASSERT_EQ(moved.size(), 1uz);
		EXPECT_EQ(moved[0].flags & static_cast<u32>(ScatterFlag::eDiscontinuity), 0u);
	}
}

/**/

namespace {
	SeamTables::SeamTables() :
		queue(make_smr<RetireQueue>()),
		tables(queue, {}, {}) {}

	void SeamTables::take() {
		auto uploads = tables.takeUploads();
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			const auto& upload = uploads.tables[i];
			bytes[i].resize(upload.size);
			regions[i] = upload.regions.size();

			auto source = 0uz;
			for (const auto& region : upload.regions) {
				EXPECT_LE(region.dstOffset + region.size, upload.size);
				if (region.dstOffset + region.size <= upload.size) {
					std::memcpy(bytes[i].data() + region.dstOffset, upload.bytes.data() + source, region.size);
				}
				source += region.size;
			}
		}
		auto& transforms = bytes[static_cast<u32>(SceneTable::eInstanceTransform)];
		moves = uploads.moves.size();
		for (const auto& move : uploads.moves) {
			const auto offset = move.dst * sizeof(InstanceTransform);
			std::memcpy(transforms.data() + offset, move.transform.data(), sizeof(InstanceTransform));
		}

		tables.accept(std::move(uploads));
	}

	u32 SeamTables::flagsOf(const InstanceId id_, ref<const InstanceWrite> write_) {
		writeInstance(tables, id_, write_);
		take();
		return refs(id_).flags;
	}

	math::fmat4 basis(ref<const math::fvec3> x_, ref<const math::fvec3> y_, ref<const math::fvec3> z_) {
		auto result = math::fmat4 { 1.F };
		result[0] = math::fvec4 { x_, 0.F };
		result[1] = math::fvec4 { y_, 0.F };
		result[2] = math::fvec4 { z_, 0.F };
		return result;
	}

	bool has(const u32 flags_, const InstanceFlag flag_) {
		return (flags_ & static_cast<u32>(flag_)) != 0u;
	}
}
