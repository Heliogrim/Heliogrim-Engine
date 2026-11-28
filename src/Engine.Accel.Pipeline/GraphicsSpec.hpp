#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
#endif

namespace hg::engine::accel {
    struct GraphicsSpec final {
        DepthCompareOp depthCompareOp;

        // TODO: Stencil States
    };
}
