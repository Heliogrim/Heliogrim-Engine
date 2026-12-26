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
        /**
         * Default constructor
         */
        Plane();

        /**
         * Destructor
         */
        ~Plane() override;

        /**
         * Convert parametric Plane to Mesh
         *
         * @returns A pointer to a Mesh.
         */
        [[nodiscard]] ptr<Mesh> convert() const override;

    private:
        /**
         * Gridding
         */
        math::uivec2 _grid;

    public:
        /**
         * Gets the grid
         *
         * @returns A ref&lt;math::uivec2&gt;
         */
        [[nodiscard]] ref<math::uivec2> grid() noexcept;

    private:
        /**
         * Scale
         */
        math::fvec2 _scale;

    public:
        /**
         * Gets the scale
         *
         * @returns A ref&lt;math::fvec2&gt;
         */
        [[nodiscard]] ref<math::fvec2> scale() noexcept;
    };
}
