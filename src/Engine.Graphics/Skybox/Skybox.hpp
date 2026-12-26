#pragma once
#include "Engine.Graphics/Geometry/Mesh.hpp"
#include "../Device/Device.hpp"
#include "../Texture/Texture.hpp"

namespace hg::engine::graphics {
    class Skybox {
    public:
        /**
         * Constructor
         *
         * @param  device_ The device.
         */
        Skybox(cref<sptr<Device>> device_);

        /**
         * Gets the geometry
         *
         * @returns A ptr&lt;const Mesh&gt;
         */
        ptr<const Mesh> geometry() const;

        /**
         * Gets the geometry
         *
         * @returns A ptr&lt;const Mesh&gt;
         */
        ptr<const Mesh> geometry();

        /**
         * Gets the cubemap
         *
         * @returns A cref&lt;Texture&gt;
         */
        cref<Texture> cubemap() const;

        /**
         * Gets the cubemap
         *
         * @returns A ref&lt;Texture&gt;
         */
        ref<Texture> cubemap();

    private:
        /**
         * Device
         */
        sptr<Device> _device;

    private:
        /**
         * Skybox Mesh
         */
        ptr<Mesh> _geometry;

    private:
        /**
         * Cubemap
         */
        Texture _cubemap;
    };
}
