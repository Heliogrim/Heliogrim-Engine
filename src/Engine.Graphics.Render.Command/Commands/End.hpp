#pragma once
#include "../RenderCommand.hpp"

namespace hg::engine::render::cmd {
    class EndRCmd :
        public RenderCommand {
    public:
        constexpr EndRCmd() noexcept = default;

        constexpr ~EndRCmd() noexcept = default;

    };
}
