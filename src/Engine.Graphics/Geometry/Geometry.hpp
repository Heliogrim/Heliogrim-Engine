#pragma once

#include "Mesh.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
    class Geometry {
    public:
        using value_type = Geometry;
        using reference_type = Geometry&;
        using const_reference_type = const Geometry&;

        /**
         * Destructor
         */
        virtual ~Geometry() = default;

    protected:
        /**
         * Default constructor
         */
        Geometry() = default;

    public:
        /**
         * Gets the convert
         *
         * @returns A Mesh.
         */
        [[nodiscard]] virtual ptr<Mesh> convert() const = 0;
    };
}
