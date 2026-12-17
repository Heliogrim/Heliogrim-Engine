#pragma once

#include "Geometry.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
    class Plane :
        public Geometry {
    public:
        Plane();

        ~Plane() override;

        [[nodiscard]] ptr<Mesh> convert() const override;

    private:
        math::uivec2 _grid;

    public:
        [[nodiscard]] ref<math::uivec2> grid() noexcept;

    private:
        math::fvec2 _scale;

    public:
        [[nodiscard]] ref<math::fvec2> scale() noexcept;
    };
}
