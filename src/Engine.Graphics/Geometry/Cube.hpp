#pragma once

#include "Geometry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
    class Cube :
        public Geometry {
    public:
        /**
         * Default constructor
         */
        Cube() = default;

        /**
         * Destructor
         */
        ~Cube() override;

        /**
         * Convert parametric Cube to Mesh
         *
         * @returns A pointer to a Mesh.
         */
        [[nodiscard]] ptr<Mesh> convert() const override;

    private:
        /**
         * Segments
         */
        math::uivec2 _segment;

    public:
        /**
         * Gets the segments
         *
         * @returns A ref&lt;math::uivec2&gt;
         */
        [[nodiscard]] ref<math::uivec2> segments() noexcept;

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
