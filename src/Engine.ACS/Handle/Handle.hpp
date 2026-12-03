#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	// Strong ids: no implicit conversion from integers, so Handle::make arguments cannot be swapped.
	enum class DomainId : u16 {};

	enum class SlotIndex : u32 {};

	/**
	 * Identity of an actor: one per-process counter that only rises and is never reused; 0 is invalid.
	 */
	enum class Uid : u64 {};

	inline constexpr Uid invalidUid { 0uLL };

	[[nodiscard]] Uid nextUid() noexcept;

	/**
	 * Volatile domain: handles that belong to no cluster region.
	 */
	inline constexpr DomainId volatileDomain { 0u };

	/**
	 * Where an actor lives; bit layout (msb to lsb): 12 bit domain | 20 bit slot.
	 * The slot value `slotMask` is reserved as "no slot", so a domain holds at most `slotMask` live entries.
	 */
	struct Location {
	public:
		constexpr static u32 slotBits = 20u;
		constexpr static u32 domainBits = 12u;

		constexpr static u32 slotMask = (1u << slotBits) - 1u;
		constexpr static u32 domainMask = (1u << domainBits) - 1u;

	public:
		[[nodiscard]] constexpr bool operator==(const Location&) const noexcept = default;

		[[nodiscard]] constexpr std::strong_ordering operator<=>(const Location&) const noexcept = default;

	public:
		u32 bits = ~0u;

	public:
		[[nodiscard]] constexpr DomainId domain() const noexcept {
			return static_cast<DomainId>((bits >> slotBits) & domainMask);
		}

		[[nodiscard]] constexpr SlotIndex slot() const noexcept {
			return static_cast<SlotIndex>(bits & slotMask);
		}

	public:
		[[nodiscard]] constexpr static Location make(const DomainId domain_, const SlotIndex slot_) noexcept {
			return Location {
				((static_cast<u32>(domain_) & domainMask) << slotBits) | (static_cast<u32>(slot_) & slotMask)
			};
		}
	};

	/**
	 * Actor key: {uid, location, spare}; the spare 32 bits stay reserved.
	 */
	struct Handle {
	public:
		constexpr Handle() noexcept = default;

	private:
		constexpr Handle(const Uid uid_, const Location location_) noexcept :
			_uid(uid_),
			_location(location_) {}

	public:
		[[nodiscard]] constexpr bool operator==(const Handle&) const noexcept = default;

		[[nodiscard]] constexpr std::strong_ordering operator<=>(const Handle&) const noexcept = default;

	private:
		Uid _uid = invalidUid;
		Location _location {};
		u32 _spare = 0u;

	public:
		[[nodiscard]] constexpr Uid uid() const noexcept {
			return _uid;
		}

		[[nodiscard]] constexpr Location location() const noexcept {
			return _location;
		}

		[[nodiscard]] constexpr DomainId domain() const noexcept {
			return _location.domain();
		}

		[[nodiscard]] constexpr SlotIndex slot() const noexcept {
			return _location.slot();
		}

	public:
		[[nodiscard]] constexpr static Handle make(const Uid uid_, const Location location_) noexcept {
			return Handle { uid_, location_ };
		}
	};

	static_assert(sizeof(Handle) == 16uLL);

	enum class ComponentSerial : u32 {};

	inline constexpr ComponentSerial invalidSerial { ~0u };

	/**
	 * Component key: {actor uid, owner location, serial}.
	 */
	struct ComponentKey {
	public:
		[[nodiscard]] constexpr bool operator==(const ComponentKey&) const noexcept = default;

	public:
		Uid actor = invalidUid;
		Location owner {};
		ComponentSerial serial = invalidSerial;
	};

	static_assert(sizeof(ComponentKey) == 16uLL);

	using MoveMap = DenseMap<Uid, Location>;
}
