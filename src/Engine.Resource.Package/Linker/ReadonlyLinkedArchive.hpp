#pragma once

#include "LinkedDataSpan.hpp"
#include "PackageArchiveHeader.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::resource::package {
	struct ArchiveCheck {
		u64 crcSize;
		u32 crc32;
	};

	struct ReadonlyLinkedArchive {
		LinkedDataSpan data;
		PackageArchiveHeader header;
		ArchiveCheck check {};
	};
}
