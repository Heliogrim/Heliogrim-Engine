#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	// Strong ids: no implicit conversion from integers, so Handle::make arguments cannot be swapped.
	enum class DomainId : u16 {};

	enum class HandleGeneration : u32 {};

	enum class SlotIndex : u32 {};

	/**
	 * Volatile domain: handles that belong to no cluster region.
	 */
	inline constexpr DomainId volatileDomain { 0u };

	/**
	 * Generational handle; bit layout (msb to lsb): 12 bit domain | 20 bit generation | 32 bit index.
	 *
	 * shortcut: 20-bit generation wraps after 1M reuses of one index, upgrade to 64-bit handles if long sessions hit it
	 */
	struct Handle {
	public:
		constexpr static u64 indexBits = 32uLL;
		constexpr static u64 generationBits = 20uLL;
		constexpr static u64 domainBits = 12uLL;

		constexpr static u64 generationMask = (1uLL << generationBits) - 1uLL;
		constexpr static u64 domainMask = (1uLL << domainBits) - 1uLL;

	public:
		constexpr Handle() noexcept = default;

	private:
		constexpr explicit Handle(const u64 bits_) noexcept :
			bits(bits_) {}

	public:
		[[nodiscard]] constexpr bool operator==(const Handle&) const noexcept = default;

		[[nodiscard]] constexpr std::strong_ordering operator<=>(const Handle&) const noexcept = default;

	private:
		u64 bits = ~0uLL;

	public:
		[[nodiscard]] constexpr DomainId domain() const noexcept {
			return static_cast<DomainId>((bits >> (indexBits + generationBits)) & domainMask);
		}

		[[nodiscard]] constexpr u64 generation() const noexcept {
			return (bits >> indexBits) & generationMask;
		}

		[[nodiscard]] constexpr u32 slot() const noexcept {
			return static_cast<u32>(bits & 0xFFFFFFFFuLL);
		}

	public:
		[[nodiscard]] constexpr static Handle make(
			const DomainId domain_,
			const HandleGeneration generation_,
			const SlotIndex index_
		) noexcept {
			return Handle {
				((static_cast<u64>(domain_) & domainMask) << (indexBits + generationBits)) |
				((static_cast<u64>(generation_) & generationMask) << indexBits) |
				static_cast<u64>(index_)
			};
		}
	};
}
