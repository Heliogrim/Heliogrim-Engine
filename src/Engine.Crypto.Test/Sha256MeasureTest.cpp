#include "pch.h"

#include "../Engine.Crypto/Hash/Sha256Portable.hpp"

/**/

import Engine.Common;
import Engine.Crypto;
import std;

using namespace hg::engine::crypto;
using namespace hg;

namespace {
	constexpr std::size_t chunk = 1uz << 20;

	using Fn = std::function<Sha256Digest(std::span<const _::byte>)>;

	[[nodiscard]] Sha256Digest publicOneShot(std::span<const _::byte> data_) {
		return sha256(data_);
	}

	[[nodiscard]] Sha256Digest publicStreamed(std::span<const _::byte> data_) {
		Sha256 hash {};
		for (std::size_t off = 0uz; off < data_.size(); off += chunk) {
			hash.update(data_.subspan(off, std::min(chunk, data_.size() - off)));
		}
		return std::move(hash).finalize();
	}

	[[nodiscard]] Sha256Digest portableStreamed(std::span<const _::byte> data_) {
		Sha256Portable hash {};
		for (std::size_t off = 0uz; off < data_.size(); off += chunk) {
			hash.update(reinterpret_cast<const u8*>(data_.data()) + off, std::min(chunk, data_.size() - off));
		}
		return std::move(hash).finalize();
	}

	/* one warm-up, then median of five; MB/s with MB = 10^6 bytes */
	[[nodiscard]] double mbps(const Fn& fn_, std::span<const _::byte> data_, ref<Sha256Digest> digest_) {
		digest_ = fn_(data_);
		std::array<double, 5> s {};
		for (auto& v : s) {
			const auto begin = std::chrono::steady_clock::now();
			digest_ = fn_(data_);
			const auto end = std::chrono::steady_clock::now();
			v = static_cast<double>(data_.size()) / 1e6 / std::chrono::duration<double>(end - begin).count();
		}
		std::ranges::sort(s);
		return s[2];
	}
}

TEST(DISABLED_Sha256Measure, PublicVsPortable) {
	std::printf("| size | mode | public MB/s | portable MB/s | equal |\n|---|---|---:|---:|:---:|\n");
	for (const auto mib : std::array { 1uz, 64uz, 1024uz }) {
		std::vector<_::byte> buf {};
		try {
			buf.resize(mib << 20);
		} catch (const std::bad_alloc&) {
			std::printf("| %zu MiB | skipped (allocation failed) | | | |\n", mib);
			continue;
		}
		std::uint64_t x = 0x9e3779b97f4a7c15uLL;
		for (auto& b : buf) {
			x ^= x << 13;
			x ^= x >> 7;
			x ^= x << 17;
			b = static_cast<_::byte>(x >> 56);
		}

		for (const bool streamed : { false, true }) {
			Sha256Digest a {}, b {};
			const auto pub = mbps(streamed ? Fn { publicStreamed } : Fn { publicOneShot }, buf, a);
			const auto port = mbps(Fn { portableStreamed }, buf, b);
			std::printf("| %zu MiB | %s | %.1f | %.1f | %s |\n", mib, streamed ? "stream 1 MiB" : "one-shot", pub, port, a == b ? "yes" : "NO");
			EXPECT_EQ(a, b);
		}
	}
}
