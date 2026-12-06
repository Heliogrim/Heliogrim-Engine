#pragma once
#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::assets::system {
	enum class IndexKind : u8 {
		eGuid,
		eUrl
	};
}
