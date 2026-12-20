#include "pch.h"

/**/

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <Engine.Storage.Package.Support/V2Image.hpp>

import Engine.Async;
import Engine.Common;
import Engine.Crypto;
import Engine.Diagnostics;
import Engine.Filesystem;
import Engine.IO.Dispatcher;
import Engine.Reflect;
import Engine.Resource.Archive;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Storage.Package;

using namespace hg;
using namespace hg::engine::resource;
using namespace hg::engine::storage::package;

namespace PackageFuzzImpl {
	using Bytes = Vector<_::byte>;
	using MemBlob = hg::test::MemBlob;

	struct Keep {
		Vector<uptr<BufferArchive>> archives;

		ref<Archive> make(const size_t size_, const char fill_) {
			auto archive = make_uptr<BufferArchive>();
			std::string text(size_, fill_);
			archive->reserve(text.size());
			archive->setType(ArchiveType::eRaw);
			archive->serializeBytes(text.data(), text.size(), ArchiveStreamMode::eStore);
			return *archives.emplace_back(std::move(archive));
		}
	};

	Bytes bytesOf(ref<const MemBlob> blob_) {
		const auto& span = blob_.bytes;
		return Bytes { span.begin(), span.end() };
	}

	/* v2 image: two archives committed, then a small replace that appends and leaves the old index and data dead. */
	Bytes makeV2Image() {
		Keep keep {};
		MemBlob blob {};
		auto pkg = make_read_write_package(blob);
		if (not commit_package_changes(pkg).has_value()) {
			std::fprintf(stderr, "ABORT L%d\n", __LINE__);
			std::abort();
		}

		ArchiveGuid first {};
		for (auto i = 0uz; i < 4uz; ++i) {
			const auto guid = ArchiveGuid::random();
			if (i == 0uz) {
				first = guid;
			}

			auto& linked = pkg.getLinker().add({ .type = ArchiveType::eRaw, .guid = guid });
			linked.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0, .sizedData = keep.make(1024uz, static_cast<char>('a' + i)) });
		}
		if (not commit_package_changes(pkg).has_value()) {
			std::fprintf(stderr, "ABORT L%d\n", __LINE__);
			std::abort();
		}

		for (auto& linked : pkg.getLinker()) {
			if (linked.first == first) {
				linked.second.changes.emplace_back(package::ArchiveDeltaReplace { .where = 1, .byteCount = 2, .withSizedData = keep.make(3uz, 'x') });
			}
		}
		auto stats = CommitStats {};
		if (not commit_package_changes(pkg, &stats).has_value() || not stats.appended) {
			std::fprintf(stderr, "ABORT L%d\n", __LINE__);
			std::abort();
		}

		return bytesOf(blob);
	}

	/* Same body as the fuzz target: open (v1 or v2), small change, commit (append or replace), verify. Must never abort. */
	void runOnce(const Bytes& input_) {
		const auto size_ = input_.size();
		Bytes storage(std::max(size_ * 2uz, 1uz));
		if (size_ > 0uz) {
			std::memcpy(storage.data(), input_.data(), size_);
		}

		auto blob = ByteSpanBlob { std::span<_::byte> { storage.data(), storage.size() }, size_ };

		auto sink = engine::diag::CollectingSink {};
		auto opened = open_read_write_package(blob, "fuzz.hgpk", sink);
		if (not opened.has_value()) {
			return;
		}

		auto& pkg = opened.value();

		Keep keep {};
		auto& linker = pkg.getLinker();
		if (linker.count() == 0uz) {
			auto& linked = linker.add({ .type = ArchiveType::eRaw, .guid = ArchiveGuid::random() });
			linked.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0, .sizedData = keep.make(16uz, 'n') });

		} else {
			auto& linked = *linker.begin();
			const auto count = std::min(16uz, size_);
			linked.second.changes.emplace_back(package::ArchiveDeltaReplace { .where = 0, .byteCount = static_cast<streamsize>(count), .withSizedData = keep.make(16uz, 'r') });
		}

		if (not commit_package_changes(pkg).has_value()) {
			return;
		}

		// A committed package must open again; a verify error on fuzzed content is acceptable.
		auto reSink = engine::diag::CollectingSink {};
		auto reopened = open_readonly_package(blob, "fuzz.hgpk", reSink);
		if (not reopened.has_value()) {
			ADD_FAILURE() << "committed package does not reopen";
			return;
		}
		(void)verify_package_archives(blob, reopened.value().getLinker());
	}

	Bytes mutate(Bytes in_, std::mt19937_64& rng_) {
		const auto pick = [&](const size_t n_) { return static_cast<size_t>(rng_() % std::max(n_, 1uz)); };
		const auto rounds = 1uz + pick(4uz);
		for (auto r = 0uz; r < rounds; ++r) {
			switch (pick(5uz)) {
				case 0: if (not in_.empty()) { auto& b = in_[pick(in_.size())]; b = static_cast<hg::_::byte>(static_cast<u8>(b) ^ (1u << pick(8uz))); } break;
				case 1: in_.resize(pick(in_.size() + 1uz)); break;
				case 2: for (auto n = 1uz + pick(64uz); n > 0uz; --n) { in_.push_back(static_cast<_::byte>(rng_())); } break;
				case 3: /* header, slots and the start of the index */
					if (not in_.empty()) {
						in_[pick(std::min(in_.size(), 8192uz + 256uz))] = static_cast<_::byte>(rng_());
					}

					break;
				default: /* tail: footer (v1), index (v2) */
					if (not in_.empty()) {
						in_[in_.size() - 1uz - pick(std::min(in_.size(), 128uz))] = static_cast<_::byte>(rng_());
					}

					break;
			}
		}
		return in_;
	}

	TEST(PackageFuzz, OpenCommitVerifyMutations) {
		const auto* const env = std::getenv("HG_PACKAGE_FUZZ_ITERATIONS");
		const auto iterations = env != nullptr ? std::strtoull(env, nullptr, 10) : 2000uLL;
		std::mt19937_64 rng { 0x5eedULL };

		const Bytes seeds[] = { makeV2Image(), hg::test::makeV1Image(ArchiveGuid::random(), ArchiveGuid::random(), true) };
		for (const auto& seed : seeds) {
			runOnce(seed);
		}

		for (auto i = 0uLL; i < iterations; ++i) {
			runOnce(mutate(seeds[i % 2uLL], rng));
		}
	}
}
