#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
    class CameraFrustum {
    public:
        enum FrustumSide {
            eLeft = 0x0,
            eRight = 0x1,
            eTop = 0x2,
            eBottom = 0x3,
            eBack = 0x4,
            eFront = 0x5
        };

        void update(math::mat4 src_);

        [[nodiscard]] bool checkSpherical(const math::vec3& origin_, const float radius_) const noexcept;

    private:
        std::array<math::vec4, 6> _planes;
    };
}
