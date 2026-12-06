#include "../pch.h"

/**/

#include <Engine.Graphics.Loader/Texture/Transformer/Ktx.hpp>
#include <Engine.Resource.Blob/Memory/ByteSpanBlob.hpp>

import std;
import Engine.Common;
import Engine.Graphics;
import Engine.Logging;

using namespace hg;

namespace {
	struct Hdr {
		u8 identifier[12];
		u32 vkFormat, typeSize, pixelWidth, pixelHeight, pixelDepth, layerCount, faceCount, levelCount, ss;
		u32 dfdOff, dfdSize, kvdOff, kvdSize;
		u64 sgdOff, sgdSize;
	};

	struct Lvl {
		u64 byteOff, byteSize, ucByteSize;
	};

	static_assert(sizeof(Hdr) == 80 && sizeof(Lvl) == 24);

	constexpr u32 rgba8 = 37;// VK_FORMAT_R8G8B8A8_UNORM

	Hdr header() {
		Hdr h {};
		constexpr u8 id[12] = { 0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32, 0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A };
		std::memcpy(h.identifier, id, 12);
		h.vkFormat = rgba8;
		h.typeSize = 1;
		h.pixelWidth = 4;
		h.pixelHeight = 4;
		h.faceCount = 1;
		h.levelCount = 1;
		return h;
	}

	Lvl level() {
		return Lvl { 104, 64, 64 };
	}

	Vector<_::byte> image(ref<const Hdr> h_, ref<const Lvl> l_, const size_t total_ = 104 + 64, const size_t levelBytes_ = 24) {
		Vector<_::byte> bytes(total_, _::byte {});
		std::memcpy(bytes.data(), &h_, std::min<size_t>(sizeof(Hdr), total_));
		if (total_ > sizeof(Hdr)) {
			std::memcpy(bytes.data() + sizeof(Hdr), &l_, std::min<size_t>(levelBytes_, total_ - sizeof(Hdr)));
		}
		return bytes;
	}

	// The header validation logs rejections; other fixtures own the global logger, so scope it to each call.
	bool check(Vector<_::byte>& bytes_) {
		engine::resource::ByteSpanBlob blob { std::span<_::byte> { bytes_.data(), bytes_.size() } };
		Logger::setup();
		const bool valid = engine::graphics::loader::transformer::isValidKtx20(blob);
		Logger::destroy();
		return valid;
	}
}

TEST(KtxHeader, Valid) {
	auto b = image(header(), level());
	EXPECT_TRUE(check(b));
}

TEST(KtxHeader, TruncatedHeader) {
	auto b = image(header(), level(), 40);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, TruncatedLevelTable) {
	auto b = image(header(), level(), 90);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, LevelOffsetPastEnd) {
	auto l = level();
	l.byteOff = 4096;
	auto b = image(header(), l);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, OffsetPlusSizeOverflow) {
	auto l = level();
	l.byteSize = l.ucByteSize = ~0uLL - 11;// 4-aligned; byteOff + byteSize wraps
	auto b = image(header(), l);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, SizeMismatch) {
	auto l = level();
	l.ucByteSize = 32;
	auto b = image(header(), l);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, LevelNotBlockAligned) {
	auto l = level();
	l.byteSize = l.ucByteSize = 65;
	auto b = image(header(), l, 104 + 65);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, Supercompressed) {
	auto h = header();
	h.ss = 2;
	auto b = image(h, level());
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, HugeLevelCount) {
	auto h = header();
	h.levelCount = 0xFFFFFFFFu;
	auto b = image(h, level());
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, WidthExceedsData) {
	auto h = header();
	h.pixelWidth = 0x10000u;
	auto b = image(h, level());
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, UnknownFormat) {
	auto h = header();
	h.vkFormat = 0;
	auto b = image(h, level());
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, ZeroWidth) {
	auto h = header();
	h.pixelWidth = 0;
	auto b = image(h, level());
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, FormatAboveRange) {
	auto h = header();
	h.vkFormat = 185;
	auto b = image(h, level());
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, ZeroLevelSize) {
	auto l = level();
	l.byteSize = l.ucByteSize = 0;
	auto b = image(header(), l);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, LevelEndPastBlob) {
	auto l = level();
	l.byteOff = 108;
	auto b = image(header(), l);
	EXPECT_FALSE(check(b));
}

TEST(KtxHeader, ImpliedSizeOverflow) {
	auto h = header();
	h.pixelWidth = h.pixelHeight = h.pixelDepth = 0xFFFFFFFFu;
	auto b = image(h, level());
	EXPECT_FALSE(check(b));
}
