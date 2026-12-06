#pragma once

#include <cstddef>
#include <type_traits>

#include "PackageHeader.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::resource {
	inline constexpr u64 packageSlotSize = 4096uLL;
	inline constexpr u64 packageContentBaseV2 = 8192uLL;

	#pragma pack(push)
	#pragma pack(1)
	struct PackageSlot {
		PackageHeader header;
		u64 sequence;
		u64 liveBytes;
		u32 indexCrc32;
		u32 parentCrc32;
		u64 signatureOffset;
		u64 signatureSize;
		// Covers every byte before this field; the rest of the slot page is zero and uncovered.
		u32 crc32;
	};
	#pragma pack(pop)

	static_assert(std::is_trivially_copyable_v<PackageSlot>);
	static_assert(sizeof(PackageSlot) == 144uLL);
	static_assert(offsetof(PackageSlot, crc32) == 140uLL);
}

namespace hg::engine::resource::package {
	struct SlotState {
		u64 sequence;
		u64 liveBytes;
		u32 crc32;
		u8 active;
	};
}
