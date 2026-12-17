#pragma once
#include "Engine.Graphics/Geometry/Mesh.hpp"
#include "../Device/Device.hpp"
#include "../Texture/Texture.hpp"

namespace hg::engine::graphics {
    class Skybox {
    public:
        Skybox(cref<sptr<Device>> device_);

        ptr<const Mesh> geometry() const;

        ptr<const Mesh> geometry();

        cref<Texture> cubemap() const;

        ref<Texture> cubemap();

    private:
        sptr<Device> _device;

    private:
        ptr<Mesh> _geometry;

    private:
        Texture _cubemap;
    };
}
