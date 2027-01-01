#include "pch.h"

/**/

#include "TestScene.hpp"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.Scene.Gpu;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::render::graph;

namespace {
	constexpr auto slotTables = std::array { SceneTable::eDrawSlots, SceneTable::eSlotIndex, SceneTable::eSlotBins };
	constexpr auto mirrored = static_cast<u32>(InstanceFlag::eMirrored);

	/** Keeps the slot tables as the GPU has them after the accepted uploads. */
	struct Scene :
		public test::TestScene {
	public:
		Scene() = default;

	public:
		std::array<Vector<_::byte>, sceneTableCount> gpu;
		SlotLayout layout;
		// Bytes the last upload sent of the three tables.
		u64 sent = 0uLL;

	public:
		void draw();

		void drawWithoutGeometry();

		/** The scene holds its upload back and keeps the changes. */
		void drawWithheld();

		[[nodiscard]] GeometryId mesh(const u32 sections_);

		InstanceId add(ref<const InstanceRefs> refs_);

		void put(const InstanceId id_, ref<const InstanceRefs> refs_);

		[[nodiscard]] u32 sectionOf(const GeometryId geometry_);

		/** As the cull shader finds the slot of a section. */
		[[nodiscard]] Opt<u32> find(
			const u32 section_,
			const u32 materialSlot_,
			const bool flipped_,
			const bool shadow_
		) const;

		/** A slot in both view kinds. */
		[[nodiscard]] bool draws(const u32 section_, const u32 materialSlot_ = 0u, const bool flipped_ = false) const;

	private:
		void apply(ref<const SceneUploads> uploads_);

		template <typename Record_>
		[[nodiscard]] Record_ at(const SceneTable table_, const u32 index_) const;
	};
}

namespace hg::test {
	TEST(SceneSlotKeys, EverySectionGetsASlotInBothViewKinds) {
		auto s = Scene {};
		const auto parts = s.mesh(3u);
		s.tables.setSlotBins(5u, { .visBin = 2u, .shadowBin = 1u });
		s.add({ .geometry = parts, .materialBase = 4u });
		s.draw();

		const auto first = s.sectionOf(parts);
		EXPECT_TRUE(s.draws(first, 4u));
		EXPECT_TRUE(s.draws(first + 1u, 5u));
		// Above the bins, so bin 0.
		EXPECT_TRUE(s.draws(first + 2u, 6u));
		EXPECT_FALSE(s.draws(first + 1u, 4u));
		EXPECT_FALSE(s.draws(first, 4u, true));
		EXPECT_EQ(s.layout.ranges.size(), 4uz);

		s.draw();
		EXPECT_EQ(s.sent, 0uLL);
	}

	TEST(SceneSlotKeys, InstanceMirroredLaterGetsAFlippedSlot) {
		auto s = Scene {};
		const auto id = s.add({ .geometry = s.cube });
		s.draw();
		EXPECT_FALSE(s.draws(s.sectionOf(s.cube), 0u, true));

		s.put(id, { .geometry = s.cube, .flags = mirrored });
		s.draw();
		EXPECT_TRUE(s.draws(s.sectionOf(s.cube), 0u, true));
	}

	TEST(SceneSlotKeys, NewKeyInAnEarlyBinSendsOnlyItself) {
		auto s = Scene {};
		s.tables.setSlotBins(1u, { .visBin = 7u, .shadowBin = 7u });
		s.add({ .geometry = s.cube });
		const auto late = s.mesh(1u);
		s.add({ .geometry = late, .materialBase = 1u });
		s.draw();

		const auto other = s.mesh(1u);
		s.add({ .geometry = other });
		s.draw();
		EXPECT_EQ(s.sent, 2uLL * (sizeof(DrawSlot) + sizeof(SlotIndexEntry)));
		EXPECT_TRUE(s.draws(s.sectionOf(other)));
		EXPECT_TRUE(s.draws(s.sectionOf(late), 1u));
	}

	TEST(SceneSlotKeys, FullBinKeepsEveryKey) {
		auto s = Scene {};
		auto meshes = Vector<GeometryId> {};
		for (auto i = 0u; i < 300u; ++i) {
			meshes.push_back(s.mesh(1u));
			s.add({ .geometry = meshes.back() });
			if (i % 10u == 0u) {
				s.draw();
			}
		}
		s.draw();
		for (const auto mesh : meshes) {
			EXPECT_TRUE(s.draws(s.sectionOf(mesh)));
		}
	}

	TEST(SceneSlotKeys, ReusedSectionIdKeepsItsSlot) {
		auto s = Scene {};
		const auto first = s.mesh(1u);
		const auto section = s.sectionOf(first);
		const auto id = s.add({ .geometry = first });
		s.draw();
		const auto slot = s.find(section, 0u, false, false).value();

		s.tables.free(id);
		s.geometry.remove(first);
		s.draw();
		s.queue->drain();
		const auto second = s.mesh(1u);
		ASSERT_EQ(s.sectionOf(second), section);
		s.add({ .geometry = second, .flags = mirrored });
		s.draw();
		EXPECT_EQ(s.find(section, 0u, false, false).value(), slot);
		EXPECT_TRUE(s.draws(section, 0u, true));
	}

	TEST(SceneSlotKeys, WithheldUploadKeepsTheTablesTogether) {
		auto s = Scene {};
		const auto id = s.add({ .geometry = s.cube });
		s.draw();
		const auto section = s.sectionOf(s.cube);
		const auto before = s.layout;

		// The slot changes its bin and gets a second key while nothing is sent.
		s.tables.setSlotBins(0u, { .visBin = 3u, .shadowBin = 4u });
		s.put(id, { .geometry = s.cube, .flags = mirrored });
		s.drawWithheld();
		EXPECT_EQ(s.layout, before);
		EXPECT_TRUE(s.draws(section));
		EXPECT_FALSE(s.draws(section, 0u, true));

		s.draw();
		EXPECT_TRUE(s.draws(section, 0u, true));
		// Collected anew, so the old keys are gone.
		EXPECT_FALSE(s.draws(section));
		EXPECT_EQ(s.layout.ranges.size(), 2uz);
	}

	TEST(SceneSlotKeys, UploadWithoutGeometryLeavesTheTablesToTheNextOne) {
		auto s = Scene {};
		s.add({ .geometry = s.cube });
		s.draw();

		const auto parts = s.mesh(2u);
		s.add({ .geometry = parts });
		s.tables.setSlotBins(0u, { .visBin = 1u, .shadowBin = 1u });
		s.drawWithoutGeometry();
		EXPECT_EQ(s.sent, 0uLL);

		s.draw();
		EXPECT_TRUE(s.draws(s.sectionOf(s.cube)));
		EXPECT_TRUE(s.draws(s.sectionOf(parts)));
		EXPECT_TRUE(s.draws(s.sectionOf(parts) + 1u, 1u));
	}

	TEST(SceneSlotKeys, DroppedFrameSendsTheTablesAgain) {
		auto s = Scene {};
		s.add({ .geometry = s.cube });
		auto inputs = takeSceneTables(s.tables, s.geometry);
		requeueSceneTables(s.tables, s.geometry, std::move(inputs));
		s.draw();
		EXPECT_TRUE(s.draws(s.sectionOf(s.cube)));
	}

	TEST(SceneSlotKeys, OnlyABinInUseCollectsAgain) {
		auto s = Scene {};
		s.add({ .geometry = s.cube, .materialBase = 9u });
		s.draw();

		// Grows the bins past slot 9, which is in use.
		s.tables.setSlotBins(20u, { .visBin = 1u, .shadowBin = 0u });
		s.draw();
		EXPECT_EQ(s.sent, sizeof(SlotBins));
		EXPECT_TRUE(s.draws(s.sectionOf(s.cube), 9u));

		s.tables.setSlotBins(9u, { .visBin = 1u, .shadowBin = 0u });
		s.draw();
		EXPECT_GT(s.sent, sizeof(SlotBins));
		EXPECT_TRUE(s.draws(s.sectionOf(s.cube), 9u));

		s.tables.setSlotBins(9u, { .visBin = 1u, .shadowBin = 0u });
		s.draw();
		EXPECT_EQ(s.sent, 0uLL);
	}
}

/**/

namespace {
	void Scene::draw() {
		auto inputs = takeSceneTables(tables, geometry);
		apply(inputs.scene);
		layout = inputs.scene.nodes.slots;
		inputs.scattered = true;
		inputs.bounded = true;
		EXPECT_TRUE(acceptSceneTables(tables, geometry, std::move(inputs)));
	}

	void Scene::drawWithoutGeometry() {
		auto uploads = tables.takeUploads();
		apply(uploads);
		tables.accept(std::move(uploads));
	}

	void Scene::drawWithheld() {
		auto inputs = takeSceneTables(tables, geometry);
		tables.withhold(inputs.scene);
		apply(inputs.scene);
		EXPECT_EQ(sent, 0uLL);
		layout = inputs.scene.nodes.slots;
		tables.accept(std::move(inputs.scene));
		geometry.accept(std::move(inputs.geometry));
	}

	GeometryId Scene::mesh(const u32 sections_) {
		const auto sections = Vector<IndexRange>(sections_, IndexRange { .firstIndex = 0u, .indexCount = 36u });
		const auto id = geometry.add(
			GeometryDesc {
				.localSphere = { 0.F, 0.F, 0.F, std::sqrt(3.F) },
				.localMin = math::fvec3 { -1.F },
				.localMax = math::fvec3 { 1.F },
				.vertexOffset = 0u,
				.sections = sections
			},
			PoolLimits { .vertexCount = 100uLL, .indexCount = 100uLL }
		);
		EXPECT_TRUE(id.has_value());
		return id.value_or(GeometryId {});
	}

	InstanceId Scene::add(ref<const InstanceRefs> refs_) {
		const auto id = tables.allocateDynamic();
		EXPECT_TRUE(id.has_value());
		put(*id, refs_);
		return *id;
	}

	void Scene::put(const InstanceId id_, ref<const InstanceRefs> refs_) {
		tables.write(id_, InstanceTransform {}, refs_);
	}

	u32 Scene::sectionOf(const GeometryId geometry_) {
		return geometry.entries().read(geometry_.index).payload[0];
	}

	Opt<u32> Scene::find(
		const u32 section_,
		const u32 materialSlot_,
		const bool flipped_,
		const bool shadow_
	) const {
		const auto bound = materialSlot_ < layout.binCount;
		const auto bins = bound ? at<SlotBins>(SceneTable::eSlotBins, materialSlot_) : SlotBins {};
		const auto bin = slotBinOf(shadow_ ? bins.shadowBin : bins.visBin, flipped_, shadow_);
		for (auto i = 0u; i < layout.indexCapacity; ++i) {
			const auto place = (slotHash(section_, bin) + i) & (layout.indexCapacity - 1u);
			const auto entry = at<SlotIndexEntry>(SceneTable::eSlotIndex, place);
			if (entry.next == 0u) {
				return None;
			}

			if (entry.section == section_ && entry.bin == bin) {
				const auto slot = entry.next - 1u;
				EXPECT_LT(slot, layout.slotCount());
				EXPECT_EQ(at<DrawSlot>(SceneTable::eDrawSlots, slot), (DrawSlot { section_, bin }));
				return SomeVal<u32>(slot);
			}
		}
		return None;
	}

	bool Scene::draws(const u32 section_, const u32 materialSlot_, const bool flipped_) const {
		return find(section_, materialSlot_, flipped_, false).has_value() &&
			find(section_, materialSlot_, flipped_, true).has_value();
	}

	void Scene::apply(ref<const SceneUploads> uploads_) {
		sent = 0uLL;
		for (const auto table : slotTables) {
			const auto& upload = uploads_.tables[static_cast<u32>(table)];
			auto& bytes = gpu[static_cast<u32>(table)];
			bytes.resize(upload.size);

			auto source = 0uz;
			for (const auto& region : upload.regions) {
				ASSERT_LE(region.dstOffset + region.size, upload.size);
				std::memcpy(bytes.data() + region.dstOffset, upload.bytes.data() + source, region.size);
				source += region.size;
			}
			sent += source;
		}
	}

	template <typename Record_>
	Record_ Scene::at(const SceneTable table_, const u32 index_) const {
		auto record = Record_ {};
		const auto& bytes = gpu[static_cast<u32>(table_)];
		const auto offset = index_ * sizeof(Record_);
		EXPECT_LE(offset + sizeof(Record_), bytes.size());
		if (offset + sizeof(Record_) <= bytes.size()) {
			std::memcpy(&record, bytes.data() + offset, sizeof(Record_));
		}
		return record;
	}
}
