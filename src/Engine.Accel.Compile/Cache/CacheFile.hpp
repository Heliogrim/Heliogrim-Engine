#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::accel {
	/** Bump when the payload layout of any cache file changes. */
	constexpr u32 cacheFormatVersion = 4uL;

	struct ToolchainFingerprint {
		u32 accel = 0uL;
		u64 spirvTools = 0uLL;
		u32 format = 0uL;

		[[nodiscard]] bool operator==(const ToolchainFingerprint&) const noexcept = default;
	};

	/** `accelToolchainVersion`, a hash of the SPIRV-Tools version string and `cacheFormatVersion`. */
	[[nodiscard]] ToolchainFingerprint currentFingerprint() noexcept;

	/** Magic, format version, fingerprint and the `u32` entry count. */
	constexpr std::size_t cacheHeaderSize = 4uz + 4uz + 4uz + 8uz + 4uz + 4uz;

	/* the bytes of the value are the disk bytes, so the format is little-endian only */
	static_assert(std::endian::native == std::endian::little);

	/** x64 little-endian only: the bytes of the value are the disk bytes. */
	template <typename Type_> requires std::integral<Type_> || std::is_enum_v<Type_>
	void writeLe(ref<Vector<u8>> out_, const Type_ value_) {
		for (const auto byte : std::bit_cast<std::array<u8, sizeof(Type_)>>(value_)) {
			out_.push_back(byte);
		}
	}

	void writeCacheHeader(ref<Vector<u8>> out_, const std::span<const char, 4uz> magic_, ref<const ToolchainFingerprint> fp_);

	/**
	 * Bounds-checked cursor: every read and every `count` check is validated against the remaining bytes first, so no
	 * allocation can be sized from an unchecked length.
	 */
	class ByteReader {
	public:
		explicit ByteReader(const std::span<const u8> bytes_) noexcept :
			_bytes(bytes_) {}

	private:
		std::span<const u8> _bytes;
		std::size_t _pos = 0uz;

	public:
		template <typename Type_> requires std::integral<Type_> || std::is_enum_v<Type_>
		[[nodiscard]] bool read(ref<Type_> out_) noexcept {
			if (remaining() < sizeof(Type_)) {
				return false;
			}

			std::memcpy(&out_, _bytes.data() + _pos, sizeof(Type_));
			_pos += sizeof(Type_);
			return true;
		}

		/** The next `size_` bytes, empty-optional when fewer remain. */
		[[nodiscard]] Opt<std::span<const u8>> take(const u64 size_) noexcept {
			if (size_ > remaining()) {
				return None;
			}

			const auto out = _bytes.subspan(_pos, static_cast<std::size_t>(size_));
			_pos += static_cast<std::size_t>(size_);
			return out;
		}

		[[nodiscard]] std::size_t remaining() const noexcept {
			return _bytes.size() - _pos;
		}

		/** Whether `count_` elements of at least `minElement_` bytes can still fit. */
		[[nodiscard]] bool fits(const u64 count_, const u64 minElement_) const noexcept {
			return minElement_ == 0uLL ? true : count_ <= remaining() / minElement_;
		}
	};

	/** Checks magic, format and fingerprint, then reads the entry count. */
	[[nodiscard]] Opt<u32> readCacheHeader(
		ref<ByteReader> in_,
		const std::span<const char, 4uz> magic_,
		ref<const ToolchainFingerprint> expected_
	) noexcept;
}
