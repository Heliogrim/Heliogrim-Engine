#include "pch.h"

/**/

#include <Engine.Scheduler.Test/TestSchedulerEngine.hpp>

#include <Engine.Cell.Test/CellFixtures.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

import Engine.ACS;
import Engine.Cell;
import Engine.Cell.Package;
import Engine.Common;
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

		[[nodiscard]] constexpr u64 down(const u64 at_) { return at_ / alignUnit * alignUnit; }

		[[nodiscard]] constexpr u64 up(const u64 at_) { return (at_ + alignUnit - 1uLL) / alignUnit * alignUnit; }

		const auto ioGuid = CellManifestGuid { Guid { 1u, 2u, 3u, 4uLL } };
		const auto ioKey = CellKey { CellCoord { 1, 2 }, surfaceLayer };
		constexpr auto ioActors = std::array { 2u, 1u, 3u };

		[[nodiscard]] CellHeader sampleHeader(const CellManifestGuid guid_, const CellKey key_, std::span<const u32> actors_) {
			auto header = CellHeader {};
			header.key = key_;
			for (auto idx = 0u; idx < actors_.size(); ++idx) {
				header.hierarchy.push_back(GroupNode { .bounds = {}, .left = ~0u, .right = ~0u, .group = idx });
				header.groups.push_back(
					GroupInfo {
						.id = idx,
						.actorCount = actors_[idx],
						.renderInstanceCount = 0u,
						.bytes = 100u * actors_[idx],
						.archive = groupArchiveGuid(guid_, key_, idx)
					}
				);
			}
			return header;
		}

		struct Layout {
			CellIoRange slots;
			CellIoRange index;
			CellIoRange header;
			std::array<CellIoRange, 3> groups;
		};

		[[nodiscard]] Vector<_::byte> slurp(const stdfs::path& path_) {
			auto out = Vector<_::byte>(static_cast<size_t>(stdfs::file_size(path_)));
			auto in = std::ifstream { path_, std::ios::binary };
			in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
			return out;
		}

		[[nodiscard]] Layout layoutOf(ref<const stdfs::path> path_) {
			auto bytes = slurp(path_);
			auto blob = ByteSpanBlob { std::span<_::byte> { bytes } };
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

		struct Got {
			ResidentSlot slot;
			Result<DecodedArchive, diag::Diagnostics> result;
		};

		/* Waits until every slot is idle and every io buffer is released, without draining. */
		void waitIdle(ref<CellIo> cio_, std::initializer_list<ResidentSlot> slots_) {
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds { 10 };
			while (cio_.liveBuffers() != 0u || not std::ranges::all_of(slots_, [&](const auto slot_) { return cio_.idle(slot_); })) {
				if (std::chrono::steady_clock::now() > deadline) {
					ADD_FAILURE() << "cell io did not settle";
					break;
				}
				std::this_thread::sleep_for(std::chrono::milliseconds { 1 });
			}
		}

		/* Waits until every slot is idle and every io buffer is released, then drains everything reported. */
		[[nodiscard]] Vector<Got> settle(ref<CellIo> cio_, std::initializer_list<ResidentSlot> slots_) {
			waitIdle(cio_, slots_);
			auto out = Vector<Got> {};
			cio_.drain([&](ResidentSlot slot_, mref<Result<DecodedArchive, diag::Diagnostics>> result_) {
				out.push_back(Got { slot_, ::hg::move(result_) });
			});
			return out;
		}

		[[nodiscard]] bool hasKey(ref<const diag::Diagnostics> diags_, std::initializer_list<StringView> keys_) {
			for (const auto& item : diags_) {
				for (const auto key : keys_) {
					if (item.code()->key == key) {
						return true;
					}
				}
			}
			return false;
		}

		[[nodiscard]] size_t okCount(ref<const Vector<Got>> got_, const ResidentSlot slot_) {
			return static_cast<size_t>(
				std::ranges::count_if(got_, [&](ref<const Got> g_) { return g_.slot == slot_ && g_.result.has_value(); })
			);
		}

		/* The aligned requests one logical range issues, in order. */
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

		/* The file offset of the value tag after the first `@type` key inside a range. */
		[[nodiscard]] u64 typeTagIn(ref<const stdfs::path> path_, const CellIoRange range_) {
			const auto bytes = slurp(path_);
			const auto key = std::string_view { "@type" };
			const auto from = bytes.begin() + static_cast<std::ptrdiff_t>(range_.offset);
			const auto found = std::ranges::search(
				std::ranges::subrange { from, from + static_cast<std::ptrdiff_t>(range_.size) },
				key,
				{},
				[](const _::byte b_) { return static_cast<char>(b_); }
			);
			EXPECT_FALSE(found.empty());
			return static_cast<u64>(found.end() - bytes.begin());
		}

		class CellIoTest :
			public ::testing::Test {
		protected:
			uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;
			/* Group decoding checks record types against the published schemes. */
			uptr<engine::SerializationModule> _serial = make_uptr<engine::SerializationModule>();
			uptr<engine::core::Modules> _modules = make_uptr<engine::core::Modules>();
			stdfs::path _dir;
			stdfs::path _cell;

			void SetUp() override {
				_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
				_engine->_serialization->addActorScheme<Actor>();
				_dir = makeTempDir("io");
				_cell = _dir / "cell.hgpkg";

				{
					auto store = PackageStore { _dir };
					const auto header = sampleHeader(ioGuid, ioKey, ioActors);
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
					ASSERT_TRUE(store.mutate(_cell, [&](ReadWritePackage& rwp_) {
						const auto dirty = std::array { 0u, 1u, 2u };
						return writeCell(rwp_, ioGuid, header, groups, dirty, keep, ArchiveType::eSerializedStructure).has_value();
					}));
				}
				/* The scheduler test engine replaces this one; the schemes stay published. */
				_engine.reset();
				_serial->addActorScheme<Actor>();
				_modules->addRootModule(*_serial);
			}

			void TearDown() override {
				std::error_code ec {};
				stdfs::remove_all(_dir, ec);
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
		};

		TEST_F(CellIoTest, TagCarriesSubsystemAndSlot) {
			static_assert(cellIoTag(ResidentSlot { 7u }) == (0x0CE1uLL << 48 | 7uLL));
			static_assert(cellIoTag(ResidentSlot { 0xFFFF'FFFFu }) >> 48 == cellIoSubsystem);
			SUCCEED();
		}

		TEST_F(CellIoTest, CellReadsArchiveByArchive) {
			const auto layout = layoutOf(_cell);
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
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

		TEST_F(CellIoTest, RequestsWithinCaps) {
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
			const auto layout = layoutOf(_cell);
			patch(_cell, layout.index.offset + layout.index.size / 2uLL, 8uLL, '\x5A');
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				ASSERT_EQ(got.size(), 1uz);
				ASSERT_FALSE(got.front().result.has_value());
				EXPECT_TRUE(hasKey(got.front().result.error(), { "package-malformed", "package-checksum" }));
			});
		}

		TEST_F(CellIoTest, CorruptGroupRecordIsMalformedNotThrown) {
			const auto layout = layoutOf(_cell);
			/* An undefined slot tag in place of one record's `@type` value tag. */
			patch(_cell, typeTagIn(_cell, layout.groups[1]), 1uLL, '\0');
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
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
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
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
			const auto layout = layoutOf(_cell);
			patch(_cell, typeTagIn(_cell, layout.groups[1]), 1uLL, '\0');
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
				const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds { 10 };
				while (not cio_.idle(ResidentSlot { 1u }) && std::chrono::steady_clock::now() < deadline) {
					std::this_thread::sleep_for(std::chrono::milliseconds { 1 });
				}
				/* The failed group and the good ones sit queued; cancel must drop all of them. */
				cio_.cancel(ResidentSlot { 1u });
				auto stale = 0uz;
				cio_.drain([&](ResidentSlot, mref<Result<DecodedArchive, diag::Diagnostics>>) { ++stale; });
				EXPECT_EQ(stale, 0uz);

				cio_.submitIndex(ResidentSlot { 1u }, _cell);
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_EQ(got.size(), 4uz);
				EXPECT_EQ(okCount(got, ResidentSlot { 1u }), 3uz);
			});
		}

		TEST_F(CellIoTest, MissingPackageFails) {
			stdfs::remove(_cell);
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
				const auto got = settle(cio_, { ResidentSlot { 1u } });
				ASSERT_EQ(got.size(), 1uz);
				ASSERT_FALSE(got.front().result.has_value());
				EXPECT_TRUE(hasKey(got.front().result.error(), { "cell-load-failed" }));
			});
		}

		TEST_F(CellIoTest, CancelOnlyThatCell) {
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
				cio_.submitIndex(ResidentSlot { 2u }, _cell);
				cio_.cancel(ResidentSlot { 1u });
				const auto got = settle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u } });
				EXPECT_EQ(std::ranges::count_if(got, [](ref<const Got> g_) { return g_.slot == ResidentSlot { 1u }; }), 0);
				EXPECT_EQ(okCount(got, ResidentSlot { 2u }), 4uz);
			});
		}

		TEST_F(CellIoTest, CancelReleasesSlotAfterFuture) {
			runIo(1u << 20, [&](ref<CellIo> cio_) {
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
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
				cio_.submitIndex(ResidentSlot { 1u }, _cell);
				cio_.submitIndex(ResidentSlot { 2u }, _cell);
				/* Both loads finish first, so cancelAll has to drop results already queued. */
				waitIdle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u } });
				cio_.cancelAll();
				const auto got = settle(cio_, { ResidentSlot { 1u }, ResidentSlot { 2u } });
				EXPECT_TRUE(got.empty());
				EXPECT_TRUE(cio_.idle(ResidentSlot { 1u }));
				EXPECT_TRUE(cio_.idle(ResidentSlot { 2u }));
				EXPECT_EQ(cio_.liveBuffers(), 0u);

				cio_.submitIndex(ResidentSlot { 1u }, _cell);
				const auto reused = settle(cio_, { ResidentSlot { 1u } });
				EXPECT_EQ(reused.size(), 4uz);
				EXPECT_EQ(okCount(reused, ResidentSlot { 1u }), 4uz);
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
				EXPECT_TRUE(decoded.archive == guid);
				EXPECT_EQ(decoded.offset, group.offset);
				EXPECT_EQ(decoded.size, group.size);
				ASSERT_TRUE(std::holds_alternative<DecodedGroup>(decoded.content));
				EXPECT_EQ(std::get<DecodedGroup>(decoded.content).recordCount, 3u);

				auto expected = Vector<CellIoRange> {};
				appendChunks(expected, group);
				expectRequests(cio_.requests(), expected);
			});
		}
	}
}
