#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	enum class Access : u16 {
		eSampled = 0x0001,
		eStorageRead = 0x0002,
		eStorageWrite = 0x0004,
		eAtomic = 0x0008,
		eColorWrite = 0x0010,
		eDepthRead = 0x0020,
		eDepthWrite = 0x0040,
		eTransferSrc = 0x0080,
		eTransferDst = 0x0100,
		eIndirectRead = 0x0200,
		eAccelBuild = 0x0400,
		eAccelRead = 0x0800,
		ePresent = 0x1000,
		eAccelBuildInput = 0x2000,
		eHostRead = 0x4000
	};

	using AccessFlags = Flag<Access>;
}
