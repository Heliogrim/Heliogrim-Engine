#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>
#include <Heliogrim.Test/TestSupport.hpp>

#include "SyntheticCellSet.hpp"

import Engine.ACS;
import Engine.Cell;
import Engine.Cell.Package;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Resource.Package;
import Engine.Serialization;
import Heliogrim;
import Heliogrim.Actors;

namespace hg::test {
	using namespace ::hg::engine::serialization;
	using namespace ::hg::engine::resource;
	using namespace ::hg::engine::cell;
	using namespace ::hg::engine;
	using namespace ::hg;

	namespace stdfs = std::filesystem;

	namespace {
		constexpr u32 maxBytes = static_cast<u32>(cellIoRequestMaxBytes);

		const auto testGuid = CellManifestGuid { Guid { 1u, 2u, 3u, 4uLL } };

		[[nodiscard]] Vector<ActorSplitInput> scatter(const u32 count_, const math::fvec3 extent_, const u32 bytes_);

		[[nodiscard]] bool sameHeader(const CellHeader& a_, const CellHeader& b_);

		[[nodiscard]] Vector<ActorGuid> hydrateGuids(Archive& archive_);

		class CellPackage :
			public ::testing::Test {
		protected:
			static inline uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;
			stdfs::path _dir;

		protected:
			static void SetUpTestSuite() {
				_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
				_engine->_serialization->addActorScheme<Actor>();
			}

			static void TearDownTestSuite() {
				_engine.reset();
			}

			void SetUp() override {
				_dir = hg::test::makeTempDir("package");
			}

			void TearDown() override {
				std::error_code ec {};
				stdfs::remove_all(_dir, ec);
			}
		};

		TEST_F(CellPackage, SplitWithinBoundsIsOneGroup) {
			const auto input = scatter(10u, { 100.F, 20.F, 100.F }, 100u);
			const auto groups = splitGroups(input, 512u, maxBytes);
			ASSERT_EQ(groups.size(), 1uz);
			EXPECT_EQ(groups.front().size(), 10uz);
		}

		TEST_F(CellPackage, SplitRespectsBothBounds) {
			const auto input = scatter(5000u, { 256.F, 40.F, 256.F }, 1000u);
			const auto groups = splitGroups(input, 512u, maxBytes);
			auto total = 0uz;
			for (const auto& group : groups) {
				auto bytes = 0u;
				for (const auto idx : group) {
					bytes += input[idx].bytes;
				}
				EXPECT_LE(group.size(), 512uz);
				EXPECT_LE(bytes, maxBytes);
				total += group.size();
			}
			EXPECT_EQ(total, 5000uz);
		}

		TEST_F(CellPackage, SplitIsDeterministic) {
			const auto input = scatter(3000u, { 256.F, 40.F, 256.F }, 200u);
			EXPECT_EQ(splitGroups(input, 512u, maxBytes), splitGroups(input, 512u, maxBytes));
		}

		TEST_F(CellPackage, TreeVillageSplitsVertically) {
			const auto input = scatter(2000u, { 10.F, 200.F, 10.F }, 100u);
			const auto groups = splitGroups(input, 512u, maxBytes);
			ASSERT_GE(groups.size(), 2uz);
			for (const auto& group : groups) {
				auto lo = std::numeric_limits<f32>::max();
				auto hi = std::numeric_limits<f32>::lowest();
				for (const auto idx : group) {
					lo = std::min(lo, input[idx].root.y);
					hi = std::max(hi, input[idx].root.y);
				}
				/* A first split on X or Z would leave a group spanning the whole column height. */
				EXPECT_LT(hi - lo, 120.F);
			}
		}

		TEST_F(CellPackage, SparseCellIsOneArchive) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 0, 0 }, surfaceLayer };
			auto header = sampleHeader(testGuid, key, std::array { 3u }, std::array { 0u });

			auto owners = Vector<VolatileActor<>> {};
			auto groups = Vector<Vector<nmpt<Actor>>> { {} };
			for (auto idx = 0u; idx < 3u; ++idx) {
				auto created = VolatileActor<> { CreateActor() };
				groups[0].push_back(nmpt<Actor> { created.get() });
				owners.push_back(::hg::move(created));
			}

			auto keep = Vector<uptr<BufferArchive>> {};
			auto shape = std::array<bool, 3> {};
			ASSERT_TRUE(store.mutate(_dir / "sparse.hgpkg", [&](ReadWritePackage& rwp_) {
				const auto dirty = std::array { 0u };
				if (not writeCell(rwp_, testGuid, header, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value()) {
					return false;
				}

				shape[0] = rwp_.getLinker().get(headerArchiveGuid(testGuid, key)).has_value();
				shape[1] = rwp_.getLinker().get(groupArchiveGuid(testGuid, key, 0u)).has_value();
				shape[2] = rwp_.getLinker().get(groupArchiveGuid(testGuid, key, 1u)).has_value();
				return true;
			}));
			EXPECT_TRUE(shape[0]);
			EXPECT_TRUE(shape[1]);
			EXPECT_FALSE(shape[2]);
		}

		TEST_F(CellPackage, ShrunkCellDropsStaleGroupArchives) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 3, 3 }, surfaceLayer };
			const auto path = _dir / "shrink.hgpkg";
			auto keep = Vector<uptr<BufferArchive>> {};

			auto large = sampleHeader(testGuid, key, std::array { 0u, 0u, 0u }, std::array { 0u, 0u, 0u });
			ASSERT_TRUE(store.mutate(path, [&](ReadWritePackage& rwp_) {
				auto groups = Vector<Vector<nmpt<Actor>>> { {}, {}, {} };
				const auto dirty = std::array { 0u, 1u, 2u };
				return writeCell(rwp_, testGuid, large, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value();
			}));

			auto small = sampleHeader(testGuid, key, std::array { 0u }, std::array { 0u });
			ASSERT_TRUE(store.mutate(path, [&](ReadWritePackage& rwp_) {
				auto groups = Vector<Vector<nmpt<Actor>>> { {} };
				const auto dirty = std::array { 0u };
				return writeCell(rwp_, testGuid, small, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value();
			}));

			auto present = std::array<bool, 3> {};
			ASSERT_TRUE(store.mutate(path, [&](ReadWritePackage& rwp_) {
				for (auto id = 0u; id < 3u; ++id) {
					present[id] = rwp_.getLinker().get(groupArchiveGuid(testGuid, key, id)).has_value();
				}
				return true;
			}));
			EXPECT_EQ(present, (std::array { true, false, false }));
		}

		TEST_F(CellPackage, CellRoundTrip) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 1, 2 }, surfaceLayer };
			auto header = sampleHeader(testGuid, key, std::array { 2u, 1u, 3u }, std::array { 2u, 1u, 3u });

			auto owners = Vector<VolatileActor<>> {};
			auto groups = Vector<Vector<nmpt<Actor>>> { {}, {}, {} };
			auto expected = Vector<Vector<ActorGuid>> { {}, {}, {} };
			for (auto g = 0uz; g < 3uz; ++g) {
				for (auto idx = 0u; idx < header.groups[g].actorCount; ++idx) {
					auto created = VolatileActor<> { CreateActor() };
					groups[g].push_back(nmpt<Actor> { created.get() });
					expected[g].push_back(created->guid());
					owners.push_back(::hg::move(created));
				}
			}

			auto keep = Vector<uptr<BufferArchive>> {};
			const auto path = _dir / "cell.hgpkg";
			ASSERT_TRUE(store.mutate(path, [&](ReadWritePackage& rwp_) {
				const auto dirty = std::array { 0u, 1u, 2u };
				return writeCell(rwp_, testGuid, header, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value();
			}));

			/* The originals must be gone before the hydrate, which refuses live guids. */
			owners.clear();

			auto read = CellHeader {};
			auto readOk = false;
			ASSERT_TRUE(store.read(path, headerArchiveGuid(testGuid, key), [&](Archive& archive_) {
				auto loaded = readCellHeader(archive_);
				readOk = loaded.has_value();
				if (readOk) {
					read = ::hg::move(*loaded);
				}
			}));
			ASSERT_TRUE(readOk);
			EXPECT_TRUE(sameHeader(header, read));

			for (auto g = 0u; g < 3u; ++g) {
				auto hydrated = Vector<ActorGuid> {};
				ASSERT_TRUE(store.read(path, read.groups[g].archive, [&](Archive& archive_) { hydrated = hydrateGuids(archive_); }));
				EXPECT_EQ(hydrated, expected[g]);
			}
		}

		TEST_F(CellPackage, WriteIsByteIdentical) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 4, 4 }, surfaceLayer };
			auto header = sampleHeader(testGuid, key, std::array { 2u }, std::array { 2u });

			auto owners = Vector<VolatileActor<>> {};
			auto groups = Vector<Vector<nmpt<Actor>>> { {} };
			for (auto idx = 0u; idx < 2u; ++idx) {
				auto created = VolatileActor<> { CreateActor() };
				groups[0].push_back(nmpt<Actor> { created.get() });
				owners.push_back(::hg::move(created));
			}

			for (const auto* name : { "a.hgpkg", "b.hgpkg" }) {
				auto keep = Vector<uptr<BufferArchive>> {};
				ASSERT_TRUE(store.mutate(_dir / name, [&](ReadWritePackage& rwp_) {
					const auto dirty = std::array { 0u };
					return writeCell(rwp_, testGuid, header, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value();
				}));
			}
			const auto a = hg::test::readFile(_dir / "a.hgpkg");
			const auto b = hg::test::readFile(_dir / "b.hgpkg");
			ASSERT_TRUE(a.has_value() && b.has_value());
			EXPECT_EQ(a.value(), b.value());
		}

		TEST_F(CellPackage, ManifestRoundTrip) {
			auto store = hg::test::PackageStore { _dir };
			auto manifest = CellManifest { 64.0, testGuid };
			ASSERT_TRUE(manifest.addLayer(LayerDesc { LayerId { 1u }, "cave", -300.F, -20.F }).has_value());
			ASSERT_TRUE(manifest.addLayer(LayerDesc { LayerId { 2u }, "sky", 100.F, 400.F }).has_value());
			manifest.setBand(ColumnBand { CellKey { CellCoord { 1, 1 }, surfaceLayer }, -5.F, 70.F });
			manifest.addConnection(
				LayerConnection { CellKey { CellCoord { 0, 0 }, surfaceLayer }, CellKey { CellCoord { 0, 0 }, LayerId { 1u } }, math::fvec3 { 1.F, -2.F, 3.F }, math::fvec3 { 4.F, 5.F, 6.F } }
			);
			manifest.addConnection(
				LayerConnection { CellKey { CellCoord { 1, 0 }, surfaceLayer }, CellKey { CellCoord { 1, 0 }, LayerId { 2u } }, math::fvec3 { 0.F, 0.F, 0.F }, math::fvec3 { 2.F, 2.F, 2.F } }
			);
			for (auto idx = 0; idx < 20; ++idx) {
				auto guid = Guid {};
				GuidGenerate(guid);
				manifest.upsert(
					ManifestRow {
						.key = CellKey { CellCoord { idx % 5, idx / 5 }, surfaceLayer },
						.level = LevelGuid { guid },
						.locator = std::format("cells/{}.hgpkg", idx),
						.packageBytes = 1000u + idx,
						.actorCount = 3u + idx,
						.yMin = -1.F * idx,
						.yMax = 2.F * idx
					}
				);
			}

			auto keep = Vector<uptr<BufferArchive>> {};
			const auto path = _dir / "cells.hgpkg";
			ASSERT_TRUE(store.mutate(path, [&](ReadWritePackage& rwp_) {
				return writeManifest(rwp_, manifest, keep, ArchiveType::eSerializedStructure).has_value();
			}));

			auto loaded = std::optional<CellManifest> {};
			ASSERT_TRUE(store.read(path, manifestArchiveGuid(manifest.guid()), [&](Archive& archive_) {
				auto result = readManifest(archive_);
				if (result.has_value()) {
					loaded = ::hg::move(*result);
				}
			}));
			ASSERT_TRUE(loaded.has_value());

			EXPECT_EQ(loaded->leafSize(), 64.0);
			EXPECT_EQ(loaded->guid(), testGuid);
			EXPECT_EQ(loaded->layers().size(), manifest.layers().size());
			EXPECT_EQ(loaded->layers().size(), 3uz);
			EXPECT_EQ(loaded->connections().size(), 2uz);
			EXPECT_EQ(loaded->band(CellKey { CellCoord { 1, 1 }, surfaceLayer }), (std::pair<f32, f32> { -5.F, 70.F }));
			EXPECT_EQ(loaded->connections()[0].portalMax.z, 6.F);
			ASSERT_EQ(loaded->rows().size(), 20uz);
			for (const auto& [key, row] : manifest.rows()) {
				const auto other = loaded->row(key);
				ASSERT_TRUE(other.has_value());
				EXPECT_EQ(other->level, row.level);
				EXPECT_EQ(other->locator, row.locator);
				EXPECT_EQ(other->packageBytes, row.packageBytes);
				EXPECT_EQ(other->actorCount, row.actorCount);
				EXPECT_EQ(other->yMin, row.yMin);
				EXPECT_EQ(other->yMax, row.yMax);
			}
		}

		TEST_F(CellPackage, ManifestWithoutLeafSizeRefused) {
			for (const auto leaf : { std::optional<f64> {}, std::optional<f64> { 192.0 } }) {
				auto archive = BufferArchive {};
				{
					auto structured = StructuredArchive { archive };
					auto root = structured.insertRootSlot().intoStruct();
					root.insertSlot<u32>("version") << 0u;
					root.insertSlot<u32>("class") << static_cast<u32>(ArchiveClass::eManifest);
					if (leaf.has_value()) {
						root.insertSlot<f64>("leafSize") << *leaf;
					}
				}
				archive.seek(0);

				const auto result = readManifest(archive);
				ASSERT_FALSE(result.has_value());
				auto malformed = false;
				for (const auto& item : result.error()) {
					malformed = malformed || item.code()->key == "package-malformed"sv;
				}
				EXPECT_TRUE(malformed);
			}
		}

		TEST_F(CellPackage, ManifestLayerIdBeyondByteRefused) {
			/* 257 narrows to layer 1. */
			auto archive = BufferArchive {};
			{
				auto structured = StructuredArchive { archive };
				auto root = structured.insertRootSlot().intoStruct();
				root.insertSlot<u32>("version") << 0u;
				root.insertSlot<u32>("class") << static_cast<u32>(ArchiveClass::eManifest);
				root.insertSlot<f64>("leafSize") << 64.0;
				insert_named_guid_slot<CellManifestGuid>(root, "guid", testGuid);
				{
					auto layers = root.insertRecordSlot("layers").intoSeq();
					auto slot = layers.addRecordSlot().intoStruct();
					slot.insertSlot<u32>("id") << 257u;
					slot.insertSlot<String>("name") << String { "wrapped" };
					slot.insertSlot<f32>("bandMin") << 0.F;
					slot.insertSlot<f32>("bandMax") << 1.F;
				}
				root.insertRecordSlot("bands").intoSeq();
				root.insertRecordSlot("connections").intoSeq();
				root.insertRecordSlot("rows").intoSeq();
			}
			archive.seek(0);

			const auto result = readManifest(archive);
			ASSERT_FALSE(result.has_value());
			EXPECT_EQ(result.error().front().code()->key, "package-malformed"sv);
		}

		TEST_F(CellPackage, ManifestWithUndeclaredOrOutOfRangeLayerRefused) {
			auto store = hg::test::PackageStore { _dir };
			for (const auto layer : { LayerId { 5u }, LayerId { 70u } }) {
				for (const auto asBand : { true, false }) {
					auto manifest = CellManifest { 64.0, testGuid };
					const auto key = CellKey { CellCoord { 0, 0 }, layer };
					if (asBand) {
						manifest.setBand(ColumnBand { key, -5.F, 70.F });

					} else {
						manifest.upsert(ManifestRow { .key = key, .level = {}, .locator = "cells/0.hgpkg", .packageBytes = 1u, .actorCount = 1u, .yMin = 0.F, .yMax = 0.F });
					}
					auto keep = Vector<uptr<BufferArchive>> {};
					const auto path = _dir / std::format("bad-{}-{}.hgpkg", static_cast<u32>(layer), asBand);
					ASSERT_TRUE(store.mutate(path, [&](ReadWritePackage& rwp_) {
						return writeManifest(rwp_, manifest, keep, ArchiveType::eSerializedStructure).has_value();
					}));

					auto malformed = false;
					ASSERT_TRUE(store.read(path, manifestArchiveGuid(manifest.guid()), [&](Archive& archive_) {
						const auto result = readManifest(archive_);
						ASSERT_FALSE(result.has_value());
						for (const auto& item : result.error()) {
							malformed = malformed || item.code()->key == "package-malformed"sv;
						}
					}));
					EXPECT_TRUE(malformed) << static_cast<u32>(layer) << " band " << asBand;
				}
			}
		}

		TEST_F(CellPackage, HeaderCarriesInstanceCounts) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 0, 3 }, surfaceLayer };
			auto header = sampleHeader(testGuid, key, std::array { 1u, 0u, 1u }, std::array { 10u, 0u, 7u });
			EXPECT_EQ(header.renderInstanceCount, 17u);

			auto keep = Vector<uptr<BufferArchive>> {};
			const auto path = _dir / "counts.hgpkg";
			ASSERT_TRUE(store.mutate(path, [&](ReadWritePackage& rwp_) {
				auto groups = Vector<Vector<nmpt<Actor>>> { {}, {}, {} };
				return writeCell(rwp_, testGuid, header, groups, {}, keep, ArchiveType::eSerializedStructure).has_value();
			}));

			auto read = CellHeader {};
			ASSERT_TRUE(store.read(path, headerArchiveGuid(testGuid, key), [&](Archive& archive_) {
				auto loaded = readCellHeader(archive_);
				if (loaded.has_value()) {
					read = ::hg::move(*loaded);
				}
			}));
			EXPECT_EQ(read.renderInstanceCount, 17u);
			ASSERT_EQ(read.groups.size(), 3uz);
			EXPECT_EQ(read.groups[0].renderInstanceCount, 10u);
			EXPECT_EQ(read.groups[1].renderInstanceCount, 0u);
			EXPECT_EQ(read.groups[2].renderInstanceCount, 7u);
		}

		TEST_F(CellPackage, TwoCellSetsSameKeyDiffer) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 4, 1 }, surfaceLayer };
			const auto otherGuid = CellManifestGuid { Guid { 5u, 6u, 7u, 8uLL } };

			auto packageGuids = std::array<Array<_::byte, 16>, 2> {};
			for (auto idx = 0uz; idx < 2uz; ++idx) {
				const auto guid = idx == 0uz ? testGuid : otherGuid;
				auto header = sampleHeader(guid, key, std::array { 0u }, std::array { 0u });
				auto keep = Vector<uptr<BufferArchive>> {};
				ASSERT_TRUE(store.mutate(_dir / std::format("cells{}.hgpkg", idx), [&](ReadWritePackage& rwp_) {
					auto groups = Vector<Vector<nmpt<Actor>>> { {} };
					const auto written = writeCell(rwp_, guid, header, groups, {}, keep, ArchiveType::eSerializedStructure).has_value();
					packageGuids[idx] = rwp_.getHeader().guid;
					return written;
				}));
			}

			EXPECT_NE(packageGuids[0], packageGuids[1]);
			EXPECT_NE(headerArchiveGuid(testGuid, key), headerArchiveGuid(otherGuid, key));
			EXPECT_NE(groupArchiveGuid(testGuid, key, 0u), groupArchiveGuid(otherGuid, key, 0u));
			EXPECT_NE(manifestArchiveGuid(testGuid), manifestArchiveGuid(otherGuid));
		}

		TEST_F(CellPackage, CellWriteRefusesDuplicateDirtyGroupAndHierarchyCycle) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 3, 3 }, surfaceLayer };
			auto header = sampleHeader(testGuid, key, std::array { 0u }, std::array { 0u });
			auto keep = Vector<uptr<BufferArchive>> {};
			const auto refused = [&](ref<const Vector<u32>> dirty_) {
				auto result = false;
				std::ignore = store.mutate(_dir / "refused.hgpkg", [&](ReadWritePackage& rwp_) {
					auto groups = Vector<Vector<nmpt<Actor>>> { {} };
					const auto written = writeCell(rwp_, testGuid, header, groups, dirty_, keep, ArchiveType::eSerializedStructure);
					result = not written.has_value() && written.error().front().code()->key == "cell-write-refused"sv;
					return false;
				});
				return result;
			};

			EXPECT_TRUE(refused({ 0u, 0u }));

			header.hierarchy = { GroupNode { .bounds = {}, .left = 0u, .right = ~0u, .group = ~0u } };
			EXPECT_TRUE(refused({ 0u }));
		}

		TEST_F(CellPackage, CellWriteRefusesForeignGroupGuid) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 3, 3 }, surfaceLayer };
			auto header = sampleHeader(CellManifestGuid { Guid { 9u, 9u, 9u, 9uLL } }, key, std::array { 0u }, std::array { 0u });
			auto keep = Vector<uptr<BufferArchive>> {};
			auto refused = false;
			auto linked = 1uz;
			std::ignore = store.mutate(_dir / "foreign.hgpkg", [&](ReadWritePackage& rwp_) {
				auto groups = Vector<Vector<nmpt<Actor>>> { {} };
				const auto result = writeCell(rwp_, testGuid, header, groups, {}, keep, ArchiveType::eSerializedStructure);
				refused = not result.has_value() && result.error().front().code()->key == "cell-write-refused"sv;
				linked = rwp_.getLinker().count();
				return false;
			});
			EXPECT_TRUE(refused);
			EXPECT_EQ(linked, 0uz);
		}

		TEST_F(CellPackage, NullManifestGuidRefused) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 1, 2 }, surfaceLayer };
			auto header = sampleHeader(CellManifestGuid {}, key, std::array { 0u }, std::array { 0u });
			auto keep = Vector<uptr<BufferArchive>> {};
			auto cellRefused = false;
			auto manifestRefused = false;
			auto linked = 1uz;
			std::ignore = store.mutate(_dir / "null.hgpkg", [&](ReadWritePackage& rwp_) {
				auto groups = Vector<Vector<nmpt<Actor>>> { {} };
				const auto cell = writeCell(rwp_, CellManifestGuid {}, header, groups, {}, keep, ArchiveType::eSerializedStructure);
				cellRefused = not cell.has_value() && cell.error().front().code()->key == "cell-write-refused"sv;
				const auto manifest = writeManifest(rwp_, CellManifest {}, keep, ArchiveType::eSerializedStructure);
				manifestRefused = not manifest.has_value() && manifest.error().front().code()->key == "cell-write-refused"sv;
				linked = rwp_.getLinker().count();
				return false;
			});
			EXPECT_TRUE(cellRefused);
			EXPECT_TRUE(manifestRefused);
			EXPECT_EQ(linked, 0uz);
		}

		TEST_F(CellPackage, LayoutEncodingRefusedOnWrite) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 1, 2 }, surfaceLayer };
			auto header = sampleHeader(testGuid, key, std::array { 0u }, std::array { 0u });
			auto manifest = CellManifest {};
			auto keep = Vector<uptr<BufferArchive>> {};
			auto cellRefused = false;
			auto manifestRefused = false;
			auto linked = 1uz;
			std::ignore = store.mutate(_dir / "layout.hgpkg", [&](ReadWritePackage& rwp_) {
				auto groups = Vector<Vector<nmpt<Actor>>> { {} };
				const auto cell = writeCell(rwp_, testGuid, header, groups, {}, keep, ArchiveType::eSerializedLayout);
				cellRefused = not cell.has_value() && cell.error().front().code()->key == "cell-write-refused"sv;
				const auto written = writeManifest(rwp_, manifest, keep, ArchiveType::eSerializedLayout);
				manifestRefused = not written.has_value() && written.error().front().code()->key == "cell-write-refused"sv;
				linked = rwp_.getLinker().count();
				return false;
			});
			EXPECT_TRUE(cellRefused);
			EXPECT_TRUE(manifestRefused);
			EXPECT_EQ(linked, 0uz);
		}

		TEST_F(CellPackage, UnexpectedArchiveTypeIsMalformedOnRead) {
			auto archive = BufferArchive {};
			archive.setType(ArchiveType::eSerializedLayout);
			const auto header = readCellHeader(archive);
			const auto manifest = readManifest(archive);
			ASSERT_FALSE(manifest.has_value());
			EXPECT_EQ(header.error().front().code()->key, "package-malformed"sv);
			EXPECT_EQ(manifest.error().front().code()->key, "package-malformed"sv);
		}

		struct CorruptHeaderCase {
			u32 version;
			ArchiveClass tag;
			u32 total;
		};

		/* Each case breaks one thing: the render sum, the version, the class tag. */
		TEST_F(CellPackage, CorruptHeaderRefused) {
			for (const auto [version, tag, total] : { CorruptHeaderCase { 0u, ArchiveClass::eCellHeader, 9u }, CorruptHeaderCase { 1u, ArchiveClass::eCellHeader, 5u }, CorruptHeaderCase { 0u, ArchiveClass::eActors, 5u } }) {
				auto archive = BufferArchive {};
				{
					auto structured = StructuredArchive { archive };
					auto root = structured.insertRootSlot().intoStruct();
					root.insertSlot<u32>("version") << version;
					root.insertSlot<u32>("class") << static_cast<u32>(tag);
					{
						auto key = root.insertStructSlot("key");
						key.insertSlot<s32>("x") << 0;
						key.insertSlot<s32>("z") << 0;
						key.insertSlot<u32>("layer") << 0u;
					}
					{
						std::ignore = root.insertRecordSlot("hierarchy").intoSeq();
					}
					{
						auto groups = root.insertRecordSlot("groups").intoSeq();
						auto group = groups.addRecordSlot().intoStruct();
						group.insertSlot<u32>("id") << 0u;
						group.insertSlot<u32>("actorCount") << 0u;
						group.insertSlot<u32>("renderInstanceCount") << 5u;
						group.insertSlot<u32>("bytes") << 0u;
						group.insertSlot<u64>("lo") << 0uLL;
						group.insertSlot<u64>("hi") << 0uLL;
					}
					root.insertSlot<u32>("renderInstanceCount") << total;
					root.insertSlot<u32>("unknownData") << 0u;
					auto assets = root.insertStructSlot("assets");
					for (const auto name : { "render", "physics", "navigation", "other" }) {
						std::ignore = assets.insertRecordSlot(name).intoSeq();
					}
				}
				archive.setType(ArchiveType::eSerializedStructure);
				archive.seek(0);

				const auto result = readCellHeader(archive);
				ASSERT_FALSE(result.has_value()) << version << " " << total;
				auto malformed = false;
				for (const auto& item : result.error()) {
					malformed = malformed || item.code()->key == "package-malformed"sv;
				}
				EXPECT_TRUE(malformed);
			}
		}

		TEST_F(CellPackage, CellArchivesHaveKnownTypes) {
			auto store = hg::test::PackageStore { _dir };
			const auto key = CellKey { CellCoord { 2, 2 }, surfaceLayer };
			auto header = sampleHeader(testGuid, key, std::array { 0u, 0u }, std::array { 0u, 0u });
			auto keep = Vector<uptr<BufferArchive>> {};
			auto known = true;
			ASSERT_TRUE(store.mutate(_dir / "types.hgpkg", [&](ReadWritePackage& rwp_) {
				auto groups = Vector<Vector<nmpt<Actor>>> { {}, {} };
				const auto dirty = std::array { 0u, 1u };
				if (not writeCell(rwp_, testGuid, header, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value()) {
					return false;
				}

				for (const auto guid : { headerArchiveGuid(testGuid, key), groupArchiveGuid(testGuid, key, 0u), groupArchiveGuid(testGuid, key, 1u) }) {
					const auto linked = rwp_.getLinker().get(guid);
					known = known && linked.has_value() && isKnownArchiveType(linked->header.type);
				}
				return true;
			}));
			EXPECT_TRUE(known);
		}

		TEST_F(CellPackage, SyntheticCellSetShape) {
			const auto cells = hg::test::makeSyntheticCellSet(hg::test::SyntheticCellSetDesc {});
			auto surface = 0uz;
			auto cave = 0uz;
			for (const auto& row : cells.rows) {
				(row.key.layer == surfaceLayer ? surface : cave) += 1uz;
				EXPECT_TRUE(stdfs::exists(cells.root / row.locator)) << row.locator;
			}
			EXPECT_EQ(surface, 169uz);
			EXPECT_EQ(cave, 42uz);
		}
	}

	/**/

	namespace {
		Vector<ActorSplitInput> scatter(const u32 count_, const math::fvec3 extent_, const u32 bytes_) {
			auto rng = std::mt19937 { 7u };
			auto unit = std::uniform_real_distribution<f32> { 0.F, 1.F };
			auto out = Vector<ActorSplitInput> {};
			for (auto idx = 0u; idx < count_; ++idx) {
				out.push_back(
					ActorSplitInput {
						.root = math::fvec3 { unit(rng) * extent_.x, unit(rng) * extent_.y, unit(rng) * extent_.z },
						.bounds = {},
						.bytes = bytes_,
						.renderInstances = 1u
					}
				);
			}
			return out;
		}

		bool sameHeader(const CellHeader& a_, const CellHeader& b_) {
			if (a_.version != b_.version || not(a_.key == b_.key) || a_.renderInstanceCount != b_.renderInstanceCount ||
				a_.groups.size() != b_.groups.size() || a_.hierarchy.size() != b_.hierarchy.size()) {
				return false;
			}

			for (auto idx = 0uz; idx < a_.groups.size(); ++idx) {
				const auto& l = a_.groups[idx];
				const auto& r = b_.groups[idx];
				if (l.id != r.id || l.actorCount != r.actorCount || l.renderInstanceCount != r.renderInstanceCount ||
					l.bytes != r.bytes || not(l.archive == r.archive)) {
					return false;
				}
			}
			for (auto idx = 0uz; idx < a_.hierarchy.size(); ++idx) {
				const auto& l = a_.hierarchy[idx];
				const auto& r = b_.hierarchy[idx];
				if (l.left != r.left || l.right != r.right || l.group != r.group) {
					return false;
				}
			}
			return true;
		}

		Vector<ActorGuid> hydrateGuids(Archive& archive_) {
			auto sink = diag::CollectingSink {};
			auto ctx = LoadContext { archive_.totalSize(), String { "group" } };
			auto root = RootScopedSlot { archive_, ScopedSlotStateFlag::eClean, &ctx };
			auto record = root.asStruct();
			auto seq = record.getRecordSlot(Symbols::Components).asSeq();

			auto out = Vector<ActorGuid> {};
			const auto serial = engine::SerializationModule::get();
			auto& registry = *engine::ActorModule::get()->getRegistry();
			for (auto idx = 0uz; idx < static_cast<std::size_t>(seq.getRecordCount()); ++idx) {
				auto slot = seq.getRecordSlot(idx);
				auto typeId = type_id {};
				slot.asStruct().getSlot<u64>(Symbols::Type) >> typeId.data;
				auto fnSet = serial->getActorScheme(typeId);
				if (not fnSet.has_value()) {
					continue;
				}

				const auto actor = VolatileActor<> { fnSet->deserialize(slot, std::addressof(registry)) };
				if (actor.get() != nullptr) {
					out.push_back(actor->guid());
				}
			}
			return out;
		}
	}
}
