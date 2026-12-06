module;

#include "Sha256Portable.hpp"

#if defined(WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <bcrypt.h>
#endif

/**/

module Engine.Crypto;

import :Hash.Sha256;
import Engine.Asserts;

using namespace hg::engine::crypto;
using namespace hg;

#if defined(WIN32)
struct hg::engine::crypto::Sha256State {
	BCRYPT_HASH_HANDLE handle = nullptr;

	Sha256State() = default;
	Sha256State(const Sha256State&) = delete;
	Sha256State& operator=(const Sha256State&) = delete;

	~Sha256State() noexcept {
		if (handle != nullptr) {
			BCryptDestroyHash(handle);
		}
	}
};

namespace {
	void check(const NTSTATUS status_, const std::string_view what_) noexcept {
		if (status_ < 0) {
			::hg::panic(what_);
		}
	}
}

Sha256::Sha256() :
	_impl(std::make_unique<Sha256State>()) {
	// Note: A null hash object lets CNG allocate it (Windows 10+).
	check(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &_impl->handle, nullptr, 0, nullptr, 0, 0), "BCryptCreateHash failed.");
}

Sha256::Sha256(const Sha256& other_) :
	_impl(other_._impl != nullptr ? std::make_unique<Sha256State>() : nullptr) {
	if (_impl != nullptr) {
		check(BCryptDuplicateHash(other_._impl->handle, &_impl->handle, nullptr, 0, 0), "BCryptDuplicateHash failed.");
	}
}

ref<Sha256> Sha256::update(const std::span<const _::byte> data_) {
	auto cursor = reinterpret_cast<PUCHAR>(const_cast<ptr<_::byte>>(data_.data()));
	auto remaining = data_.size();
	while (remaining > 0uz) {
		const auto take = static_cast<ULONG>(std::min<std::size_t>(remaining, 0x40000000uz));
		check(BCryptHashData(_impl->handle, cursor, take, 0), "BCryptHashData failed.");
		cursor += take;
		remaining -= take;
	}
	return *this;
}

Sha256::result_type Sha256::finalize() && {
	auto digest = result_type {};
	check(BCryptFinishHash(_impl->handle, digest.data(), static_cast<ULONG>(digest.size()), 0), "BCryptFinishHash failed.");
	_impl.reset();
	return digest;
}
#else
struct hg::engine::crypto::Sha256State {
	Sha256Portable portable {};
};

Sha256::Sha256() :
	_impl(std::make_unique<Sha256State>()) {}

Sha256::Sha256(const Sha256& other_) :
	_impl(other_._impl != nullptr ? std::make_unique<Sha256State>(*other_._impl) : nullptr) {}

ref<Sha256> Sha256::update(const std::span<const _::byte> data_) {
	_impl->portable.update(reinterpret_cast<const std::uint8_t*>(data_.data()), data_.size());
	return *this;
}

Sha256::result_type Sha256::finalize() && {
	const auto digest = std::move(_impl->portable).finalize();
	_impl.reset();
	return digest;
}
#endif

Sha256::~Sha256() noexcept = default;

Sha256::Sha256(Sha256&&) noexcept = default;

ref<Sha256> Sha256::operator=(const Sha256& other_) {
	if (this != std::addressof(other_)) {
		auto copy = Sha256 { other_ };
		_impl = std::move(copy._impl);
	}
	return *this;
}

ref<Sha256> Sha256::operator=(Sha256&&) noexcept = default;

Sha256Digest hg::engine::crypto::sha256(const std::span<const _::byte> data_) {
	auto hasher = Sha256 {};
	hasher.update(data_);
	return std::move(hasher).finalize();
}

String hg::engine::crypto::toHex(const ref<const Sha256Digest> digest_) {
	constexpr auto digits = "0123456789abcdef";
	auto out = String {};
	out.reserve(digest_.size() * 2uz);
	for (const auto byte : digest_) {
		out += digits[byte >> 4];
		out += digits[byte & 0xFu];
	}
	return out;
}

Opt<Sha256Digest> hg::engine::crypto::fromHex(const StringView hex_) {
	auto out = Sha256Digest {};
	if (hex_.size() != out.size() * 2uz) {
		return None;
	}

	const auto nibble = [](const char c_) -> int {
		if (c_ >= '0' && c_ <= '9') {
			return c_ - '0';
		}

		if (c_ >= 'a' && c_ <= 'f') {
			return c_ - 'a' + 10;
		}

		return -1;
	};

	for (auto i = 0uz; i < out.size(); ++i) {
		const auto hi = nibble(hex_[i * 2uz]);
		const auto lo = nibble(hex_[i * 2uz + 1uz]);
		if (hi < 0 || lo < 0) {
			return None;
		}

		out[i] = static_cast<u8>(hi << 4 | lo);
	}
	return SomeVal<Sha256Digest>(out);
}
