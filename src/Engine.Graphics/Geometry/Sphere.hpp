#pragma once

#include "Geometry.hpp"

namespace hg::engine::graphics {
    class Sphere :
        public Geometry {
    public:
        Sphere() = default;

        ~Sphere() override;

        /**
         * Convert parametric Sphere to Mesh
         *
         * @returns A pointer to a Mesh.
         */
        [[nodiscard]] ptr<Mesh> convert() const override;
    };
}
