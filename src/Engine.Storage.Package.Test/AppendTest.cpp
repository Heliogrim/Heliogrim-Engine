#include "pch.h"

/**/

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>

#include <Engine.Storage.Package.Support/V2Image.hpp>

import Engine.Common;
import Engine.Crypto;
import Engine.Resource.Archive;
import Engine.Reflect;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Diagnostics;
import Engine.IO.Dispatcher;
import Engine.Filesystem;
import Engine.Storage.Package;

using namespace hg::engine::storage::package;
using namespace hg::engine::resource;
using namespace hg;

namespace Append {
	namespace {
		using Bytes = Vector<_::byte>;
		using MemBlob = hg::test::MemBlob;
		using Kind = engine::io::CommitError::Kind;
		using Texts = std::map<std::string, std::string>;

		constexpr auto contentBase = packageContentBaseV2;

		struct Keep {
			Vector<uptr<BufferArchive>> archives;

			ref<Archive> make(const std::string_view text_) {
				auto archive = make_uptr<BufferArchive>();
				archive->reserve(text_.size());
				archive->setType(ArchiveType::eRaw);
				archive->serializeBytes(const_cast<char*>(text_.data()), text_.size(), ArchiveStreamMode::eStore);
				return *archives.emplace_back(std::move(archive));
			}
		};

		std::string keyOf(ref<const ArchiveGuid> guid_);

		std::string fill(size_t index_, size_t size_);

		struct Snap {
			bool ok = false;
			Texts texts;
			std::map<std::string, s64> offsets;
			package::SlotState slot {};
			u64 liveBytes = 0uLL;
			u64 indexOffset = 0uLL;
		};

		Snap snap(ref<MemBlob> blob_);

		struct World {
			Keep keep;
			Vector<ArchiveGuid> ids;

			/* Creates a v2 package with `count_` archives of `size_` bytes; every guid and text is known. */
			void seed(ref<MemBlob> blob_, const size_t count_, const size_t size_) {
				auto package = make_read_write_package(blob_);
				EXPECT_TRUE(commit_package_changes(package).has_value());
				for (auto i = 0uz; i < count_; ++i) {
					ids.push_back(ArchiveGuid::random());
					auto& linked = package.getLinker().add({ .type = ArchiveType::eUndefined, .guid = ids.back() });
					linked.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0, .sizedData = keep.make(fill(i, size_)) });
				}
				EXPECT_TRUE(commit_package_changes(package).has_value());
			}

			void replace(ref<ReadWritePackage> package_, const size_t index_, const std::string_view text_) {
				for (auto& linked : package_.getLinker()) {
					if (linked.first == ids[index_]) {
						linked.second.changes.emplace_back(
							package::ArchiveDeltaReplace {
								.where = 0,
								.byteCount = static_cast<streamsize>(linked.second.data.size),
								.withSizedData = keep.make(text_)
							}
						);
					}
				}
			}
		};

		void open(ref<MemBlob> blob_, ref<std::optional<ReadWritePackage>> out_);

		/* Size of an append is bounded by the data, the new index and the slot. */
		constexpr auto kib = 1024uz;
	}

	TEST(Append, SmallChangeWritesOChange) {
		MemBlob blob;
		World world;
		world.seed(blob, 64uz, 1024uz * kib);
		const auto before = snap(blob);
		ASSERT_TRUE(before.ok);
		ASSERT_EQ(before.texts.size(), 64uz);

		std::optional<ReadWritePackage> package;
		open(blob, package);
		ASSERT_TRUE(package.has_value());
		world.replace(*package, 10uz, std::string(64uz * kib, 'Q'));

		auto stats = CommitStats {};
		const auto started = std::chrono::steady_clock::now();
		ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
		const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
		std::printf("Append.SmallChangeWritesOChange commit: %lld ms\n", static_cast<long long>(ms));

		EXPECT_TRUE(stats.appended);
		EXPECT_LE(stats.written, 64uLL * kib + 65uLL * sizeof(package::IndexedV2) + sizeof(PackageSlot));

		const auto after = snap(blob);
		ASSERT_TRUE(after.ok);
		auto expected = before.texts;
		expected[keyOf(world.ids[10])] = std::string(64uz * kib, 'Q');
		EXPECT_EQ(after.texts, expected);
		for (const auto& [key, offset] : before.offsets) {
			if (key != keyOf(world.ids[10])) {
				EXPECT_EQ(after.offsets.at(key), offset);
			}
		}
		EXPECT_EQ(after.slot.active, static_cast<u8>(1u - before.slot.active));
		EXPECT_EQ(after.slot.sequence, before.slot.sequence + 1uLL);
		EXPECT_EQ(package->getSlotState().active, after.slot.active);
	}

	TEST(Append, CrashBetweenEveryStep) {
		MemBlob base;
		World world;
		world.seed(base, 4uz, 700uz);
		const auto oldSnap = snap(base);
		ASSERT_TRUE(oldSnap.ok);

		// Dry run for the write count and the new state.
		Snap newSnap;
		s64 writeCount = 0;
		{
			MemBlob dry;
			dry.bytes = base.bytes;
			std::optional<ReadWritePackage> package;
			open(dry, package);
			world.replace(*package, 1uz, std::string(300uz, 'N'));
			ASSERT_TRUE(commit_package_changes(*package).has_value());
			writeCount = dry.writes;
			newSnap = snap(dry);
		}
		ASSERT_GE(writeCount, 3);
		ASSERT_TRUE(newSnap.ok);
		ASSERT_NE(newSnap.texts, oldSnap.texts);

		for (const auto half : { false, true }) {
			for (s64 k = 0; k < writeCount; ++k) {
				SCOPED_TRACE(std::format("write {} half {}", k, half));
				MemBlob blob;
				blob.bytes = base.bytes;
				std::optional<ReadWritePackage> package;
				open(blob, package);
				world.replace(*package, 1uz, std::string(300uz, 'N'));
				blob.clearFaults();
				blob.failWrite = k;
				blob.half = half;

				const auto result = commit_package_changes(*package);
				ASSERT_FALSE(result.has_value());
				EXPECT_FALSE(result.error().replaced);
				EXPECT_TRUE(package->getLinker().hasChanges());
				const auto torn = snap(blob);
				ASSERT_TRUE(torn.ok);
				EXPECT_EQ(torn.texts, oldSnap.texts);

				// The retry lands after the dead tail and matches an unfaulted commit.
				blob.clearFaults();
				ASSERT_TRUE(commit_package_changes(*package).has_value());
				const auto retried = snap(blob);
				ASSERT_TRUE(retried.ok);
				EXPECT_EQ(retried.texts, newSnap.texts);
				EXPECT_FALSE(package->getLinker().hasChanges());
			}
		}

		for (const auto flushIndex : { 0, 1 }) {
			SCOPED_TRACE(std::format("flush {}", flushIndex));
			MemBlob blob;
			blob.bytes = base.bytes;
			std::optional<ReadWritePackage> package;
			open(blob, package);
			world.replace(*package, 1uz, std::string(300uz, 'N'));
			blob.clearFaults();
			blob.failFlush = flushIndex;

			const auto result = commit_package_changes(*package);
			ASSERT_FALSE(result.has_value());
			EXPECT_EQ(result.error().kind, Kind::eFlushFailed);
			const auto reopened = snap(blob);
			ASSERT_TRUE(reopened.ok);
			if (flushIndex == 0) {
				EXPECT_FALSE(result.error().replaced);
				EXPECT_TRUE(package->getLinker().hasChanges());
				EXPECT_EQ(reopened.texts, oldSnap.texts);

			} else {
				// The slot landed on disk, the in-memory package stays on the old generation.
				EXPECT_FALSE(result.error().replaced);
				EXPECT_TRUE(package->getLinker().hasChanges());
				EXPECT_EQ(reopened.texts, newSnap.texts);
			}
		}
	}

	TEST(Append, TornAppendThenAppendAgain) {
		MemBlob blob;
		World world;
		world.seed(blob, 16uz, 4000uz);
		std::optional<ReadWritePackage> package;
		open(blob, package);
		world.replace(*package, 2uz, std::string(900uz, 'T'));

		// Tear the slot write (the last one) in half.
		{
			MemBlob dry;
			dry.bytes = blob.bytes;
			std::optional<ReadWritePackage> probe;
			open(dry, probe);
			world.replace(*probe, 2uz, std::string(900uz, 'T'));
			ASSERT_TRUE(commit_package_changes(*probe).has_value());
			blob.clearFaults();
			blob.failWrite = dry.writes - 1;
			blob.half = true;
		}
		const auto old = snap(blob);
		ASSERT_FALSE(commit_package_changes(*package).has_value());
		const auto tornSize = blob.bytes.size();
		const Bytes tornTail { blob.bytes.begin() + static_cast<std::ptrdiff_t>(contentBase), blob.bytes.end() };
		EXPECT_TRUE(snap(blob).texts == old.texts);

		blob.clearFaults();
		auto stats = CommitStats {};
		ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
		EXPECT_TRUE(stats.appended);
		const auto second = snap(blob);
		ASSERT_TRUE(second.ok);
		EXPECT_EQ(second.texts.at(keyOf(world.ids[2])), std::string(900uz, 'T'));
		EXPECT_GE(second.indexOffset + contentBase, tornSize);
		EXPECT_TRUE(std::equal(tornTail.begin(), tornTail.end(), blob.bytes.begin() + static_cast<std::ptrdiff_t>(contentBase)));
	}

	TEST(Append, DeadSpaceSurvivesReopen) {
		MemBlob blob;
		World world;
		world.seed(blob, 16uz, 4096uz);
		const auto base = snap(blob);
		auto expectedDead = static_cast<u64>(blob.bytes.size()) - contentBase - base.slot.liveBytes;

		for (auto round = 0uz; round < 3uz; ++round) {
			std::optional<ReadWritePackage> package;
			open(blob, package);
			ASSERT_TRUE(package.has_value());
			const auto oldIndex = package->getHeader().indexSize;
			const auto oldSize = 4096uLL;
			world.replace(*package, round, std::string(oldSize, static_cast<char>('A' + round)));
			auto stats = CommitStats {};
			ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
			EXPECT_TRUE(stats.appended);
			expectedDead += oldSize + oldIndex;
		}

		const auto reopened = snap(blob);
		ASSERT_TRUE(reopened.ok);
		EXPECT_EQ(static_cast<u64>(blob.bytes.size()) - contentBase - reopened.slot.liveBytes, expectedDead);
		EXPECT_EQ(reopened.texts.at(keyOf(world.ids[2])), std::string(4096uz, 'C'));
	}

	TEST(Append, GrowAndShrinkArchive) {
		MemBlob blob;
		World world;
		world.seed(blob, 12uz, 4000uz);

		{
			std::optional<ReadWritePackage> package;
			open(blob, package);
			world.replace(*package, 0uz, std::string(5000uz, 'G'));
			auto stats = CommitStats {};
			ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
			EXPECT_TRUE(stats.appended);
		}
		{
			std::optional<ReadWritePackage> package;
			open(blob, package);
			for (auto& linked : package->getLinker()) {
				if (linked.first == world.ids[1]) {
					linked.second.changes.emplace_back(package::ArchiveDeltaDrop { .where = 0, .byteCount = 4000 });
				}
			}
			auto stats = CommitStats {};
			ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
			EXPECT_TRUE(stats.appended);
		}
		{
			std::optional<ReadWritePackage> package;
			open(blob, package);
			world.replace(*package, 2uz, "");
			auto stats = CommitStats {};
			ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
			EXPECT_TRUE(stats.appended);
		}

		const auto reopened = snap(blob);
		ASSERT_TRUE(reopened.ok);
		EXPECT_EQ(reopened.texts.at(keyOf(world.ids[0])), std::string(5000uz, 'G'));
		EXPECT_EQ(reopened.texts.count(keyOf(world.ids[1])), 0uz); // dropping every byte removes the archive
		EXPECT_EQ(reopened.texts.at(keyOf(world.ids[2])), ""); // rewritten to zero bytes, the entry stays

		auto sink = engine::diag::CollectingSink {};
		auto readonly = open_readonly_package(blob, "t.hgpk", sink);
		ASSERT_TRUE(readonly.has_value());
		EXPECT_TRUE(verify_package_archives(blob, readonly.value().getLinker()).has_value());

		auto found = false;
		for (const auto& linked : readonly.value().getLinker()) {
			if (linked.first != world.ids[2]) {
				continue;
			}

			found = true;
			EXPECT_EQ(linked.second.data.size, 0);
			EXPECT_EQ(linked.second.check.crcSize, 0uLL);
			EXPECT_EQ(linked.second.check.crc32, engine::crypto::Crc32 {}.finalize());
		}
		EXPECT_TRUE(found);
	}

	TEST(Append, CompactsAtHalfDeadSpace) {
		constexpr auto archive = 1000uz;
		// Dead space after the commit is the old dead space, the old archive and the old index, whatever the new size is.
		auto run = [&](const bool over_) {
			MemBlob blob;
			World world;
			world.seed(blob, 2uz, archive);
			const auto before = snap(blob);
			const auto oldDead = static_cast<u64>(blob.bytes.size()) - contentBase - before.slot.liveBytes;
			const auto indexSize = 2uLL * sizeof(package::IndexedV2);
			const auto dead = oldDead + archive + indexSize;
			// Append while dead * 2 <= live, live = size + other archive + new index.
			auto size = static_cast<size_t>(2uLL * dead - archive - indexSize);
			if (over_) {
				--size;
			}

			std::optional<ReadWritePackage> package;
			open(blob, package);
			world.replace(*package, 0uz, std::string(size, 'Z'));
			auto stats = CommitStats {};
			ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
			EXPECT_EQ(stats.appended, not over_);

			const auto after = snap(blob);
			ASSERT_TRUE(after.ok);
			EXPECT_EQ(after.texts.at(keyOf(world.ids[0])), std::string(size, 'Z'));
			const auto deadAfter = static_cast<u64>(blob.bytes.size()) - contentBase - after.slot.liveBytes;
			if (over_) {
				EXPECT_EQ(deadAfter, 0uLL);

			} else {
				EXPECT_EQ(deadAfter, dead);
			}
		};
		run(false);
		run(true);
	}

	TEST(Append, FlushFailureAfterSlotKeepsOldMemoryState) {
		MemBlob blob;
		World world;
		world.seed(blob, 16uz, 4000uz);
		const auto before = snap(blob);

		std::optional<ReadWritePackage> package;
		open(blob, package);
		world.replace(*package, 0uz, std::string(300uz, 'F'));
		blob.clearFaults();
		blob.failFlush = 1;
		const auto result = commit_package_changes(*package);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().kind, Kind::eFlushFailed);
		EXPECT_FALSE(result.error().replaced);
		EXPECT_TRUE(package->getLinker().hasChanges());
		EXPECT_EQ(package->getSlotState().active, before.slot.active);
		EXPECT_EQ(package->getSlotState().sequence, before.slot.sequence);

		// The slot write itself reached the blob.
		const auto reopened = snap(blob);
		ASSERT_TRUE(reopened.ok);
		EXPECT_EQ(reopened.texts.at(keyOf(world.ids[0])), std::string(300uz, 'F'));

		blob.clearFaults();
		ASSERT_TRUE(commit_package_changes(*package).has_value());
		const auto next = snap(blob);
		ASSERT_TRUE(next.ok);
		EXPECT_EQ(next.texts.at(keyOf(world.ids[0])), std::string(300uz, 'F'));
		EXPECT_FALSE(package->getLinker().hasChanges());
	}

	TEST(Append, CorruptOldByteFailsAppendBeforeAnyWrite) {
		MemBlob blob;
		World world;
		world.seed(blob, 16uz, 4000uz);
		std::optional<ReadWritePackage> package;
		open(blob, package);
		for (auto& linked : package->getLinker()) {
			if (linked.first != world.ids[0uz]) {
				continue;
			}

			const auto at = static_cast<size_t>(contentBase + linked.second.data.offset) + 10uz;
			blob.bytes[at] = static_cast<_::byte>(static_cast<unsigned char>(blob.bytes[at]) ^ 0x01);
		}
		// A partial replace keeps (copies) the damaged old head, so the append refuses it.
		for (auto& linked : package->getLinker()) {
			if (linked.first != world.ids[0uz]) {
				continue;
			}

			linked.second.changes.emplace_back(
				package::ArchiveDeltaReplace {
					.where = 100,
					.byteCount = 50,
					.withSizedData = world.keep.make(std::string(300uz, 'C'))
				}
			);
		}
		blob.clearFaults();
		const auto before = blob.bytes;

		const auto result = commit_package_changes(*package);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().kind, Kind::eDamagedSource);
		EXPECT_EQ(blob.writes, 0);
		EXPECT_TRUE(blob.bytes == before);
		EXPECT_TRUE(package->getLinker().hasChanges());
	}

	TEST(Append, CorruptArchiveReplacedCompletelyCommits) {
		MemBlob blob;
		World world;
		world.seed(blob, 16uz, 4000uz);
		std::optional<ReadWritePackage> package;
		open(blob, package);
		for (auto& linked : package->getLinker()) {
			if (linked.first != world.ids[0uz]) {
				continue;
			}

			const auto at = static_cast<size_t>(contentBase + linked.second.data.offset) + 10uz;
			blob.bytes[at] = static_cast<_::byte>(static_cast<unsigned char>(blob.bytes[at]) ^ 0x01);
		}

		// No old byte of the archive survives, so its damage does not matter.
		world.replace(*package, 0uz, std::string(300uz, 'C'));
		blob.clearFaults();

		ASSERT_TRUE(commit_package_changes(*package).has_value());
		EXPECT_FALSE(package->getLinker().hasChanges());
	}

	TEST(Append, NoChangesWritesNothing) {
		MemBlob blob;
		World world;
		world.seed(blob, 4uz, 1000uz);
		std::optional<ReadWritePackage> package;
		open(blob, package);
		blob.clearFaults();
		const auto before = blob.bytes;

		auto stats = CommitStats { .written = ~0uLL };
		ASSERT_TRUE(commit_package_changes(*package, &stats).has_value());
		EXPECT_EQ(stats.written, 0uLL);
		EXPECT_EQ(blob.writes, 0);
		EXPECT_TRUE(blob.bytes == before);
	}

	TEST(Append, FileBlobAppend) {
		const auto dir = std::filesystem::temp_directory_path() / "heliogrim_append_file";
		std::filesystem::remove_all(dir);
		std::filesystem::create_directories(dir);
		const auto path = dir / "t.hgpk";

		MemBlob seeded;
		World world;
		world.seed(seeded, 8uz, 4uz * kib);
		{
			std::ofstream out { path, std::ios::binary | std::ios::trunc };
			out.write(reinterpret_cast<const char*>(seeded.bytes.data()), static_cast<std::streamsize>(seeded.bytes.size()));
		}
		const auto before = snap(seeded);

		auto stats = CommitStats {};
		{
			LfsSyncBlob file { fs::Path { path } };
			auto sink = engine::diag::CollectingSink {};
			auto opened = open_read_write_package(file, "t.hgpk", sink);
			ASSERT_TRUE(opened.has_value());
			for (auto& linked : opened.value().getLinker()) {
				if (linked.first == world.ids[7]) {
					linked.second.changes.emplace_back(
						package::ArchiveDeltaReplace {
							.where = 0,
							.byteCount = static_cast<streamsize>(linked.second.data.size),
							.withSizedData = world.keep.make(std::string(kib, 'L'))
						}
					);
				}
			}
			ASSERT_TRUE(commit_package_changes(opened.value(), &stats).has_value());
		}
		EXPECT_TRUE(stats.appended);
		EXPECT_LE(stats.written, kib + 9uLL * sizeof(package::IndexedV2) + sizeof(PackageSlot));
		// The slot is rewritten inside the file, everything else is new bytes.
		EXPECT_EQ(std::filesystem::file_size(path), seeded.bytes.size() + stats.written - sizeof(PackageSlot));

		MemBlob after;
		{
			std::ifstream in { path, std::ios::binary };
			const std::string text((std::istreambuf_iterator<char> { in }), std::istreambuf_iterator<char> {});
			after.bytes.assign(reinterpret_cast<const _::byte*>(text.data()), reinterpret_cast<const _::byte*>(text.data()) + text.size());
		}
		const auto reopened = snap(after);
		ASSERT_TRUE(reopened.ok);
		EXPECT_EQ(reopened.texts.at(keyOf(world.ids[7])), std::string(kib, 'L'));
		EXPECT_EQ(reopened.slot.sequence, before.slot.sequence + 1uLL);
		std::filesystem::remove_all(dir);
	}

	TEST(Append, CompactForcesReplaceOnSmallChange) {
		MemBlob blob;
		World world;
		world.seed(blob, 16uz, 4096uz);
		std::optional<ReadWritePackage> package;
		open(blob, package);
		world.replace(*package, 3uz, std::string(4096uz, 'K'));

		auto stats = CommitStats {};
		ASSERT_TRUE(compact_package(*package, &stats).has_value());
		EXPECT_FALSE(stats.appended);
		const auto after = snap(blob);
		ASSERT_TRUE(after.ok);
		EXPECT_EQ(static_cast<u64>(blob.bytes.size()), contentBase + after.slot.liveBytes);
		EXPECT_EQ(after.texts.at(keyOf(world.ids[3])), std::string(4096uz, 'K'));
	}

	TEST(Append, UnknownDeltaTypeRefusesCommit) {
		for (const auto add : { false, true }) {
			SCOPED_TRACE(add);
			MemBlob blob;
			World world;
			world.seed(blob, 16uz, 4096uz);
			std::optional<ReadWritePackage> package;
			open(blob, package);
			const auto before = blob.bytes;

			if (add) {
				auto& linked = package->getLinker().add({ .type = ArchiveType::eRaw, .guid = ArchiveGuid::random() });
				auto& data = world.keep.make("new");
				data.setType(static_cast<ArchiveType>(0x7E));
				linked.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0, .sizedData = data });

			} else {
				for (auto& linked : package->getLinker()) {
					if (linked.first == world.ids[0]) {
						auto& data = world.keep.make("xyz");
						data.setType(static_cast<ArchiveType>(0x7E));
						linked.second.changes.emplace_back(
							package::ArchiveDeltaReplace { .where = 0, .byteCount = 4096, .withSizedData = data }
						);
					}
				}
			}

			blob.clearFaults();
			auto stats = CommitStats { .written = ~0uLL };
			const auto result = commit_package_changes(*package, &stats);
			ASSERT_FALSE(result.has_value());
			EXPECT_EQ(result.error().kind, Kind::eRefused);
			EXPECT_EQ(stats.written, 0uLL);
			EXPECT_EQ(blob.writes, 0);
			EXPECT_TRUE(blob.bytes == before);
			EXPECT_TRUE(package->getLinker().hasChanges());
		}
	}

	TEST(Append, UnknownBlobSizeOpensAndCommits) {
		for (const auto v1 : { false, true }) {
			MemBlob blob;
			World world;
			if (v1) {
				const auto x = ArchiveGuid::random();
				const auto y = ArchiveGuid::random();
				blob.bytes = hg::test::makeV1Image(x, y, true);
				world.ids = { y, x };

			} else {
				world.seed(blob, 4uz, 1000uz);
			}

			blob.unknownSize = true;
			std::optional<ReadWritePackage> package;
			open(blob, package);
			ASSERT_TRUE(package.has_value());
			world.replace(*package, 0uz, std::string(200uz, 'U'));
			ASSERT_TRUE(commit_package_changes(*package).has_value());

			blob.clearFaults();
			const auto after = snap(blob);
			ASSERT_TRUE(after.ok);
			EXPECT_EQ(after.texts.at(keyOf(world.ids[0uz])), std::string(200uz, 'U'));
		}
	}

	TEST(Append, CorruptIndexEntryRefusesCommit) {
		for (const auto mode : { 0, 1, 2 }) {
			MemBlob blob;
			World world;
			world.seed(blob, 4uz, 1000uz);
			std::optional<ReadWritePackage> package;
			open(blob, package);
			for (auto& linked : package->getLinker()) {
				if (linked.first != world.ids[1uz]) {
					continue;
				}

				if (mode == 0) {
					linked.second.data.offset = -1;
				}

				if (mode == 1) {
					linked.second.data.size = -1;
				}

				if (mode == 2) {
					linked.second.data.size = 1 << 30;
				}
			}
			world.replace(*package, 0uz, std::string(300uz, 'C'));
			blob.clearFaults();
			const auto before = blob.bytes;

			const auto result = commit_package_changes(*package);
			ASSERT_FALSE(result.has_value());
			EXPECT_EQ(result.error().kind, Kind::eDamagedSource);
			EXPECT_EQ(blob.writes, 0);
			EXPECT_TRUE(blob.bytes == before);
			EXPECT_TRUE(package->getLinker().hasChanges());
		}
	}

	TEST(Append, ShortCrcSizeUsesV2PreCheck) {
		for (const auto corrupt : { false, true }) {
			MemBlob blob;
			World world;
			world.seed(blob, 4uz, 1000uz);
			std::optional<ReadWritePackage> package;
			open(blob, package);
			for (auto& linked : package->getLinker()) {
				if (linked.first != world.ids[0uz]) {
					continue;
				}

				const auto at = static_cast<size_t>(contentBase + linked.second.data.offset);
				auto crc = engine::crypto::crc32Of(std::span<const _::byte> { blob.bytes.data() + at, 500uz });
				if (corrupt) {
					crc ^= 1u;
				}

				linked.second.check.crcSize = 500uLL;
				linked.second.check.crc32 = crc;
				// A partial replace copies the old bytes, so only the changed archive is checked.
				linked.second.changes.emplace_back(
					package::ArchiveDeltaReplace {
						.where = 600,
						.byteCount = 50,
						.withSizedData = world.keep.make(std::string(300uz, 'C'))
					}
				);
			}
			blob.clearFaults();
			const auto before = blob.bytes;

			const auto result = commit_package_changes(*package);
			if (corrupt) {
				ASSERT_FALSE(result.has_value());
				EXPECT_EQ(result.error().kind, Kind::eDamagedSource);
				EXPECT_EQ(blob.writes, 0);
				EXPECT_TRUE(blob.bytes == before);

			} else {
				EXPECT_TRUE(result.has_value());
			}
		}
	}

	TEST(Append, OldSegmentCopyFailureKeepsChangesDirty) {
		MemBlob blob;
		World world;
		world.seed(blob, 4uz, 1000uz);
		std::optional<ReadWritePackage> package;
		open(blob, package);
		for (auto& linked : package->getLinker()) {
			if (linked.first != world.ids[0uz]) {
				continue;
			}

			// An empty checked range skips the pre-read, so the copy itself meets the fault.
			linked.second.check.crcSize = 0uLL;
			linked.second.check.crc32 = 0u;
			linked.second.changes.emplace_back(
				package::ArchiveDeltaReplace {
					.where = 100,
					.byteCount = 10,
					.withSizedData = world.keep.make(std::string(10uz, 'Z'))
				}
			);
		}
		const auto before = snap(blob).texts;
		for (auto& linked : package->getLinker()) {
			if (linked.first != world.ids[0uz]) {
				continue;
			}

			blob.failReadFrom = static_cast<streamoff>(contentBase + linked.second.data.offset);
			blob.failReadTo = blob.failReadFrom + 1000;
		}

		const auto result = commit_package_changes(*package);
		ASSERT_FALSE(result.has_value());
		EXPECT_TRUE(package->getLinker().hasChanges());

		blob.clearFaults();
		EXPECT_EQ(snap(blob).texts, before);
	}

	TEST(Append, MetaRangeIsCopiedOnCompact) {
		for (const auto fail : { false, true }) {
			MemBlob blob;
			World world;
			world.seed(blob, 4uz, 1000uz);
			std::optional<ReadWritePackage> package;
			open(blob, package);
			// The old index lies inside the content range, so it stands in for meta bytes.
			auto& header = package->getHeader();
			header.metaOffset = static_cast<decltype(header.metaOffset)>(header.indexOffset);
			header.metaSize = 16;
			if (fail) {
				blob.failReadFrom = static_cast<streamoff>(header.indexOffset);
				blob.failReadTo = blob.failReadFrom + 16;
			}

			const auto result = compact_package(*package);
			if (fail) {
				EXPECT_FALSE(result.has_value());
				continue;
			}
			ASSERT_TRUE(result.has_value());
			blob.clearFaults();
			std::optional<ReadWritePackage> reopened;
			open(blob, reopened);
			ASSERT_TRUE(reopened.has_value());
			EXPECT_EQ(reopened->getHeader().metaSize, 16);
		}
	}

	// Delta hasError early returns are not constructible through the public API; not covered.

	namespace {
		std::string keyOf(ref<const ArchiveGuid> guid_) {
			std::string key;
			for (const auto& b : guid_) {
				key += std::to_string(static_cast<unsigned>(b)) + ",";
			}

			return key;
		}

		std::string fill(const size_t index_, const size_t size_) {
			return std::string(size_, static_cast<char>('a' + index_ % 26uz));
		}

		Snap snap(ref<MemBlob> blob_) {
			Snap result;
			auto sink = engine::diag::CollectingSink {};
			auto opened = open_read_write_package(blob_, "t.hgpk", sink);
			if (not opened.has_value()) {
				return result;
			}

			result.ok = true;
			result.slot = opened.value().getSlotState();
			result.indexOffset = opened.value().getHeader().indexOffset;
			for (const auto& linked : opened.value().getLinker()) {
				std::string text(static_cast<size_t>(linked.second.data.size), '\0');
				blob_.read(
					static_cast<streamoff>(contentBase + linked.second.data.offset),
					std::span<_::byte> { reinterpret_cast<_::byte*>(text.data()), text.size() }
				);
				result.texts.emplace(keyOf(linked.first), std::move(text));
				result.offsets.emplace(keyOf(linked.first), static_cast<s64>(linked.second.data.offset));
			}
			return result;
		}

		void open(ref<MemBlob> blob_, ref<std::optional<ReadWritePackage>> out_) {
			auto sink = engine::diag::CollectingSink {};
			auto opened = open_read_write_package(blob_, "t.hgpk", sink);
			EXPECT_TRUE(opened.has_value());
			if (opened.has_value()) {
				out_.emplace(std::move(opened).value());
			}
		}
	}
}
