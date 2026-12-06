#pragma once

// Not part of the module interface: the portable SHA-256 (the non-Windows path and the tests' reference).
#include <array>
#include <cstddef>
#include <cstdint>

namespace hg::engine::crypto {
	class Sha256Portable {
	public:
		Sha256Portable& update(const std::uint8_t* data_, std::size_t size_);

		// Note: The object must not be reused after finalize.
		[[nodiscard]] std::array<std::uint8_t, 32uLL> finalize() &&;

	private:
		void compress(const std::uint8_t* block_);

		std::array<std::uint32_t, 8uLL> _state {
			0x6a09e667uL, 0xbb67ae85uL, 0x3c6ef372uL, 0xa54ff53auL,
			0x510e527fuL, 0x9b05688cuL, 0x1f83d9abuL, 0x5be0cd19uL
		};
		std::array<std::uint8_t, 64uLL> _block {};
		std::uint64_t _blockFill = 0uLL;
		std::uint64_t _length = 0uLL;
	};
}
