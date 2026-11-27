#pragma once
#include "../RenderCommand.hpp"

namespace hg::engine::render::cmd {
    class EndAccelerationPassRCmd :
        public RenderCommand {
    public:
        constexpr EndAccelerationPassRCmd() noexcept = default;

        constexpr ~EndAccelerationPassRCmd() noexcept = default;

    };
}
