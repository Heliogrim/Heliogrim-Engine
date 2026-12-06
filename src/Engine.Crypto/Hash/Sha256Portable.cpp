#include "Sha256Portable.hpp"

#include <algorithm>
#include <bit>

using namespace hg::engine::crypto;

namespace {
	constexpr std::array<std::uint32_t, 64uLL> roundConstants {
		0x428a2f98uL, 0x71374491uL, 0xb5c0fbcfuL, 0xe9b5dba5uL, 0x3956c25buL, 0x59f111f1uL, 0x923f82a4uL, 0xab1c5ed5uL,
		0xd807aa98uL, 0x12835b01uL, 0x243185beuL, 0x550c7dc3uL, 0x72be5d74uL, 0x80deb1feuL, 0x9bdc06a7uL, 0xc19bf174uL,
		0xe49b69c1uL, 0xefbe4786uL, 0x0fc19dc6uL, 0x240ca1ccuL, 0x2de92c6fuL, 0x4a7484aauL, 0x5cb0a9dcuL, 0x76f988dauL,
		0x983e5152uL, 0xa831c66duL, 0xb00327c8uL, 0xbf597fc7uL, 0xc6e00bf3uL, 0xd5a79147uL, 0x06ca6351uL, 0x14292967uL,
		0x27b70a85uL, 0x2e1b2138uL, 0x4d2c6dfcuL, 0x53380d13uL, 0x650a7354uL, 0x766a0abbuL, 0x81c2c92euL, 0x92722c85uL,
		0xa2bfe8a1uL, 0xa81a664buL, 0xc24b8b70uL, 0xc76c51a3uL, 0xd192e819uL, 0xd6990624uL, 0xf40e3585uL, 0x106aa070uL,
		0x19a4c116uL, 0x1e376c08uL, 0x2748774cuL, 0x34b0bcb5uL, 0x391c0cb3uL, 0x4ed8aa4auL, 0x5b9cca4fuL, 0x682e6ff3uL,
		0x748f82eeuL, 0x78a5636fuL, 0x84c87814uL, 0x8cc70208uL, 0x90befffauL, 0xa4506cebuL, 0xbef9a3f7uL, 0xc67178f2uL
	};
}

Sha256Portable& Sha256Portable::update(const std::uint8_t* data_, const std::size_t size_) {
	_length += size_;
	auto cursor = data_;
	auto remaining = size_;
	while (remaining > 0uz) {
		const auto take = std::min<std::size_t>(remaining, 64uz - _blockFill);
		std::copy_n(cursor, take, _block.data() + _blockFill);
		_blockFill += take;
		cursor += take;
		remaining -= take;
		if (_blockFill == 64uLL) {
			compress(_block.data());
			_blockFill = 0uLL;
		}
	}
	return *this;
}

std::array<std::uint8_t, 32uLL> Sha256Portable::finalize() && {
	const auto bitLength = _length * 8uLL;

	const auto pad = std::uint8_t { 0x80u };
	update(&pad, 1uz);
	const auto zero = std::uint8_t { 0x00u };
	while (_blockFill != 56uLL) {
		update(&zero, 1uz);
	}
	for (auto i = 0; i < 8; ++i) {
		const auto b = static_cast<std::uint8_t>(bitLength >> (56 - i * 8));
		update(&b, 1uz);
	}

	auto digest = std::array<std::uint8_t, 32uLL> {};
	for (auto i = 0uz; i < 8uz; ++i) {
		for (auto j = 0uz; j < 4uz; ++j) {
			digest[i * 4uz + j] = static_cast<std::uint8_t>(_state[i] >> (24 - j * 8));
		}
	}
	return digest;
}

void Sha256Portable::compress(const std::uint8_t* block_) {
	std::array<std::uint32_t, 64uLL> w {};
	for (auto i = 0uz; i < 16uz; ++i) {
		// Note: Words are big-endian in the stream, assemble them without depending on host byte order.
		w[i] = (std::uint32_t(block_[i * 4uz]) << 24) | (std::uint32_t(block_[i * 4uz + 1uz]) << 16) |
			(std::uint32_t(block_[i * 4uz + 2uz]) << 8) | std::uint32_t(block_[i * 4uz + 3uz]);
	}
	for (auto i = 16uz; i < 64uz; ++i) {
		const auto s0 = std::rotr(w[i - 15uz], 7) ^ std::rotr(w[i - 15uz], 18) ^ (w[i - 15uz] >> 3);
		const auto s1 = std::rotr(w[i - 2uz], 17) ^ std::rotr(w[i - 2uz], 19) ^ (w[i - 2uz] >> 10);
		w[i] = w[i - 16uz] + s0 + w[i - 7uz] + s1;
	}

	auto v = _state;
	for (auto i = 0uz; i < 64uz; ++i) {
		const auto s1 = std::rotr(v[4], 6) ^ std::rotr(v[4], 11) ^ std::rotr(v[4], 25);
		const auto ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
		const auto t1 = v[7] + s1 + ch + roundConstants[i] + w[i];
		const auto s0 = std::rotr(v[0], 2) ^ std::rotr(v[0], 13) ^ std::rotr(v[0], 22);
		const auto maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
		const auto t2 = s0 + maj;
		v[7] = v[6];
		v[6] = v[5];
		v[5] = v[4];
		v[4] = v[3] + t1;
		v[3] = v[2];
		v[2] = v[1];
		v[1] = v[0];
		v[0] = t1 + t2;
	}
	for (auto i = 0uz; i < 8uz; ++i) {
		_state[i] += v[i];
	}
}
