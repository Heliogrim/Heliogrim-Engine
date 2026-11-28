#pragma once

#include "Geometry.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Common.Math;
#endif

namespace hg::engine::graphics {
    class Plane :
        public Geometry {
    public:
        /**
         * Default constructor
         *
         * @author Julius
         * @date 19.02.2021
         */
        Plane();

        /**
         * Destructor
         *
         * @author Julius
         * @date 19.02.2021
         */
        ~Plane() override;

        /**
         * Convert parametric Plane to Mesh
         *
         * @author Julius
         * @date 19.02.2021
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
         * @author Julius
         * @date 19.02.2021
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
         * @author Julius
         * @date 19.02.2021
         *
         * @returns A ref&lt;math::fvec2&gt;
         */
        [[nodiscard]] ref<math::fvec2> scale() noexcept;
    };
}
