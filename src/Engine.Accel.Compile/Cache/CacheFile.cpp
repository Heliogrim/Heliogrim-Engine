#include "CacheFile.hpp"

#include <spirv-tools/libspirv.h>

import Engine.Accel.Lang;
import Engine.Common;
import std;

using namespace hg::engine::accel;
using namespace hg;

/* lives in this bundle because its link line carries SPIRV-Tools (through Engine.Accel.Lang), which the key bytes depend on */
ToolchainFingerprint hg::engine::accel::currentFingerprint() noexcept {
	auto hasher = lang::ir::ContentHasher {};
	hasher.put(StringView { spvSoftwareVersionString() });
	return { lang::ir::accelToolchainVersion, hasher.value, cacheFormatVersion };
}

void hg::engine::accel::writeCacheHeader(
	ref<Vector<u8>> out_,
	const std::span<const char, 4uz> magic_,
	ref<const ToolchainFingerprint> fp_
) {
	for (const auto ch : magic_) {
		out_.push_back(static_cast<u8>(ch));
	}

	writeLe(out_, cacheFormatVersion);
	writeLe(out_, fp_.accel);
	writeLe(out_, fp_.spirvTools);
	writeLe(out_, fp_.format);
}

Opt<u32> hg::engine::accel::readCacheHeader(
	ref<ByteReader> in_,
	const std::span<const char, 4uz> magic_,
	ref<const ToolchainFingerprint> expected_
) noexcept {
	const auto magic = in_.take(4uLL);
	if (not magic.has_value() || std::memcmp(magic->data(), magic_.data(), 4uz) != 0) {
		return None;
	}

	auto format = u32 { 0uL };
	auto found = ToolchainFingerprint {};
	auto count = u32 { 0uL };
	if (not in_.read(format) || not in_.read(found.accel) || not in_.read(found.spirvTools) || not in_.read(found.format) ||
		not in_.read(count)) {
		return None;
	}

	if (format != cacheFormatVersion || not (found == expected_)) {
		return None;
	}

	return count;
}
