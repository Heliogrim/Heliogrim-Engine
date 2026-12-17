#pragma once

#include "Geometry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
    class Cube :
        public Geometry {
    public:
        Cube() = default;

        ~Cube() override;

        [[nodiscard]] ptr<Mesh> convert() const override;

    private:
        math::uivec2 _segment;

    public:
        [[nodiscard]] ref<math::uivec2> segments() noexcept;

    private:
        math::fvec2 _scale;

    public:
        [[nodiscard]] ref<math::fvec2> scale() noexcept;
    };
}
