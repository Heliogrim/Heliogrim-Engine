#pragma once

#include "Geometry.hpp"

namespace hg::engine::graphics {
    class Sphere :
        public Geometry {
    public:
        Sphere() = default;

        ~Sphere() override;

        [[nodiscard]] ptr<Mesh> convert() const override;
    };
}
