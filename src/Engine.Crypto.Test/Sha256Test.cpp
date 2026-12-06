#include "pch.h"

#include "../Engine.Crypto/Hash/Sha256Portable.hpp"

/**/

import Engine.Common;
import Engine.Crypto;

using namespace hg::engine::crypto;
using namespace hg;

namespace {
	std::span<const _::byte> bytes(const std::string& text_) {
		return { reinterpret_cast<ptr<const _::byte>>(text_.data()), text_.size() };
	}
}

TEST(Sha256Test, Empty) {
	EXPECT_EQ(toHex(sha256({})), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(Sha256Test, Abc) {
	EXPECT_EQ(toHex(sha256(bytes("abc"))), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(Sha256Test, StreamingInThreeChunksEqualsOneShot) {
	const auto text = std::string { "The quick brown fox jumps over the lazy dog, again and again and again, across a block boundary." };
	const auto all = bytes(text);

	auto hasher = Sha256 {};
	hasher.update(all.subspan(0uz, 7uz)).update(all.subspan(7uz, 60uz)).update(all.subspan(67uz));
	EXPECT_EQ(std::move(hasher).finalize(), sha256(all));
}

TEST(Sha256Test, MillionA) {
	const auto text = std::string(1000000uz, 'a');
	EXPECT_EQ(toHex(sha256(bytes(text))), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(Sha256Test, PaddingBoundaries) {
	EXPECT_EQ(toHex(sha256(bytes(std::string(55uz, 'a')))), "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
	EXPECT_EQ(toHex(sha256(bytes(std::string(56uz, 'a')))), "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
	EXPECT_EQ(toHex(sha256(bytes(std::string(64uz, 'a')))), "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
}

TEST(Sha256Test, FipsTwoBlockVector) {
	const auto text = std::string { "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq" };
	constexpr auto expected = "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1";
	EXPECT_EQ(toHex(sha256(bytes(text))), expected);

	auto hasher = Sha256 {};
	const auto all = bytes(text);
	for (auto i = 0uz; i < all.size(); ++i) {
		hasher.update(all.subspan(i, 1uz));
	}
	EXPECT_EQ(toHex(std::move(hasher).finalize()), expected);
}

TEST(Sha256Test, FromHexRoundTripsToHex) {
	const auto digest = sha256(bytes("abc"));
	const auto parsed = fromHex(toHex(digest));
	ASSERT_TRUE(parsed.has_value());
	EXPECT_EQ(*parsed, digest);
}

TEST(Sha256Test, FromHexRejectsMalformedText) {
	const auto good = toHex(sha256(bytes("abc")));
	EXPECT_FALSE(fromHex("").has_value());
	EXPECT_FALSE(fromHex(good.substr(1)).has_value());
	EXPECT_FALSE(fromHex(good + "0").has_value());
	EXPECT_FALSE(fromHex(std::string(64uz, 'g')).has_value());
	EXPECT_FALSE(fromHex(std::string(64uz, 'A')).has_value());
}

namespace {
	std::array<u8, 32uLL> portable(std::span<const _::byte> data_) {
		auto hasher = Sha256Portable {};
		hasher.update(reinterpret_cast<const u8*>(data_.data()), data_.size());
		return std::move(hasher).finalize();
	}
}

TEST(Sha256PortableTest, KnownAnswers) {
	EXPECT_EQ(toHex(portable({})), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	EXPECT_EQ(toHex(portable(bytes("abc"))), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	EXPECT_EQ(
		toHex(portable(bytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))),
		"248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
	);
	EXPECT_EQ(toHex(portable(bytes(std::string(1000000uz, 'a')))), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
	EXPECT_EQ(toHex(portable(bytes(std::string(55uz, 'a')))), "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
	EXPECT_EQ(toHex(portable(bytes(std::string(56uz, 'a')))), "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
	EXPECT_EQ(toHex(portable(bytes(std::string(64uz, 'a')))), "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
}

TEST(Sha256PortableTest, RandomStreamingMatchesPublicApi) {
	auto rng = std::mt19937_64 { 12345uLL };
	for (auto round = 0; round < 200; ++round) {
		auto data = std::vector<_::byte>(rng() % 5000uz);
		for (auto& b : data) {
			b = static_cast<_::byte>(rng());
		}

		auto pub = Sha256 {};
		auto port = Sha256Portable {};
		for (auto off = 0uz; off < data.size();) {
			const auto n = std::min<std::size_t>(1uz + rng() % 150uz, data.size() - off);
			pub.update(std::span { data }.subspan(off, n));
			port.update(reinterpret_cast<const u8*>(data.data()) + off, n);
			off += n;
		}
		EXPECT_EQ(std::move(pub).finalize(), std::move(port).finalize());
	}
}

TEST(Sha256Test, CopyContinuesIndependently) {
	auto a = Sha256 {};
	a.update(bytes("ab"));
	auto b = a;
	a.update(bytes("c"));
	b.update(bytes("d"));
	EXPECT_EQ(std::move(a).finalize(), sha256(bytes("abc")));
	EXPECT_EQ(std::move(b).finalize(), sha256(bytes("abd")));
}
