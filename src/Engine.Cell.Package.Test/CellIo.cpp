#include "pch.h"

/**/

#include <Engine.Cell.Test/FakeStreaming.hpp>
#include <Engine.Scheduler.Test/TestSchedulerEngine.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>
#include <Heliogrim.Test/TestSupport.hpp>

#include "SyntheticCellSet.hpp"

import Engine.ACS;
import Engine.Cell;
import Engine.Cell.Package;
import Engine.Common;
import Engine.Crypto;
import Engine.Diagnostics;
import Engine.IO.Dispatcher;
import Engine.Level;
import Engine.Logging;
import Engine.Resource.Archive;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Scheduler;
import Engine.Serialization;
import Engine.Storage.Package;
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
		/* Sector alignment of an unbuffered read on the test volume. */
		constexpr u64 alignUnit = 4096uLL;

		const auto ioGuid = CellManifestGuid { Guid { 1u, 2u, 3u, 4uLL } };
		const auto ioKey = CellKey { CellCoord { 1, 2 }, surfaceLayer };
		constexpr auto ioActors = std::array { 2u, 1u, 3u };
		constexpr auto ioRender = std::array { 0u, 0u, 0u };
		const auto textureAsset = AssetGuid { Guid { 7u, 1u, 1u, 1uLL } };
		const auto physicsAsset = AssetGuid { Guid { 7u, 2u, 2u, 2uLL } };

		struct Layout {
			CellIoRange slots;
			CellIoRange index;
			CellIoRange header;
			std::array<CellIoRange, 3> groups;
		};

		struct Got {
			ResidentSlot slot;
			Result<DecodedArchive, diag::Diagnostics> result;
		};

		struct Completed {
			ResidentSlot slot;
			bool ok;
			u64 bytes;
		};

		[[nodiscard]] constexpr u64 down(const u64 at_);

		[[nodiscard]] constexpr u64 up(const u64 at_);

		[[nodiscard]] Layout layoutOf(ref<const stdfs::path> path_);

		void patch(ref<const stdfs::path> path_, const u64 offset_, const u64 size_, const char value_);

		/* No deadline: worker latency is not the test's subject; a hang is caught by the test runner. */
		void waitUntil(const auto& done_);

		/* Waits until every slot is idle and every io buffer is released, without draining. */
		void waitIdle(ref<CellIo> cio_, std::initializer_list<ResidentSlot> slots_);

		/* Waits until every slot is idle and every io buffer is released, then drains everything reported. */
		[[nodiscard]] Vector<Got> settle(ref<CellIo> cio_, std::initializer_list<ResidentSlot> slots_);

		[[nodiscard]] bool hasKey(ref<const diag::Diagnostics> diags_, std::initializer_list<StringView> keys_);

		[[nodiscard]] size_t okCount(ref<const Vector<Got>> got_, const ResidentSlot slot_);

		/* The aligned requests one logical range issues, in order. */
		void appendChunks(ref<Vector<CellIoRange>> out_, const CellIoRange range_);

		void expectRequests(ref<const Vector<CellIoRange>> requests_, ref<const Vector<CellIoRange>> expected_);

		/* The file offset of the value tag after the first `@type` key inside a range. */
		[[nodiscard]] u64 typeTagIn(ref<const stdfs::path> path_, const CellIoRange range_);

		/* Drains the backend until `count_` cells reported. */
		[[nodiscard]] Vector<Completed> pump(ref<PackageCellBackend> backend_, const size_t count_);

		[[nodiscard]] ManifestRow rowFor(String locator_, const u64 packageBytes_);

		class CellIoTest :
			public ::testing::Test {
		protected:
			/* Written once; tests that change files work on a copy, see useOwnCopy. */
			static inline stdfs::path _packages;

			/* Group decoding checks record types against the published schemes. */
			uptr<engine::SerializationModule> _serial = make_uptr<engine::SerializationModule>();
			uptr<engine::core::Modules> _modules = make_uptr<engine::core::Modules>();
			stdfs::path _dir;
			stdfs::path _cell;
			stdfs::path _assetCell;

		protected:
			static void writeSample(ref<const stdfs::path> path_, ref<const CellHeader> header_) {
				auto store = PackageStore { _packages };
				auto owners = Vector<VolatileActor<>> {};
				auto groups = Vector<Vector<nmpt<Actor>>> { {}, {}, {} };
				for (auto group = 0u; group < ioActors.size(); ++group) {
					for (auto idx = 0u; idx < ioActors[group]; ++idx) {
						auto created = VolatileActor<> { CreateActor() };
						groups[group].push_back(nmpt<Actor> { created.get() });
						owners.push_back(::hg::move(created));
					}
				}
				auto keep = Vector<uptr<BufferArchive>> {};
				ASSERT_TRUE(store.mutate(path_, [&](ReadWritePackage& rwp_) {
					const auto dirty = std::array { 0u, 1u, 2u };
					return writeCell(rwp_, ioGuid, header_, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value();
				}));
			}

			static void SetUpTestSuite() {
				const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
				engine->_serialization->addActorScheme<Actor>();
				_packages = makeTempDir("io");
				writeSample(_packages / "cell.hgpkg", sampleHeader(ioGuid, ioKey, ioActors, ioRender));
				auto withAssets = sampleHeader(ioGuid, ioKey, ioActors, ioRender);
				withAssets.assets.render.push_back(textureAsset);
				withAssets.assets.physics.push_back(physicsAsset);
				writeSample(_packages / "assets.hgpkg", withAssets);
			}

			static void TearDownTestSuite() {
				std::error_code ec {};
				stdfs::remove_all(_packages, ec);
			}

			void useDir(ref<const stdfs::path> dir_) {
				_dir = dir_;
				_cell = _dir / "cell.hgpkg";
				_assetCell = _dir / "assets.hgpkg";
			}

			void useOwnCopy() {
				useDir(makeTempDir("io"));
				stdfs::copy_file(_packages / "cell.hgpkg", _cell);
				stdfs::copy_file(_packages / "assets.hgpkg", _assetCell);
			}

			void SetUp() override {
				useDir(_packages);
				_serial->addActorScheme<Actor>();
				_modules->addRootModule(*_serial);
			}

			void TearDown() override {
				if (_dir != _packages) {
					std::error_code ec {};
					stdfs::remove_all(_dir, ec);
				}
			}

			void runIo(const u32 budget_, std::function<void(ref<CellIo>)> fn_) {
				// The test engine sets up its own logger.
				Logger::destroy();
				SchedulerModule::structuredRuntimeTest([&](nmpt<engine::Scheduler> s_) {
					auto sys = engine::io::IoSystem {};
					sys.start();
					{
						auto cio = CellIo { sys, budget_ };
						fn_(cio);
					}
					sys.stop();
				});
			}

			void runBackend(
				const u32 budget_,
				FnRef<AssetReadiness(AssetGuid)> readiness_,
				std::function<void(ref<PackageCellBackend>, ref<diag::CollectingSink>)> fn_
			) {
				Logger::destroy();
				SchedulerModule::structuredRuntimeTest([&](nmpt<engine::Scheduler> s_) {
					auto sys = engine::io::IoSystem {};
					sys.start();
					{
						auto sink = diag::CollectingSink {};
						auto backend = PackageCellBackend { sys, ioGuid, _dir, budget_, readiness_, sink };
						fn_(backend, sink);
					}
					sys.stop();
				});
			}
		};

		TEST(CellIoTag, CarriesSubsystemAndSlot) {
			static_assert(cellIoTag(ResidentSlot { 7u }) == (0x0CE1uLL << 48 | 7uLL));
			static_assert(cellIoTag(ResidentSlot { 0xFFFF'FFFFu }) >> 48 == cellIoSubsystem);
		}

		TEST_F(CellIoTest, GroupsAreReadNearestFirst) {
			const auto path = _cell.parent_path() / "ordered.hgpkg";
			auto header = sampleHeader(ioGuid, ioKey, ioActors, ioRender);
			for (auto idx = 0u; idx < header.hierarchy.size(); ++idx) {
				header.hierarchy[idx].bounds = math::Bounding {
					math::vec3 { 100.F * static_cast<f32>(idx), 0.F, 0.F },
					math::vec3 { 1.F, 1.F, 1.F }
				};
			}
			{
				/* writeSample creates actors, which needs an engine; the fixture keeps none alive. */
				const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
				engine->_serialization->addActorScheme<Actor>();
				writeSample(path, header);
			}
			/* The engine above took over the modules; publish the schemes again. */
			_modules.reset();
			_modules = make_uptr<engine::core::Modules>();
			_modules->addRootModule(*_serial);

			const auto layout = layoutOf(path);
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, path, headerArchiveGuid(ioGuid, ioKey), math::vec3 { 200.F, 0.F, 0.F });
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_EQ(okCount(got, ResidentSlot { 1u }), 4uz);

				auto expected = Vector<CellIoRange> {};
				for (const auto range : { layout.slots, layout.index, layout.header, layout.groups[2], layout.groups[1], layout.groups[0] }) {
					appendChunks(expected, range);
				}
				expectRequests(cio_.requests(), expected);
			});
		}

		TEST_F(CellIoTest, CellReadsArchiveByArchive) {
			const auto layout = layoutOf(_cell);
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });

				EXPECT_EQ(got.size(), 4uz);
				EXPECT_EQ(okCount(got, ResidentSlot { 1u }), 4uz);
				auto headers = 0uz;
				auto records = 0u;
				for (const auto& g : got) {
					if (not g.result.has_value()) {
						continue;
					}

					if (std::holds_alternative<CellHeader>(g.result.value().content)) {
						++headers;

					} else {
						records += std::get<DecodedGroup>(g.result.value().content).recordCount;
					}
				}
				EXPECT_EQ(headers, 1uz);
				EXPECT_EQ(records, 6u);

				/* Slots, index, header, then the groups in header order: nothing else and nothing twice. */
				auto expected = Vector<CellIoRange> {};
				for (const auto range : { layout.slots, layout.index, layout.header }) {
					appendChunks(expected, range);
				}
				for (const auto range : layout.groups) {
					appendChunks(expected, range);
				}
				expectRequests(cio_.requests(), expected);
				EXPECT_EQ(cio_.liveBuffers(), 0u);
			});
		}

		TEST_F(CellIoTest, MissingHeaderGuidIsMalformedAndReadsNoArchive) {
			const auto layout = layoutOf(_cell);
			const auto otherGuid = CellManifestGuid { Guid { 9u, 9u, 9u, 9uLL } };
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				/* The package holds structured group archives, but not the expected header guid. */
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(otherGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				ASSERT_EQ(got.size(), 1uz);
				ASSERT_FALSE(got.front().result.has_value());
				EXPECT_TRUE(hasKey(got.front().result.error(), { "package-malformed" }));

				auto expected = Vector<CellIoRange> {};
				for (const auto range : { layout.slots, layout.index }) {
					appendChunks(expected, range);
				}
				expectRequests(cio_.requests(), expected);
			});
		}

		TEST_F(CellIoTest, RequestsWithinCaps) {
			useOwnCopy();
			constexpr u64 total = 2uLL * 1024uLL * 1024uLL;
			constexpr u32 budget = 512u * 1024u;
			const auto big = _dir / "big.bin";
			{
				auto out = std::ofstream { big, std::ios::binary };
				const auto zeros = std::string(static_cast<size_t>(total), '\0');
				out.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
			}
			runIo(budget, [&](ref<CellIo> cio_) {
				/* Four cells at once contend for the byte budget; one chunk alone never exceeds 256 KiB. */
				const auto guid = groupArchiveGuid(ioGuid, ioKey, 0u);
				for (auto slot = 1u; slot <= 4u; ++slot) {
					cio_.submitArchive(ResidentSlot { slot }, big, guid, 100uLL, total - 200uLL);
				}
				const auto got = settle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u }, ResidentSlot { 3u }, ResidentSlot { 4u } });
				/* Zero bytes are no actor archive; only the read shape is under test. */
				EXPECT_EQ(got.size(), 4uz);

				const auto requests = cio_.requests();
				auto sum = 0uLL;
				for (const auto& r : requests) {
					EXPECT_LE(r.size, cellIoRequestMaxBytes);
					EXPECT_EQ(r.offset % alignUnit, 0uLL);
					EXPECT_EQ(r.size % alignUnit, 0uLL);
					sum += r.size;
				}
				EXPECT_EQ(sum, 4uLL * total);
				EXPECT_LE(cio_.peakBytesInFlight(), static_cast<u64>(budget));
				EXPECT_EQ(cio_.liveBuffers(), 0u);
			});
		}

		TEST_F(CellIoTest, CorruptIndexFailsCellOnce) {
			useOwnCopy();
			const auto layout = layoutOf(_cell);
			patch(_cell, layout.index.offset + layout.index.size / 2uLL, 8uLL, '\x5A');
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				ASSERT_EQ(got.size(), 1uz);
				ASSERT_FALSE(got.front().result.has_value());
				EXPECT_TRUE(hasKey(got.front().result.error(), { "package-malformed", "package-checksum" }));
			});
		}

		TEST_F(CellIoTest, OversizedLinkerEntryIsMalformed) {
			useOwnCopy();
			const auto layout = layoutOf(_cell);
			auto bytes = readFile(_cell).value();
			const auto view = std::span<_::byte> { reinterpret_cast<ptr<_::byte>>(bytes.data()), bytes.size() };
			auto blob = ByteSpanBlob { view };
			auto active = storage::package::readActiveSlot(blob).value();
			const auto index = view.subspan(active.slot.header.indexOffset, active.slot.header.indexSize);
			const auto size = std::bit_cast<std::array<_::byte, sizeof(u64)>>(layout.header.size);
			const auto entry = std::ranges::search(index, size);
			ASSERT_FALSE(entry.empty());
			const auto huge = std::bit_cast<std::array<_::byte, sizeof(u64)>>(std::numeric_limits<s64>::max());
			std::ranges::copy(huge, entry.begin());
			/* Both checksums are made valid again, so only the entry bounds can refuse it. */
			active.slot.indexCrc32 = crypto::crc32Of(index);
			active.slot.crc32 = storage::package::computeSlotCrc(active.slot);
			std::memcpy(view.data() + active.index * packageSlotSize, &active.slot, sizeof(active.slot));
			auto out = std::ofstream { _cell, std::ios::binary | std::ios::trunc };
			out.write(reinterpret_cast<ptr<const char>>(view.data()), static_cast<std::streamsize>(view.size()));
			out.close();
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				ASSERT_EQ(got.size(), 1uz);
				ASSERT_FALSE(got.front().result.has_value());
				EXPECT_TRUE(hasKey(got.front().result.error(), { "package-malformed" }));
			});
		}

		TEST_F(CellIoTest, CorruptGroupRecordIsMalformedNotThrown) {
			useOwnCopy();
			const auto layout = layoutOf(_cell);
			/* An undefined slot tag in place of one record's `@type` value tag. */
			patch(_cell, typeTagIn(_cell, layout.groups[1]), 1uLL, '\0');
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_EQ(got.size(), 4uz);
				EXPECT_EQ(okCount(got, ResidentSlot { 1u }), 3uz);
				auto failed = 0uz;
				for (const auto& g : got) {
					if (g.result.has_value()) {
						EXPECT_FALSE(g.result.value().archive == groupArchiveGuid(ioGuid, ioKey, 1u));
						continue;
					}

					++failed;
					EXPECT_TRUE(hasKey(g.result.error(), { "package-malformed" }));
				}
				EXPECT_EQ(failed, 1uz);
				EXPECT_EQ(cio_.liveBuffers(), 0u);
			});
		}

		TEST_F(CellIoTest, UnknownRecordTypeIsMalformed) {
			/* No published scheme: every group record names an unknown type. */
			_modules.reset();
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_EQ(okCount(got, ResidentSlot { 1u }), 1uz);
				for (const auto& g : got) {
					if (not g.result.has_value()) {
						EXPECT_TRUE(hasKey(g.result.error(), { "package-malformed" }));
					}
				}
			});
		}

		TEST_F(CellIoTest, CancelDropsQueuedResultsAfterPartialFailure) {
			useOwnCopy();
			const auto layout = layoutOf(_cell);
			patch(_cell, typeTagIn(_cell, layout.groups[1]), 1uLL, '\0');
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				waitUntil([&] { return cio_.idle(ResidentSlot { 1u }); });
				/* The failed group and the good ones sit queued; cancel must drop all of them. */
				cio_.cancel(ResidentSlot { 1u });
				auto stale = 0uz;
				cio_.drain([&](ResidentSlot, mref<Result<DecodedArchive, diag::Diagnostics>>) { ++stale; });
				EXPECT_EQ(stale, 0uz);

				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_EQ(got.size(), 4uz);
				EXPECT_EQ(okCount(got, ResidentSlot { 1u }), 3uz);
			});
		}

		TEST_F(CellIoTest, LocatorOutsideRootFails) {
			auto ready = [](AssetGuid) { return AssetReadiness::eReady; };
			const auto outside = Vector<String> { "../cell.hgpkg", "sub/../../cell.hgpkg", String { _cell.generic_string() }, "" };
			runBackend(1u << 20, ready, [&](ref<PackageCellBackend> backend_, ref<diag::CollectingSink>) {
				for (const auto& locator : outside) {
					EXPECT_TRUE(backend_.beginLoad(ioKey, ResidentSlot { 1u }, rowFor(locator, 4096uLL), {})) << locator;
					const auto done = pump(backend_, 1uz);
					ASSERT_EQ(done.size(), 1uz) << locator;
					EXPECT_FALSE(done.front().ok) << locator;
				}
				EXPECT_EQ(backend_.io().requests().size(), 0uz);
			});
		}

		TEST_F(CellIoTest, MissingPackageFails) {
			useOwnCopy();
			stdfs::remove(_cell);
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				ASSERT_EQ(got.size(), 1uz);
				ASSERT_FALSE(got.front().result.has_value());
				EXPECT_TRUE(hasKey(got.front().result.error(), { "cell-load-failed" }));
			});
		}

		TEST_F(CellIoTest, CancelOnlyThatCell) {
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				cio_.submitIndex(ResidentSlot { 2u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				cio_.cancel(ResidentSlot { 1u });
				const auto got = settle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u } });
				EXPECT_EQ(std::ranges::count_if(got, [](ref<const Got> g_) { return g_.slot == ResidentSlot { 1u }; }), 0);
				EXPECT_EQ(okCount(got, ResidentSlot { 2u }), 4uz);
			});
		}

		TEST_F(CellIoTest, CancelReleasesSlotAfterFuture) {
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				cio_.cancel(ResidentSlot { 1u });
				EXPECT_FALSE(cio_.idle(ResidentSlot { 1u }));
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_TRUE(cio_.idle(ResidentSlot { 1u }));
				EXPECT_TRUE(got.empty());
				EXPECT_EQ(cio_.liveBuffers(), 0u);
			});
		}

		TEST_F(CellIoTest, CancelAllDropsEverySlot) {
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				cio_.submitIndex(ResidentSlot { 2u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				/* Both loads finish first, so cancelAll has to drop results already queued. */
				waitIdle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u } });
				cio_.cancelAll();
				const auto got = settle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u } });
				EXPECT_TRUE(got.empty());
				EXPECT_TRUE(cio_.idle(ResidentSlot { 1u }));
				EXPECT_TRUE(cio_.idle(ResidentSlot { 2u }));
				EXPECT_EQ(cio_.liveBuffers(), 0u);

				cio_.submitIndex(ResidentSlot { 1u }, _cell, headerArchiveGuid(ioGuid, ioKey));
				const auto reused = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_EQ(reused.size(), 4uz);
				EXPECT_EQ(okCount(reused, ResidentSlot { 1u }), 4uz);
			});
		}

		TEST_F(CellIoTest, GatedReadsParkAndWakeOnReleaseAndCancel) {
			// A one byte budget admits a single chunk at a time, so every other read parks.
			runIo(1u, [&](ref<CellIo> cio_) {
				for (auto slot = 1u; slot <= 4u; ++slot) {
					cio_.submitIndex(ResidentSlot { slot }, _cell, headerArchiveGuid(ioGuid, ioKey));
				}
				cio_.cancel(ResidentSlot { 4u });
				const auto got = settle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u }, ResidentSlot { 3u }, ResidentSlot { 4u } });

				for (auto slot = 1u; slot <= 3u; ++slot) {
					EXPECT_EQ(okCount(got, ResidentSlot { slot }), 4uz) << "slot " << slot;
				}
				EXPECT_EQ(okCount(got, ResidentSlot { 4u }), 0uz);
				EXPECT_EQ(cio_.bytesInFlight(), 0uLL);
			});
		}

		TEST_F(CellIoTest, GroupReReadIsOneArchive) {
			const auto layout = layoutOf(_cell);
			const auto group = layout.groups[2];
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				const auto guid = groupArchiveGuid(ioGuid, ioKey, 2u);
				cio_.submitArchive(ResidentSlot { 1u }, _cell, guid, group.offset, group.size);
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				ASSERT_EQ(got.size(), 1uz);
				ASSERT_TRUE(got.front().result.has_value());
				const auto& decoded = got.front().result.value();
				EXPECT_EQ(decoded.archive, guid);
				EXPECT_EQ(decoded.offset, group.offset);
				EXPECT_EQ(decoded.size, group.size);
				ASSERT_TRUE(std::holds_alternative<DecodedGroup>(decoded.content));
				EXPECT_EQ(std::get<DecodedGroup>(decoded.content).recordCount, 3u);

				auto expected = Vector<CellIoRange> {};
				appendChunks(expected, group);
				expectRequests(cio_.requests(), expected);
			});
		}

		TEST_F(CellIoTest, BeginLoadRefusesABusySlot) {
			auto ready = [](AssetGuid) { return AssetReadiness::eReady; };
			runBackend(1u << 20, ready, [&](ref<PackageCellBackend> backend_, ref<diag::CollectingSink>) {
				const auto row = rowFor("cell.hgpkg", 1uLL << 20);
				EXPECT_TRUE(backend_.beginLoad(ioKey, ResidentSlot { 1u }, row, {}));
				EXPECT_FALSE(backend_.beginLoad(ioKey, ResidentSlot { 1u }, row, {}));

				const auto done = pump(backend_, 1uz);
				ASSERT_EQ(done.size(), 1uz);
				EXPECT_TRUE(done.front().ok);
				waitUntil([&] { return backend_.release(done.front().slot); });
			});
		}

		TEST_F(CellIoTest, PackageAboveBytesBudgetStillLoads) {
			const auto layout = layoutOf(_cell);
			const auto decoded = layout.header.size + layout.groups[0].size + layout.groups[1].size + layout.groups[2].size;
			auto ready = [](AssetGuid) { return AssetReadiness::eReady; };
			runBackend(1u << 20, ready, [&](ref<PackageCellBackend> backend_, ref<diag::CollectingSink> sink_) {
				const auto big = rowFor("cell.hgpkg", 3uLL << 20);
				// The backend admits every idle slot; CellIo's per-request gate alone holds the budget.
				for (auto slot = 1u; slot <= 5u; ++slot) {
					EXPECT_TRUE(backend_.beginLoad(ioKey, ResidentSlot { slot }, big, {})) << "slot " << slot;
				}

				const auto done = pump(backend_, 5uz);
				ASSERT_EQ(done.size(), 5uz);
				for (const auto& cell : done) {
					EXPECT_TRUE(cell.ok);
					// Decoded header and group archives only; the transient read buffers are gone.
					EXPECT_EQ(cell.bytes, decoded);
					// Cells report before their task retires, so the slot frees shortly after.
					waitUntil([&] { return backend_.release(cell.slot); });
				}
				EXPECT_LE(backend_.io().peakBytesInFlight(), 1uLL << 20);
				EXPECT_EQ(backend_.bytesInFlight(), 0uLL);
				EXPECT_FALSE(sink_.hasErrors());
			});
		}

		TEST_F(CellIoTest, CellWaitsForCoarseAssetsOnly) {
			auto textureReady = std::atomic_bool { false };
			auto physicsFails = std::atomic_bool { false };
			auto readiness = [&](AssetGuid guid_) {
				if (guid_ == textureAsset) {
					return textureReady.load() ? AssetReadiness::eReady : AssetReadiness::ePending;
				}

				if (guid_ == physicsAsset) {
					return physicsFails.load() ? AssetReadiness::eFailed : AssetReadiness::eReady;
				}

				return AssetReadiness::eFailed;
			};
			runBackend(1u << 20, readiness, [&](ref<PackageCellBackend> backend_, ref<diag::CollectingSink> sink_) {
				const auto row = rowFor("assets.hgpkg", stdfs::file_size(_assetCell));
				ASSERT_TRUE(backend_.beginLoad(ioKey, ResidentSlot { 1u }, row, {}));
				// Every archive decodes, but the texture is not resident yet.
				waitUntil([&] { return backend_.io().idle(ResidentSlot { 1u }); });
				ASSERT_TRUE(backend_.io().idle(ResidentSlot { 1u }));
				auto early = 0uz;
				backend_.drainCompleted([&](ResidentSlot, bool, u64) { ++early; });
				EXPECT_EQ(early, 0uz);

				textureReady = true;
				const auto loaded = pump(backend_, 1uz);
				ASSERT_EQ(loaded.size(), 1uz);
				EXPECT_TRUE(loaded.front().ok);
				EXPECT_FALSE(sink_.hasErrors());

				physicsFails = true;
				ASSERT_TRUE(backend_.beginLoad(ioKey, ResidentSlot { 2u }, row, {}));
				const auto failed = pump(backend_, 1uz);
				ASSERT_EQ(failed.size(), 1uz);
				EXPECT_FALSE(failed.front().ok);
				const auto unresolved = std::ranges::count_if(sink_.items(), [](const auto& d_) {
					return d_.code()->key == "cell-asset-unresolved";
				});
				EXPECT_EQ(unresolved, 1);
				EXPECT_EQ(sink_.items().size(), 1uz);
			});
		}

		TEST_F(CellIoTest, StreamerLoadsCancelsAndReloadsThroughPackages) {
			auto manifest = CellManifest { defaultLeafSize, ioGuid };
			manifest.upsert(rowFor("cell.hgpkg", stdfs::file_size(_cell)));
			auto index = CellIndex::build(manifest);
			auto clock = FakeStepClock {};
			const auto centre = at((ioKey.coord.x + 0.5) * defaultLeafSize, 0.0, (ioKey.coord.z + 0.5) * defaultLeafSize);
			const auto away = at(1.0e5, 0.0, 1.0e5);
			auto holdLoads = std::atomic_bool { false };
			auto ready = [&](AssetGuid) { return holdLoads.load() ? AssetReadiness::ePending : AssetReadiness::eReady; };
			runBackend(1u << 20, ready, [&](ref<PackageCellBackend> backend_, ref<diag::CollectingSink> sink_) {
				auto streamer = CellStreamer { manifest, index, backend_, clock, StreamingBudgets {}, sink_ };
				const auto stepUntil = [&](auto done_) {
					waitUntil([&] {
						streamer.step();
						return done_();
					});
					return done_();
				};
				const auto loaded = [&] { return streamer.state(ioKey) >= CellState::eLoadedInactive; };
				const auto id = streamer.addSource(StreamingSource { centre, 100.0, 0.0, StreamTarget::eLoaded, 0u });
				ASSERT_TRUE(stepUntil(loaded));

				// Pending assets hold the next load in eLoading, so leaving mid-load goes through cancelLoad.
				streamer.updateSource(id, away);
				ASSERT_TRUE(stepUntil([&] { return streamer.state(ioKey) == CellState::eUnloaded; }));
				holdLoads = true;
				streamer.updateSource(id, centre);
				ASSERT_TRUE(stepUntil([&] { return streamer.state(ioKey) == CellState::eLoading; }));
				streamer.updateSource(id, away);
				ASSERT_TRUE(stepUntil([&] { return streamer.state(ioKey) == CellState::eUnloaded; }));

				holdLoads = false;
				streamer.updateSource(id, centre);
				ASSERT_TRUE(stepUntil(loaded));
				// One byte account: the streamer reports the io gate.
				EXPECT_EQ(streamer.stats().bytesInFlight, backend_.bytesInFlight());
				EXPECT_EQ(backend_.bytesInFlight(), backend_.io().bytesInFlight());
				EXPECT_LE(backend_.io().peakBytesInFlight(), 1u << 20);
				EXPECT_FALSE(sink_.hasErrors());
			});
		}
	}

	/**/

	namespace {
		constexpr u64 down(const u64 at_) { return at_ / alignUnit * alignUnit; }

		constexpr u64 up(const u64 at_) { return (at_ + alignUnit - 1uLL) / alignUnit * alignUnit; }

		Layout layoutOf(ref<const stdfs::path> path_) {
			auto bytes = readFile(path_).value();
			auto blob = ByteSpanBlob { std::span<_::byte> { reinterpret_cast<ptr<_::byte>>(bytes.data()), bytes.size() } };
			auto active = storage::package::readActiveSlot(blob);
			EXPECT_TRUE(active.has_value());
			const auto& header = active.value().slot.header;
			auto layout = Layout {
				.slots = { 0uLL, packageContentBaseV2 },
				.index = { static_cast<u64>(header.indexOffset), static_cast<u64>(header.indexSize) },
				.header = {},
				.groups = {}
			};
			auto linker = storage::package::readLinker(blob, active.value());
			EXPECT_TRUE(linker.has_value());
			for (const auto& [guid, linked] : linker.value()) {
				const auto range = CellIoRange {
					packageContentBaseV2 + static_cast<u64>(linked.data.offset), static_cast<u64>(linked.data.size)
				};
				if (guid == headerArchiveGuid(ioGuid, ioKey)) {
					layout.header = range;
				}
				for (auto idx = 0u; idx < 3u; ++idx) {
					if (guid == groupArchiveGuid(ioGuid, ioKey, idx)) {
						layout.groups[idx] = range;
					}
				}
			}
			return layout;
		}

		void patch(ref<const stdfs::path> path_, const u64 offset_, const u64 size_, const char value_) {
			auto file = std::fstream { path_, std::ios::binary | std::ios::in | std::ios::out };
			file.seekp(static_cast<std::streamoff>(offset_));
			const auto fill = std::string(static_cast<size_t>(size_), value_);
			file.write(fill.data(), static_cast<std::streamsize>(fill.size()));
		}

		void waitUntil(const auto& done_) {
			while (not done_()) {
				std::this_thread::yield();
			}
		}

		void waitIdle(ref<CellIo> cio_, std::initializer_list<ResidentSlot> slots_) {
			waitUntil([&] {
				return cio_.liveBuffers() == 0u && std::ranges::all_of(slots_, [&](const auto slot_) { return cio_.idle(slot_); });
			});
		}

		Vector<Got> settle(ref<CellIo> cio_, std::initializer_list<ResidentSlot> slots_) {
			waitIdle(cio_, slots_);
			auto out = Vector<Got> {};
			cio_.drain([&](ResidentSlot slot_, mref<Result<DecodedArchive, diag::Diagnostics>> result_) {
				out.push_back(Got { slot_, ::hg::move(result_) });
			});
			return out;
		}

		bool hasKey(ref<const diag::Diagnostics> diags_, std::initializer_list<StringView> keys_) {
			for (const auto& item : diags_) {
				for (const auto key : keys_) {
					if (item.code()->key == key) {
						return true;
					}
				}
			}
			return false;
		}

		size_t okCount(ref<const Vector<Got>> got_, const ResidentSlot slot_) {
			return static_cast<size_t>(
				std::ranges::count_if(got_, [&](ref<const Got> g_) { return g_.slot == slot_ && g_.result.has_value(); })
			);
		}

		void appendChunks(ref<Vector<CellIoRange>> out_, const CellIoRange range_) {
			const auto end = up(range_.offset + range_.size);
			for (auto at = down(range_.offset); at < end; at += cellIoRequestMaxBytes) {
				out_.push_back({ at, std::min(cellIoRequestMaxBytes, end - at) });
			}
		}

		void expectRequests(ref<const Vector<CellIoRange>> requests_, ref<const Vector<CellIoRange>> expected_) {
			ASSERT_EQ(requests_.size(), expected_.size());
			for (auto idx = 0uz; idx < expected_.size(); ++idx) {
				EXPECT_EQ(requests_[idx].offset, expected_[idx].offset) << "request " << idx;
				EXPECT_EQ(requests_[idx].size, expected_[idx].size) << "request " << idx;
			}
		}

		u64 typeTagIn(ref<const stdfs::path> path_, const CellIoRange range_) {
			const auto bytes = readFile(path_).value();
			const auto key = std::string_view { "@type" };
			const auto from = bytes.begin() + static_cast<std::ptrdiff_t>(range_.offset);
			const auto found = std::ranges::search(
				std::ranges::subrange { from, from + static_cast<std::ptrdiff_t>(range_.size) },
				key,
				{},
				[](const std::byte b_) { return static_cast<char>(b_); }
			);
			EXPECT_FALSE(found.empty());
			return static_cast<u64>(found.end() - bytes.begin());
		}

		Vector<Completed> pump(ref<PackageCellBackend> backend_, const size_t count_) {
			auto out = Vector<Completed> {};
			waitUntil([&] {
				backend_.drainCompleted([&](ResidentSlot slot_, bool ok_, u64 bytes_) { out.push_back({ slot_, ok_, bytes_ }); });
				return out.size() >= count_;
			});
			return out;
		}

		ManifestRow rowFor(String locator_, const u64 packageBytes_) {
			return ManifestRow { .key = ioKey, .level = {}, .locator = ::hg::move(locator_), .packageBytes = packageBytes_, .actorCount = 6u, .yMin = 0.F, .yMax = 0.F };
		}
	}
}
