#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	enum class ObjectLayer : u16 {
		eStatic = 0x0,
		eMoving = 0x1
	};
}
