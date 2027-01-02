#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::accel {
	/** The first subgroup need of the stage the device lacks, or none. */
	[[nodiscard]] Opt<String> missingSubgroupSupport(
		ref<const lang::ir::InterfaceDesc> interface_,
		ref<const graphics::SubgroupSupport> support_
	);
}
