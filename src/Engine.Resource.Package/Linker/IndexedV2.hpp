#pragma once

#include "Indexed.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::resource::package {
	#pragma pack(push)
	#pragma pack(1)
	struct IndexedV2 {
		Indexed entry;
		u64 crcSize;
		u32 crc32;
		u32 __reserved__;
	};
	#pragma pack(pop)

	static_assert(sizeof(IndexedV2) == 48uLL);
}
